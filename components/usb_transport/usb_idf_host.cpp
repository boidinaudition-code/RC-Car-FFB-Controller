#include "usb_idf_host.hpp"
#include <cstring>
#include <cstdio>

namespace rc::usb {

// Séquences de bascule G29 compat→natif.
// Source : faits documentaires de new-lg4ff/hid-lg4ff.c (GPL, non copiés).
// HYPOTHESIS : byte[4]=0x01 dans CMD2 — à confirmer via DEV-08 capture physique.
static const std::uint8_t kSwitchCmd1[7] = {0xf8,0x0a,0x00,0x00,0x00,0x00,0x00};
static const std::uint8_t kSwitchCmd2[7] = {0xf8,0x09,0x05,0x01,0x01,0x00,0x00};

esp_err_t IdfHost::start() {
  // IDF alloue ces buffers DMA en RAM interne ; jamais de malloc PSRAM applicatif.
  auto e=usb_host_transfer_alloc(kDescriptorBytes+8,0,&control_);
  if (e!=ESP_OK) return e;
  e=usb_host_transfer_alloc(kReportBytes,0,&input_);
  if (e!=ESP_OK) return e;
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
    h.transport_.disconnect(); h.closing_=true; h.reading_=false;
    if (h.ffb_state_!=0) { h.ffb_state_=4; h.ffb_prepare_pending_=false; }
    // Si on attendait la réénumération C24F, ne pas annuler ; pending_address_ sera re-rempli.
    // IMPORTANT: On ne remet PAS switch_attempts_ à zéro ici — la reconnexion physique
    // sera détectée par un nouvel événement NEW_DEV avec un epoch USB incrémenté.
    // Stocker l'info pour la prochaine ouverture.
    h.expected_reconnect_ = was_waiting_reconnect;
  }
}

void IdfHost::fail(Error e) {
  transport_.fail(e); closing_=true; reading_=false;
  if (ffb_state_!=0) { ffb_state_=4; ffb_prepare_pending_=false; }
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

bool IdfHost::ffb_healthy() const {
  const auto& r=transport_.latest();
  return station_idle_ && reading_ && !closing_ && transport_.connected() &&
      observed_vid_==0x046d && observed_pid_==0xc24f && observed_bcd_device_==0x6401 &&
      interface_.number==0 && interface_.has_out && interface_.out_endpoint==1 &&
      interface_.out_packet_bytes==64 && transport_.hid_dropped()==0 &&
      r.valid && r.size==12 && r.epoch==transfer_epoch_ &&
      std::uint32_t(now_-r.local_ms)<200;
}
bool IdfHost::ffb_submit(const std::uint8_t* payload) {
  if (!device_ || !claimed_ || closing_ || ctrl_pending_ || !interface_.has_out) return false;
  std::memcpy(control_->data_buffer,payload,7);
  control_->device_handle=device_; control_->bEndpointAddress=interface_.out_endpoint;
  control_->num_bytes=7; control_->timeout_ms=100;
  if (usb_host_transfer_submit(control_)!=ESP_OK) { ++ffb_errors_; return false; }
  ctrl_pending_=ffb_pending_=true; ffb_tx_started_=now_;
  return true;
}
bool IdfHost::ffb_request(int command) {
#ifndef RC_FFB_PREFLIGHT
  (void)command; return false;
#else
  if (command==0) {
    ffb_prepare_pending_=false; ffb_stop_pending_=true; if (ffb_state_!=4) ffb_state_=1; ffb_stage_=0;
    return true;
  }
  if (!ffb_healthy() || ffb_pending_ || ffb_stop_pending_ || ffb_state_==4) return false;
  if (command==2 && ffb_state_==0) {
    ffb_prepare_pending_=true; ffb_stop_pending_=true; ffb_state_=1; ffb_stage_=0;
    return true;
  }
  if ((command!=1 && command!=-1) || ffb_state_!=2 || ctrl_pending_ ||
      std::uint32_t(now_-ffb_ready_ms_)>=10000) return false;
  // Single-use preparation; only one protocol unit, no repeat or force queue.
  const auto& r=transport_.latest();
  const unsigned raw=unsigned(r.bytes[4])|(unsigned(r.bytes[5])<<8);
  if (raw<30000 || raw>36000 || r.bytes[6]<250 || r.bytes[7]<250 || r.bytes[8]<250) return false;
  const std::uint8_t payload[]{0x11,8,static_cast<std::uint8_t>(128+command),128,0,0,0};
  if (!ffb_submit(payload)) { ffb_state_=4; ffb_stop_pending_=true; return false; }
  ffb_state_=3; ffb_started_=now_; return true;
#endif
}
void IdfHost::ffb_tick() {
  if (ffb_pending_ && ffb_state_!=4 && std::uint32_t(now_-ffb_tx_started_)>=100) {
    ++ffb_errors_; ffb_state_=4; ffb_prepare_pending_=false; ffb_stop_pending_=true;
  }
  if (ffb_state_==3 && (!ffb_healthy() || std::uint32_t(now_-ffb_started_)>=250)) {
    ffb_state_=1; ffb_stop_pending_=true; ffb_stage_=0;
  }
  if (ffb_state_==2 && (!ffb_healthy() || std::uint32_t(now_-ffb_ready_ms_)>=10000)) ffb_state_=0;
  if (ffb_prepare_pending_ && !ffb_healthy()) ffb_prepare_pending_=false;
  if (ffb_stop_pending_ && !ctrl_pending_ && !closing_ && transport_.connected() &&
      observed_vid_==0x046d && observed_pid_==0xc24f && observed_bcd_device_==0x6401 &&
      interface_.number==0 && interface_.out_endpoint==1) {
    const std::uint8_t stop[]{0x13,0,0,0,0,0,0};
    const std::uint8_t off[]{0xf5,0,0,0,0,0,0};
    if (!ffb_submit(ffb_stage_==0?stop:off)) { ffb_state_=4; ffb_prepare_pending_=false; }
  }
}

void IdfHost::open(std::uint8_t address) {
  if (ffb_state_!=4) ffb_state_=0;
  ffb_pending_=ffb_stop_pending_=ffb_prepare_pending_=false; ffb_stage_=0;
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
  const bool control=(t==h.control_);
  if (control) h.ctrl_pending_=false; else h.input_pending_=false;
  if (control && h.ffb_pending_) {
    h.ffb_pending_=false;
    if (h.closing_ || t->status!=USB_TRANSFER_STATUS_COMPLETED || t->actual_num_bytes!=7) {
      ++h.ffb_errors_; h.ffb_state_=4; h.ffb_prepare_pending_=false;
      h.ffb_stop_pending_=true; h.ffb_stage_=0; return;
    }
    ++h.ffb_completed_;
    // Inspect completed payload: a force completion cannot acknowledge STOP.
    if (h.ffb_stop_pending_ && t->data_buffer[0]==0x13) h.ffb_stage_=1;
    else if (h.ffb_stop_pending_ && t->data_buffer[0]==0xf5) {
      h.ffb_stop_pending_=false; h.ffb_stage_=0;
      if (h.ffb_state_!=4) {
        h.ffb_state_=h.ffb_prepare_pending_ && h.ffb_healthy()?2:0;
        h.ffb_ready_ms_=h.now_;
      }
      h.ffb_prepare_pending_=false;
    }
    return;
  }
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
        } else {
          // EP0 level snapshot: preserve interrupt button levels to avoid false edges.
          std::uint8_t sample[12];
          std::memcpy(sample,p,12);
          const auto& prev=h.transport_.latest();
          if (prev.valid && prev.size==12) {
            std::memcpy(sample,prev.bytes.data(),4);
            if (h.transport_.input(h.transfer_epoch_,sample,12,h.now_)==Error::None)
              ++h.get_accepted_;
            else { ++h.get_invalid_; h.get_report_result_=3; }
          } else { ++h.get_invalid_; h.get_report_result_=3; }
        }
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
    if (error!=Error::None) {
      if (h.transport_.connected()) h.fail(error);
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
  if (ctrl_pending_ || input_pending_) return;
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
  if (ctrl_pending_ && !closing_ && !ffb_pending_ && hid_control_==HidControl::None &&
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
  if (station_idle_ && reading_ && !closing_ && !ctrl_pending_ && !ffb_stop_pending_ && ffb_state_!=3 &&
      interface_.number==0 && observed_pid_==kPidG29Native &&
      (observed_bcd_device_==0x6400 || observed_bcd_device_==0x6401) &&
      transport_.latest().valid &&
      std::uint32_t(now-transport_.latest().local_ms)>=kPollMs &&
      (!get_attempted_ || std::uint32_t(now-last_get_attempt_ms_)>=kPollMs)) {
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