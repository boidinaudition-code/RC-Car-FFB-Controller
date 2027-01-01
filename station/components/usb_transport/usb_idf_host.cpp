#include "usb_idf_host.hpp"
#include "esp_timer.h"
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <cstdlib>

namespace rc::usb {

// Séquences de bascule G29 compat→natif.
// Source : faits documentaires de new-lg4ff/hid-lg4ff.c (GPL, non copiés).
// CMD2 identique à la bascule avec détachement des deux pilotes lg4ff.
static const std::uint8_t kSwitchCmd1[7] = {0xf8,0x0a,0x00,0x00,0x00,0x00,0x00};
static const std::uint8_t kSwitchCmd2[7] = {0xf8,0x09,0x05,0x01,0x01,0x00,0x00};

esp_err_t IdfHost::start() {
  // IDF alloue ces buffers DMA en RAM interne ; jamais de malloc PSRAM applicatif.
  auto e=usb_host_transfer_alloc(kDescriptorBytes+8,0,&control_);
  if (e!=ESP_OK) return e;
  e=usb_host_transfer_alloc(kReportBytes,0,&input_);
  if (e!=ESP_OK) return e;
  e=usb_host_transfer_alloc(64,0,&ffb_out_);
  if (e!=ESP_OK) return e;
  ffb_out_->context=this; ffb_out_->callback=completed;
  control_->context=input_->context=this;
  control_->callback=input_->callback=completed;
  usb_host_client_config_t config{};
  config.is_synchronous=false; config.max_num_event_msg=kQueueSize;
  config.async.client_event_callback=event; config.async.callback_arg=this;
  return usb_host_client_register(&config,&client_);
}

void IdfHost::event(const usb_host_client_event_msg_t* e,void* arg) {
  auto& h=*static_cast<IdfHost*>(arg);
  if (e->event==USB_HOST_CLIENT_EVENT_NEW_DEV) {
    // Un seul volant actif. Accepter l'adresse si aucun device ouvert.
    if (!h.retired_ && !h.pending_address_) h.pending_address_=e->new_dev.address;
  } else if (e->event==USB_HOST_CLIENT_EVENT_DEV_GONE && e->dev_gone.dev_hdl==h.device_) {
    // Marquer si on attendait une réénumération (bascule en cours)
    const bool was_waiting_reconnect = (h.switch_state_==ModeSwitchState::WaitReconnect);
    proto::note_trip(proto::generation.load(),"USB_GONE");
    proto::revoke();
    h.prototype_live_=false;
    h.device_gone_=true;
    h.transport_.disconnect(); h.closing_=true; h.reading_=false;
    // The station separately latches USB loss. A fresh epoch still needs a
    // complete stop sequence. Never carry the old lease across enumeration.
    if (h.ffb_state_!=0) h.ffb_stop(false);
    h.ffb_stop_pending_=false; // aucun OUT possible après retrait physique
    h.ffb_recover_=false;
    // Si on attendait la réénumération C24F, ne pas annuler ; pending_address_ sera re-rempli.
    // IMPORTANT: On ne remet PAS switch_attempts_ à zéro ici — la reconnexion physique
    // sera détectée par un nouvel événement NEW_DEV avec un epoch USB incrémenté.
    // Stocker l'info pour la prochaine ouverture.
    h.expected_reconnect_ = was_waiting_reconnect;
  }
}

void IdfHost::fail(Error e) {
  proto::note_trip(proto::generation.load(),"USB_STATE");
  proto::revoke();
  prototype_live_=prototype_stale_=false;
  transport_.fail(e); closing_=true; reading_=false;
  if (ffb_state_!=0) ffb_stop(true); // tenter STOP avant drainage si le device existe encore
  if (switch_state_==ModeSwitchState::Cmd1Pending ||
      switch_state_==ModeSwitchState::Cmd2Pending ||
      switch_state_==ModeSwitchState::Delay)
    switch_state_=ModeSwitchState::Failed;
}

bool IdfHost::submit_switch_cmd(const std::uint8_t* payload, std::size_t len) {
  if (!device_ || !claimed_ || ctrl_pending_ || closing_) return false;
  auto* p=control_->data_buffer;
  if (interface_.has_out) {
    // Voie préférée : OUT interrupt endpoint (si présent en mode compat).
    std::memcpy(p, payload, len);
    control_->device_handle=device_;
    control_->bEndpointAddress=interface_.out_endpoint;
    control_->num_bytes=static_cast<int>(len);
    control_->timeout_ms=500;
    switch_cmd_out_used_=true;
    if (usb_host_transfer_submit(control_)!=ESP_OK) return false;
  } else {
    // Voie de repli : SET_REPORT via EP0 (HID Output Report, ID=0).
    // bmRequestType=0x21 (H2D|Class|Interface), bRequest=0x09 (SET_REPORT),
    // wValue=0x0200 (Output type, ID 0), wIndex=interface, wLength=len.
    const std::uint8_t setup[8] = {
      0x21, 0x09,
      0x00, 0x02,  // wValue: Output report (type=2), ID=0
      static_cast<std::uint8_t>(interface_.number), 0x00,  // wIndex
      static_cast<std::uint8_t>(len), 0x00  // wLength
    };
    std::memcpy(p, setup, 8);
    std::memcpy(p+8, payload, len);
    control_->device_handle=device_;
    control_->bEndpointAddress=0;  // EP0
    control_->num_bytes=8+static_cast<int>(len);
    control_->timeout_ms=500;
    switch_cmd_out_used_=false;
    if (usb_host_transfer_submit_control(client_,control_)!=ESP_OK) return false;
  }
  ctrl_pending_=true;
  return true;
}

bool IdfHost::start_mode_switch() {
  // Pré-conditions : périphérique connecté en mode compat, pas de boucle infinie.
  if (!transport_.connected() || !transport_.compat_mode()) return false;
  if (switch_state_!=ModeSwitchState::Idle && switch_state_!=ModeSwitchState::Failed)
    return false;
  if (switch_attempts_>=3) return false;  // anti-boucle : max 3 tentatives par cycle de connexion
  if (ctrl_pending_) return false;        // EP0 en cours, réessayer plus tard
  switch_state_=ModeSwitchState::Cmd1Pending;
  switch_started_=now_;
  ++switch_attempts_;
  if (!submit_switch_cmd(kSwitchCmd1, sizeof kSwitchCmd1)) {
    switch_state_=ModeSwitchState::Failed; return false;
  }
  return true;
}

// Nouvelle fonction : démarrage automatique de la bascule si conditions remplies
bool IdfHost::try_auto_mode_switch() {
  // Conditions pour bascule automatique :
  // - Connecté en mode compat
  // - Identifié comme G29 (VID 046D, PID C294, bcdDevice 1350)
  // - Pas déjà en cours de bascule ou échoué récemment
  // - Budget de tentatives disponible
  if (!transport_.connected() || !transport_.compat_mode()) return false;
  if (switch_state_!=ModeSwitchState::Idle && switch_state_!=ModeSwitchState::Failed)
    return false;
  if (switch_attempts_>=3) return false;
  if (ctrl_pending_) return false;
  
  const bool identified = observed_vid_==kVendorLogitech && 
                          observed_pid_==kPidCompatLogitech && 
                          observed_bcd_device_==kBcdDeviceG29Compat;
  if (!identified) return false;
  
  return start_mode_switch();
}

bool IdfHost::request_set_idle(std::uint8_t duration_units) {
  if (!reading_ || closing_ || ctrl_pending_ || ffb_stop_pending_ || ffb_state_==3 || !transport_.connected() ||
      interface_.compat_mode) return false;
  ++idle_attempts_;
  const std::uint8_t setup[]{0x21,0x0a,0,duration_units,interface_.number,0,0,0};
  std::memcpy(control_->data_buffer,setup,8);
  control_->device_handle=device_; control_->bEndpointAddress=0;
  control_->num_bytes=8; control_->timeout_ms=500;
  idle_result_=1;
  if (usb_host_transfer_submit_control(client_,control_)!=ESP_OK) {
    idle_result_=3; return false;
  }
  hid_control_=HidControl::SetIdle; hid_control_started_=now_; ctrl_pending_=true;
  return true;
}

bool IdfHost::request_get_report() {
  if (!reading_ || closing_ || ctrl_pending_ || !transport_.connected() ||
      interface_.compat_mode || interface_.number!=0) return false;
  ++get_report_attempts_;
  get_attempted_=true; last_get_attempt_ms_=now_;
  get_start_generation_=interrupt_generation_;
  const std::uint8_t setup[]{0xa1,0x01,0,1,interface_.number,0,12,0};
  std::memcpy(control_->data_buffer,setup,8);
  control_->device_handle=device_; control_->bEndpointAddress=0;
  control_->num_bytes=8+((12+ep0_mps_-1)/ep0_mps_)*ep0_mps_;
  control_->timeout_ms=500;
  get_report_result_=1;
  if (usb_host_transfer_submit_control(client_,control_)!=ESP_OK) {
    get_report_result_=3; return false;
  }
  hid_control_=HidControl::GetReport; hid_control_started_=now_; ctrl_pending_=true;
  return true;
}

// Le profil de banc ne peut agir que sur le G29 6401 identifié et réclamé.
bool IdfHost::ffb_target() const {
  return ffb_out_ && device_ && claimed_ && !device_gone_ &&
      observed_vid_==0x046d && observed_pid_==0xc24f && observed_bcd_device_==0x6401 &&
      interface_.number==0 && interface_.has_out && interface_.out_endpoint==1 &&
      interface_.out_packet_bytes==64;
}
bool IdfHost::ffb_healthy() const {
  const auto& r=transport_.latest();
  return station_idle_ && reading_ && !closing_ && transport_.connected() &&
      ffb_target() && transport_.hid_dropped()==0 &&
      r.valid && r.size==12 && r.epoch==transfer_epoch_ &&
      (r.bytes[0]&15)<=8 && (r.bytes[3]&0xe0)==0 &&
      std::uint32_t(now_-r.local_ms)<200;
}
void IdfHost::ffb_buttons(const std::uint8_t* p) {
  // Observe each report before EP0 masking or coalescing of input events.
  const bool held=proto::stop_button(p);
  if (held && !ffb_button_held_) {
    proto::note_trip(proto::generation.load(),(p[1]&0x10)?"BTN_SHARE":
                     (p[3]&0x10)?"BTN_PS":"BTN_SQUARE");
    proto::revoke();
    if (prototype_live_) ffb_stop(false);
  }
  ffb_button_held_=held;
  if (ffb_button_held_ && (ffb_prepare_pending_ || ffb_state_==2 || ffb_state_==3))
    ffb_stop(false);
}
bool IdfHost::ffb_motion_safe() const {
  if (ffb_button_held_ || !ffb_healthy()) return false;
  const auto& r=transport_.latest();
  const int raw=int(r.bytes[4])|(int(r.bytes[5])<<8);
  // Fenêtre conservatrice autour du centre mesuré (31122).
  // Toute pédale pressée ou sortie de fenêtre arrête l'essai.
  return std::abs(raw-kG29BenchCenterRaw)<=6000 && std::abs(raw-spring_.center)<=6000 &&
      r.bytes[6]>=250 && r.bytes[7]>=250 && r.bytes[8]>=250;
}
static constexpr unsigned kOutDeadline=30;
// Native C24F only. Never play a constant, even at neutral, at power-up.
// Preserve the original F0 STOP/F5 pair for emergency and post-test stops.
static constexpr std::uint8_t kRampInit[][7] = {
    {0x13}, {0xf5}, {0x23}, {0x43}, {0x83}, // F0 off, spring off, F1..F3 off
    {0xf8,0x81,0x84,0x03},                  // 900 degrees, little endian
    {0x0d,0x00}                             // normal loop until explicit RAMP
};
static constexpr unsigned kRampInitCount=sizeof(kRampInit)/sizeof(kRampInit[0]);
bool IdfHost::ffb_submit(const std::uint8_t* payload, bool stop_sequence) {
  if (!stop_sequence) {
    if (!prototype_live_ || payload!=prototype_packet_.data() || !prototype_ok() ||
        prototype_packet_!=prototype_next()) return false;
  } else
  // Last-line allowlist, independent of the console, queue and task watchdog.
  {
  if (!stop_sequence || !ffb_stop_pending_ || ffb_stage_>=kRampInitCount ||
      (ffb_stage_>=2 && (stop_sequence_ || !session_stop_started_ || closing_ ||
                         ffb_state_!=1)) ||
      std::memcmp(payload,kRampInit[stop_index()],7)!=0) return false;
  }
  if (!ffb_target() || ffb_pending_ || (!stop_sequence && closing_)) return false;
  std::memcpy(ffb_out_->data_buffer,payload,7);
  ffb_out_->device_handle=device_; ffb_out_->bEndpointAddress=interface_.out_endpoint;
  ffb_out_->num_bytes=7; ffb_out_->timeout_ms=kOutDeadline;
  if (!stop_sequence && !prototype_lease_.current(transfer_epoch_)) return false;
  if (usb_host_transfer_submit(ffb_out_)!=ESP_OK) return false;
  ffb_pending_=true; ffb_tx_stop_=stop_sequence; ffb_tx_started_=now_;
  ffb_cancelled_=false;
  return true;
}
void IdfHost::ffb_stop(bool fault) {
  proto::revoke();
  prototype_live_=prototype_stale_=false;
  ffb_prepare_pending_=false;
  ffb_center_polarity_=0; ffb_level_=0;
  if (fault || ffb_state_==4) ffb_state_=4;
  else ffb_state_=1;
  if (!ffb_stop_pending_) {
    ffb_stage_=0; ffb_stop_failures_=0; ffb_retry_ms_=now_;
  }
  ffb_stop_pending_=ffb_target();
}
void IdfHost::ffb_fault() {
  if(prototype_live_) proto::note_trip(prototype_lease_.token,"USB_OUT");
  ++ffb_errors_;
  ffb_stop(true);
  ffb_stage_=0;
  ffb_recover_=true;
  ffb_retry_ms_=now_;
}
// API IDF de récupération : uniquement après faute, jamais pour la cadence normale.
// Attendre le callback avant clear ; ne jamais réutiliser un transfert non drainé.
bool IdfHost::ffb_out_recover() {
  if (!ffb_target()) return false;
  if (!ffb_cancelled_) {
    // Une erreur de transfert peut avoir déjà arrêté l'endpoint.
    if (usb_host_endpoint_flush(device_,interface_.out_endpoint)!=ESP_OK &&
        (usb_host_endpoint_halt(device_,interface_.out_endpoint)!=ESP_OK ||
         usb_host_endpoint_flush(device_,interface_.out_endpoint)!=ESP_OK)) return false;
    ffb_cancelled_=true;
  }
  if (ffb_pending_) return false;
  if (usb_host_endpoint_clear(device_,interface_.out_endpoint)!=ESP_OK) return false;
  ffb_cancelled_=false;
  ffb_recover_=false;
  return true;
}

// L’interface de service n’accepte que l’arrêt. Seule la tâche de
// conduite publie un ressort via le canal protégé de prototype_tick().
bool IdfHost::ffb_request(int command, BenchSpring) {
  if (command) return false;
  proto::revoke();
  if (!ffb_target()) return false;
  ffb_stop(false);
  return true;
}
bool IdfHost::prototype_ok() const {
  const auto& r=transport_.latest();
  return prototype_lease_.current(transfer_epoch_) && prototype_lease_.envelope_fresh(now_) &&
      transfer_epoch_==boot_epoch_ && transfer_epoch_==transport_.epoch() && stop_sequence_ &&
      !ffb_errors_ && (ffb_state_==0 || ffb_state_==3) && !ffb_stop_pending_ &&
      interface_.endpoint==0x81 && interface_.packet_bytes==16 && ffb_healthy() &&
      now_-r.local_ms<proto::lease_ms && !ffb_button_held_ && !proto::stop_button(r.bytes.data());
}

proto::Packet IdfHost::prototype_next() const {
  if (prototype_stale_) return {0x13};
  return proto::timed_packet(prototype_lease_,proto::raw(transport_.latest().bytes.data()),
                             ffb_state_==3,now_);
}

void IdfHost::prototype_tick() {
  if (!proto::spring_enabled) return;
  auto next=prototype_lease_;
  proto::mailbox.read(next);
  // handle_events() runs after step() samples the clock. A publication
  // completed during those callbacks must be compared to the time AFTER
  // the read. Keep all original publication, HID and RX deadlines.
  const auto checked=static_cast<std::uint32_t>(esp_timer_get_time()/1000);
  if (std::uint32_t(checked-now_)<0x80000000u) now_=checked;
  if (std::uint32_t(now_-next.sent_ms)<0x80000000u) prototype_lease_=next;
  if (!prototype_lease_.current(transfer_epoch_)) {
    if (prototype_live_) ffb_stop(false);
    return;
  }
  if (!prototype_ok()) {
    const auto& l=prototype_lease_;
    const auto& r=transport_.latest();
    if(l.current(transfer_epoch_)) {
      const auto* cause=now_-l.sent_ms>=proto::lease_ms ? "USB_AUTH" :
          !r.valid || now_-r.local_ms>=proto::lease_ms ? "USB_LIVE" :
          now_-l.hid_ms>=proto::lease_ms ? "USB_INPUT" :
          !l.local_start && now_-l.rx_ms>=150 ? "USB_RX" : "USB_STATE";
      proto::note_trip(l.token,cause);
    }
    ffb_stop(!ffb_button_held_ && prototype_lease_.current(transfer_epoch_));
    return;
  }
  // Session, live HID, station and radio must all be fresh independently.
  // If only the original sample has aged out, pause until a fresh command.
  const bool stale=!prototype_lease_.valid(now_);
  if (stale && !prototype_stale_) ++proto::skipped_inputs;
  // Once an ON slot needs OFF, wait for that OFF to complete even if
  // a fresh lease arrives while the preceding OUT is still in flight.
  prototype_stale_=stale || (prototype_stale_ && ffb_state_==3);
  prototype_live_=true;
  if (ffb_pending_) return;
  const bool refresh=ffb_state_==3;
  const auto packet=prototype_next();
  // Drop the slot immediately on centre crossing. Rate-limit only refreshes
  // and increases. A numerical zero does not authorize another ARM.
  if (!refresh && packet[0]==0x13) return;
  // Allow at most one rising P3 update per 10 ms, only if the
  // shifted spring changed. Keep wall, startup and repeats at 20 ms.
  const auto& l=prototype_lease_;
  const bool changed_imu=l.extra_k && !l.launch && !l.local_start && !l.wall &&
      l.center!=g29range::center && !std::equal(packet.begin()+1,packet.end(),prototype_packet_.begin()+1);
  const unsigned gap=changed_imu ? 10u : 20u;
  if (refresh && packet[6]>=prototype_packet_[6] && now_-ffb_last_update_<gap) return;
  prototype_packet_=packet;
  if (!ffb_submit(prototype_packet_.data())) {
    if (prototype_lease_.current(transfer_epoch_)) ffb_fault();
    else ffb_stop(false);
    return;
  }
  ffb_state_=3;
  ffb_last_update_=now_;
}

void IdfHost::ffb_tick() {
  // Stopping does not require fresh axes or a lossless HID history.
  if (!session_stop_started_ && station_idle_ && reading_ && idle_auto_attempted_ &&
      !closing_ && transport_.connected() && ffb_target()) {
    session_stop_started_=true;
    ffb_stop(ffb_state_==4);
  }
  if (ffb_pending_ && !ffb_recover_ && std::uint32_t(now_-ffb_tx_started_)>=kOutDeadline) ffb_fault();
  if (!ffb_stop_pending_ && ffb_state_!=4) prototype_tick();

  if (ffb_stop_pending_) {
    if (!ffb_target()) { ffb_stop_pending_=false; return; }
    if (ffb_recover_) {
      if (ffb_pending_ && ffb_cancelled_) return; // callback encore en vol
      if (std::uint32_t(now_-ffb_retry_ms_)<20) return;
      ffb_retry_ms_=now_;
      if (!ffb_out_recover()) {
        if (!ffb_pending_ && ++ffb_stop_failures_>=3) ffb_stop_pending_=false;
        return;
      }
    }
    if (ffb_pending_) return;
    if (ffb_stop_failures_>=3) { ffb_stop_pending_=false; return; }
    if (ffb_stage_>=kRampInitCount || !ffb_submit(kRampInit[stop_index()],true)) {
      ++ffb_stop_failures_; ffb_fault();
    }
    return;
  }
}

void IdfHost::open(std::uint8_t address) {
  proto::revoke();
  prototype_live_=prototype_stale_=false;
  prototype_lease_={};
  ffb_button_held_=false;
  session_stop_started_=false;
  boot_epoch_=0;
  stop_sequence_=0;
  // Keep the latched fault across reconnects, but never let that prevent a
  // fresh STOP of all slots. prototype_ok() and station both check errors.
  if (ffb_state_==4 && !ffb_errors_) ++ffb_errors_;
  ffb_state_=0;
  ffb_pending_=ffb_stop_pending_=ffb_prepare_pending_=false;
  ffb_recover_=ffb_cancelled_=ffb_tx_stop_=device_gone_=false;
  ffb_stage_=ffb_stop_failures_=0; ffb_center_polarity_=ffb_level_=0;
  idle_auto_attempted_=false;
  get_attempted_=false; interrupt_generation_=0;
  idle_result_=get_report_result_=0;
  hid_control_=HidControl::None;
  observed_vid_=observed_pid_=observed_bcd_device_=0;
  if (usb_host_device_open(client_,address,&device_)!=ESP_OK) { fail(Error::Io); return; }
  const usb_device_desc_t* d=nullptr;
  const usb_config_desc_t* c=nullptr;
  if (usb_host_get_device_descriptor(device_,&d)!=ESP_OK ||
      usb_host_get_active_config_descriptor(device_,&c)!=ESP_OK || !d || !c) {
    fail(Error::Descriptor); return;
  }
  observed_vid_=d->idVendor;
  observed_pid_=d->idProduct;
  observed_bcd_device_=d->bcdDevice;
  
  // Réinitialiser le compteur de tentatives si c'est une NOUVELLE connexion physique
  // (pas une réénumération attendue pendant la bascule).
  // expected_reconnect_ est mis à true seulement quand DEV_GONE survient pendant WaitReconnect.
  if (!expected_reconnect_ && observed_pid_==kPidCompatLogitech) {
    switch_attempts_ = 0;
    switch_state_ = ModeSwitchState::Idle;
  }
  expected_reconnect_ = false; // consommer le flag
  
  // Diagnostic borné, avant sélection : conserver la configuration même si refusée.
#ifdef ESP_PLATFORM
  if (observed_vid_==kVendorLogitech &&
      (observed_pid_==kPidCompatLogitech || observed_pid_==kPidG29Native)) {
    const auto* raw=reinterpret_cast<const std::uint8_t*>(c);
    const std::size_t total=c->wTotalLength;
    std::printf("{\"kind\":\"log\",\"event\":\"usb_config\",\"vid\":%u,\"pid\":%u,\"bcd\":%u,\"length\":%u}\n",
      unsigned(observed_vid_),unsigned(observed_pid_),unsigned(observed_bcd_device_),unsigned(total));
    if (total>=9 && total<=kDescriptorBytes) {
      constexpr char digits[]="0123456789abcdef";
      for (std::size_t offset=0;offset<total;offset+=32) {
        char hexbuf[65]{};
        const auto count=(total-offset<32)?total-offset:32;
        for (std::size_t j=0;j<count;++j) {
          hexbuf[2*j]=digits[raw[offset+j]>>4];
          hexbuf[2*j+1]=digits[raw[offset+j]&15];
        }
        std::printf("{\"kind\":\"log\",\"event\":\"usb_config_chunk\",\"offset\":%u,\"hex\":\"%s\"}\n",unsigned(offset),hexbuf);
      }
    }
  }
#endif
  // La réénumération native est distincte de la validation de son interface.
  if (observed_vid_==kVendorLogitech && observed_pid_==kPidG29Native && switch_attempts_>0)
    switch_state_=ModeSwitchState::Done;
  auto e=select_interface(d->idVendor,d->idProduct,d->bcdDevice,
                          reinterpret_cast<const std::uint8_t*>(c),c->wTotalLength,interface_);
  if (e!=Error::None) {
#ifdef ESP_PLATFORM
    std::printf("{\"kind\":\"log\",\"event\":\"usb_interface_reject\",\"stage\":\"select_interface\",\"error\":%u}\n",unsigned(e));
#endif
    fail(e); return;
  }

  const auto claim_result=usb_host_interface_claim(client_,device_,interface_.number,0);
  if (claim_result!=ESP_OK) {
#ifdef ESP_PLATFORM
    std::printf("{\"kind\":\"log\",\"event\":\"usb_interface_reject\",\"stage\":\"claim\",\"interface\":%u,\"idf_error\":%d}\n",unsigned(interface_.number),int(claim_result));
#endif
    fail(Error::Interface); return;
  }
  claimed_=true;
  if (transport_.attach(interface_)!=Error::None) {
#ifdef ESP_PLATFORM
    std::printf("{\"kind\":\"log\",\"event\":\"usb_interface_reject\",\"stage\":\"attach\"}\n");
#endif
    fail(Error::Interface); return;
  }
  transfer_epoch_=transport_.epoch();

  if (interface_.compat_mode) {
    // Mode compat (C294) : on est connecté et identifié ; pas de GET_DESCRIPTOR.
    // Si la bascule était attendue (WaitReconnect après déconnexion), la réinitialiser.
    if (switch_state_==ModeSwitchState::WaitReconnect)
      switch_state_=ModeSwitchState::Idle; // attendu C24F, on a eu C294 de nouveau
    // Pas de reading_ ni de ctrl_pending_ ; lecture passive seulement après bascule réussie.
    reading_=false;
    return;
  }

  // Mode natif (C24F) : GET_DESCRIPTOR(report) classique.
  if (switch_state_==ModeSwitchState::WaitReconnect)
    switch_state_=ModeSwitchState::Done;

  auto* p=control_->data_buffer;
  const std::uint8_t setup[]{0x81,6,0,0x22,interface_.number,0,
    static_cast<std::uint8_t>(interface_.descriptor_bytes),
    static_cast<std::uint8_t>(interface_.descriptor_bytes>>8)};
  std::memcpy(p,setup,8);
  control_->device_handle=device_; control_->bEndpointAddress=0;
  const unsigned mps=d->bMaxPacketSize0;
  if (mps!=8 && mps!=16 && mps!=32 && mps!=64) { fail(Error::Descriptor); return; }
  ep0_mps_=mps;
  control_->num_bytes=8+((interface_.descriptor_bytes+mps-1)/mps)*mps;
  control_->timeout_ms=1000;
  descriptor_started_=now_;
  if (usb_host_transfer_submit_control(client_,control_)!=ESP_OK) { fail(Error::Io); return; }
  ctrl_pending_=true;
}

void IdfHost::completed(usb_transfer_t* t) {
  auto& h=*static_cast<IdfHost*>(t->context);
  if (t==h.ffb_out_) {
    const bool late=h.ffb_recover_ || std::uint32_t(h.now_-h.ffb_tx_started_)>=kOutDeadline;
    h.ffb_pending_=false;
    if (h.device_gone_) return;
    if (late || t->status!=USB_TRANSFER_STATUS_COMPLETED || t->actual_num_bytes!=7) {
      if (h.ffb_tx_stop_) ++h.ffb_stop_failures_;
      if (!h.ffb_recover_) h.ffb_fault();
      else h.ffb_stage_=0;
      return;
    }
    ++h.ffb_completed_;
    if (!h.ffb_tx_stop_) {
      if (h.transfer_epoch_!=h.transport_.epoch() ||
          std::memcmp(t->data_buffer,h.prototype_packet_.data(),7)!=0) h.ffb_fault();
      else if (h.prototype_live_ && !h.ffb_stop_pending_) {
        const auto& pkt=h.prototype_packet_;
        if (pkt[0]==0x13) h.ffb_state_=0;
        else if ((pkt[0]==0x11 || pkt[0]==0x1c) && pkt[1]==0x0b && pkt[6])
          proto::note_spring_ack(pkt[6]);
      }
      return;
    }
    if (h.ffb_stop_pending_ && h.ffb_tx_stop_) {
      const bool boot=!h.stop_sequence_ && !h.boot_epoch_ && h.session_stop_started_ &&
          h.ffb_state_==1 && !h.closing_
          ;
      if (h.ffb_stage_>=kRampInitCount ||
          std::memcmp(t->data_buffer,kRampInit[h.stop_index()],7)!=0) {
        h.ffb_fault();
        return;
      }
      if (!boot && h.ffb_stage_>=2) { h.ffb_stage_=0; return; }
      if (++h.ffb_stage_ < (boot?kRampInitCount:2u)) return;
      {
        h.ffb_stop_pending_=false; h.ffb_stage_=0;
        if (h.ffb_state_!=4) {
          // An early user STOP before automatic initialization cannot grant readiness.
          if (boot) {
            if (!h.transport_.connected() || h.transfer_epoch_!=h.transport_.epoch()) {
              h.ffb_fault();
              return;
            }
            h.boot_epoch_=h.transfer_epoch_;
            ++h.boot_count_;
          }
          if (boot || h.stop_sequence_) ++h.stop_sequence_;
          h.ffb_state_=h.ffb_prepare_pending_ && h.ffb_motion_safe()?2:0;
          h.ffb_ready_ms_=h.now_;
        }
        h.ffb_prepare_pending_=false;
      }
    }
    return;
  }
  const bool control=(t==h.control_);
  if (control) h.ctrl_pending_=false; else h.input_pending_=false;
  if (control && h.hid_control_!=HidControl::None) {
    const auto kind=h.hid_control_;
    h.hid_control_=HidControl::None;
    const bool ok=!h.closing_ && t->status==USB_TRANSFER_STATUS_COMPLETED &&
        (kind==HidControl::SetIdle ? t->actual_num_bytes==8 : t->actual_num_bytes==20);
    if (kind==HidControl::SetIdle) h.idle_result_=ok?2:3;
    else {
      h.get_report_result_=ok?2:3;
      if (ok && h.station_idle_) {
        const auto* p=t->data_buffer+8;
        if ((p[0]&15)>8 || (p[3]&0xe0)!=0 ||
            h.transfer_epoch_!=h.transport_.epoch() || !h.transport_.connected()) {
          ++h.get_invalid_; h.get_report_result_=3;
        } else if (h.get_start_generation_!=h.interrupt_generation_) {
          ++h.get_superseded_;
          // A superseded EP0 position must never replace fresher interrupt
          // data, but its emergency button can still revoke the USB lease.
          if (proto::stop_button(p)) h.ffb_buttons(p);
        } else {
          h.ffb_buttons(p);
          // The interrupt generation check above prevents EP0 overwriting newer
          // levels. A stationary wheel may need EP0 even for its first report.
          if (h.transport_.input(h.transfer_epoch_,p,12,h.now_)==Error::None)
            ++h.get_accepted_;
          else { ++h.get_invalid_; h.get_report_result_=3; }
        }
      }
      // SET_IDLE may legitimately STALL. A corrupt GET_REPORT during a
      // drive lease, however, cannot be hidden behind a good older sample.
      if (h.get_report_result_==3 && h.prototype_live_) {
        proto::note_trip(h.prototype_lease_.token,"USB_GET");
        h.ffb_stop(true);
      }
    }
    return;
  }
  if (h.closing_) return;
  if (t->status!=USB_TRANSFER_STATUS_COMPLETED) { h.fail(Error::Io); return; }

  if (control) {
    // Distinguish GET_DESCRIPTOR vs SET_REPORT callbacks.
    if (h.switch_state_==ModeSwitchState::Cmd1Pending) {
      // CMD1 renvoyé avec succès → démarrer le délai inter-commandes.
      h.switch_state_=ModeSwitchState::Delay;
      h.delay_started_=h.now_;
      return;
    }
    if (h.switch_state_==ModeSwitchState::Cmd2Pending) {
      // CMD2 renvoyé avec succès → attente de la déconnexion/reconnexion.
      h.switch_state_=ModeSwitchState::WaitReconnect;
      h.switch_started_=h.now_; // reset du timer pour le timeout de reconnexion
      return;
    }
    // GET_DESCRIPTOR natif.
    if (t->actual_num_bytes!=8+h.interface_.descriptor_bytes ||
        h.transport_.set_descriptor(h.transfer_epoch_,t->data_buffer+8,
                                     t->actual_num_bytes-8)!=Error::None) {
      h.fail(Error::Descriptor); return;
    }
    h.reading_=true;
  } else {
    ++h.interrupt_generation_;
    if (t->actual_num_bytes<0) { h.fail(Error::Length); return; }
    const auto error=h.transport_.input(h.transfer_epoch_,t->data_buffer,
                                         static_cast<std::size_t>(t->actual_num_bytes),h.now_);
    if (error==Error::None && t->actual_num_bytes==12) h.ffb_buttons(t->data_buffer);
    if (error!=Error::None) {
      if (h.transport_.connected()) h.fail(error);
      else if (h.ffb_state_!=0) h.ffb_stop(true);
      h.closing_=true; h.reading_=false;
    }
  }
}

void IdfHost::close_if_drained() {
  if (!closing_) return;
  if (input_pending_ && !flushed_) {
    if (usb_host_endpoint_halt(device_,interface_.endpoint)==ESP_OK &&
        usb_host_endpoint_flush(device_,interface_.endpoint)==ESP_OK) flushed_=true;
  }
  if (ctrl_pending_ || input_pending_ || ffb_pending_ || ffb_stop_pending_) return;
  if (claimed_) {
    if (usb_host_interface_release(client_,device_,interface_.number)!=ESP_OK) return;
    claimed_=false;
  }
  if (device_ && usb_host_device_close(client_,device_)!=ESP_OK) return;
  device_=nullptr; interface_={}; closing_=flushed_=false;
}

void IdfHost::step(std::uint32_t now) {
  now_=now;
  // Timeout GET_DESCRIPTOR natif (1 s).
  if (ctrl_pending_ && !closing_ && hid_control_==HidControl::None &&
      !interface_.compat_mode &&  // pas un SET_REPORT de bascule en cours
      switch_state_!=ModeSwitchState::Cmd1Pending &&
      switch_state_!=ModeSwitchState::Cmd2Pending &&
      std::uint32_t(now-descriptor_started_)>=1000) fail(Error::Io);

  if (ctrl_pending_ && !closing_ && hid_control_!=HidControl::None &&
      std::uint32_t(now-hid_control_started_)>=500) {
    if (hid_control_==HidControl::SetIdle) idle_result_=3;
    else get_report_result_=3;
    fail(Error::Io);
  }

  // Timeout SET_REPORT / CMD en attente de bascule (500 ms par commande).
  if (ctrl_pending_ && !closing_ &&
      (switch_state_==ModeSwitchState::Cmd1Pending ||
       switch_state_==ModeSwitchState::Cmd2Pending) &&
      std::uint32_t(now-switch_started_)>=500) {
    fail(Error::Io); switch_state_=ModeSwitchState::Failed;
  }

  // Délai inter-commandes.
  if (!closing_ && switch_state_==ModeSwitchState::Delay &&
      std::uint32_t(now-delay_started_)>=kSwitchDelayMs) {
    switch_state_=ModeSwitchState::Cmd2Pending;
    switch_started_=now;
    if (!submit_switch_cmd(kSwitchCmd2, sizeof kSwitchCmd2))
      switch_state_=ModeSwitchState::Failed;
  }

  // Timeout attente reconnexion C24F.
  if (!closing_ && switch_state_==ModeSwitchState::WaitReconnect &&
      std::uint32_t(now-switch_started_)>=kReconnectTimeoutMs) {
    switch_state_=ModeSwitchState::Failed;
  }

  auto e=usb_host_client_handle_events(client_,0);
  if (e!=ESP_OK && e!=ESP_ERR_TIMEOUT && !retired_) abort();
  transport_.tick(now);
  ffb_tick();
  close_if_drained();
  if (!device_ && !closing_ && pending_address_) {
    auto address=pending_address_; pending_address_=0; open(address); close_if_drained();
  }
  if (station_idle_ && reading_ && !closing_ && !idle_auto_attempted_ &&
      interface_.number==0 && observed_pid_==kPidG29Native) {
    idle_auto_attempted_=true;
    request_set_idle(5); // HID duration in 4 ms units
  }
  // While the rim is pushing against a wall, spontaneous interrupts
  // already deliver fresh axes and buttons. Only poll EP0 when needed.
  // Never suppress an interrupt or ignore a failed control transfer.
  const auto& latest=transport_.latest();
  const bool fresh_wall=prototype_live_ && prototype_lease_.wall && latest.valid &&
      latest.epoch==transfer_epoch_ && std::uint32_t(now-latest.local_ms)<8;
  const bool poll=!fresh_wall && (!get_attempted_ || std::uint32_t(now-last_get_attempt_ms_)>=10);
  if (station_idle_ && reading_ && !closing_ && !ctrl_pending_ &&
      interface_.number==0 && observed_pid_==kPidG29Native &&
      (observed_bcd_device_==0x6400 || observed_bcd_device_==0x6401) &&
      poll) {
    request_get_report();
  }
  if (reading_ && !closing_ && !input_pending_) {
    input_->device_handle=device_; input_->bEndpointAddress=interface_.endpoint;
    input_->num_bytes=interface_.packet_bytes;
    if (usb_host_transfer_submit(input_)!=ESP_OK) { fail(Error::Io); close_if_drained(); }
    else input_pending_=true;
  }
}

}
