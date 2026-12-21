#include "usb_idf_host.hpp"
#include <cstring>
#ifdef G29_FFB_SUPERVISED_V4
#include "supervised_progress.hpp"
#endif
#include <cstdio>
#include <algorithm>
#include <cstdlib>

#ifdef RC_G29_LED_SILENCE
extern "C" bool rc_led_suspended(void);
#endif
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
#ifdef RC_FFB_PREFLIGHT
  e=usb_host_transfer_alloc(64,0,&ffb_out_);
  if (e!=ESP_OK) return e;
  ffb_out_->context=this; ffb_out_->callback=completed;
#endif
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
#ifdef RC_G29_WATCHDOG
    if (h.wd_!=Wd::Idle) {
      if (h.wd_==Wd::Observe) {
        h.wd_trace.elapsed=h.now_-h.wd_start_;
        h.wd_trace.result="usb_disconnect";
      } else h.wd_trace.result="interrupted";
      h.wd_=Wd::Idle;
    }
#endif
#ifdef RC_PROTOTYPE
    proto::revoke();
    h.prototype_live_=false;
#endif
    h.device_gone_=true;
    h.transport_.disconnect(); h.closing_=true; h.reading_=false;
#ifdef RC_PROTOTYPE
    // The station separately latches USB loss. A fresh epoch still needs a
    // complete stop sequence. Never carry the old lease across enumeration.
    if (h.ffb_state_!=0) h.ffb_stop(false);
#else
    if (h.ffb_state_!=0) h.ffb_stop(true);
#endif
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
#ifdef RC_PROTOTYPE
  proto::revoke();
  prototype_live_=false;
#endif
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
#ifdef RC_G29_LED_SILENCE
  if (wd_trace.used) return false;
#endif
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
#ifdef RC_G29_LED_SILENCE
  if (wd_trace.used) return false;
#endif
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
#ifdef RC_G29_LED_SILENCE
  if (wd_trace.used) return false;
#endif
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
#ifdef RC_G29_LED_SILENCE
  if (wd_trace.used) return false;
#endif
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
#ifdef G29_FFB_SUPERVISED_V4
  sample4(p);
#endif
#ifdef G29_RAMP24_V2
  if (wd_trace.cycles && wd_trace.epoch==transfer_epoch_ &&
      (wd_!=Wd::Idle || wd_trace.capture.sent))
    wd_trace.capture.record(now_,int(p[4])|(int(p[5])<<8),wd_trace.origin);
#endif
#ifdef RC_G29_WD24
  if (wd_trace.cycles && ffb_target() && !device_gone_) {
    const int raw=int(p[4])|(int(p[5])<<8);
    wd_trace.peak_delta=std::max(wd_trace.peak_delta,unsigned(std::abs(raw-int(wd_trace.baseline))));
    ++wd_trace.samples;
    if (transfer_epoch_!=wd_trace.epoch) wd_trace.return_epoch=transfer_epoch_;
    if (wd_!=Wd::Idle && (p[6]<250 || p[7]<250 || p[8]<250)) ffb_stop(true);
  }
#endif
#ifdef G29_RAMP24
  if (wd_!=Wd::Idle && wd_!=Wd::Restore && wd_!=Wd::Refresh) {
    const int delta=(int(p[4])|(int(p[5])<<8))-wd_trace.origin;
    const unsigned gap=now_-wd_trace.last_sample;
    wd_trace.last_sample=now_;
    if (gap>=180 || p[6]<250 || p[7]<250 || p[8]<250 ||
        std::abs(delta)>(wd_trace.checking?48:365)) {
      ffb_stop(true);
      wd_trace.result="motion_or_input_abort";
    } else if (wd_==Wd::Observe) {
      ++wd_trace.samples;
      wd_trace.max_gap=std::max(wd_trace.max_gap,gap);
      if (std::abs(delta)>std::abs(wd_trace.peak)) wd_trace.peak=delta;
    }
  }
#endif
  // Observe each report before EP0 masking or coalescing of input events.
#ifdef RC_PROTOTYPE
  const bool held=proto::stop_button(p);
  if (held && !ffb_button_held_) {
    proto::revoke();
    if (prototype_live_) ffb_stop(false);
  }
  ffb_button_held_=held;
#else
  ffb_button_held_=p[0]!=8 || p[1]!=0 || p[2]!=0 || p[3]!=0;
#endif
#ifdef RC_G29_WATCHDOG
  if (ffb_button_held_ && wd_!=Wd::Idle) ffb_stop(true);
#endif
  if (ffb_button_held_ && (ffb_prepare_pending_ || ffb_state_==2 || ffb_state_==3))
    ffb_stop(false);
}
bool IdfHost::ffb_motion_safe() const {
  if (ffb_button_held_ || !ffb_healthy()) return false;
  const auto& r=transport_.latest();
  const int raw=int(r.bytes[4])|(int(r.bytes[5])<<8);
  // Fenêtre conservatrice autour du centre mesuré (31122).
  // Toute pédale pressée ou sortie de fenêtre arrête l'essai.
#ifdef G29_FFB_DRIVE_V5_3
  return pulse.inside(raw) && r.bytes[6]>=250 && r.bytes[7]>=250 && r.bytes[8]>=250;
#else
  return std::abs(raw-kG29BenchCenterRaw)<=6000 && std::abs(raw-spring_.center)<=6000 &&
      r.bytes[6]>=250 && r.bytes[7]>=250 && r.bytes[8]>=250;
#endif
}
#if defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
static constexpr unsigned kOutDeadline=30;
#else
static constexpr unsigned kOutDeadline=100;
#endif
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
// Native C24F only. Never play a constant, even at neutral, at power-up.
// Preserve the original F0 STOP/F5 pair for emergency and post-test stops.
static constexpr std::uint8_t kRampInit[][7] = {
    {0x13}, {0xf5}, {0x23}, {0x43}, {0x83}, // F0 off, spring off, F1..F3 off
    {0xf8,0x81,0x84,0x03},                  // 900 degrees, little endian
    {0x0d,0x00}                             // normal loop until explicit RAMP
};
static constexpr unsigned kRampInitCount=sizeof(kRampInit)/sizeof(kRampInit[0]);
#endif
#ifdef G29_FFB_SUPERVISED_V3
static constexpr std::uint8_t leds[2][7]={{0xf8,0x12,0,0,0,0,0},{0xf8,0x12,31,0,0,0,0}};
bool IdfHost::bench_led(unsigned epoch,bool on) {
  if (!epoch || epoch!=boot_epoch_ || epoch!=transport_.epoch() || !transport_.connected() ||
      ffb_state_ || ffb_errors_ || ffb_stop_pending_ || ffb_pending_ || closing_) return false;
  led_result_=0;
  return ffb_submit(leds[on]);
}
#endif
#ifdef G29_FFB_SUPERVISED_V4
static_assert(kFfbBenchMaxLevel==6);
#ifndef G29_FFB_DRIVE_V5
static const std::uint8_t* constant4(const Pulse4& p) {
  static constexpr std::uint8_t data[][7]={
    {17,8,122,128},{17,8,123,128},{17,8,124,128},{17,8,125,128},{17,8,126,128},{17,8,127,128},
    {17,8,129,128},{17,8,130,128},{17,8,131,128},{17,8,132,128},{17,8,133,128},{17,8,134,128}};
  // Slot 1, download and play once. Never modify/restart a stopped slot with 0x1c.
  static constexpr std::uint8_t single[][7]={
    {17,0,122},{17,0,123},{17,0,124},{17,0,125},{17,0,126},{17,0,127},
    {17,0,129},{17,0,130},{17,0,131},{17,0,132},{17,0,133},{17,0,134}};
  static constexpr std::uint8_t springs[][7]={
    {254,13,0,0,1},{254,13,0,0,3},{254,13,0,0,5},{254,13,0,0,7},{254,13,0,0,9}};
  static constexpr std::uint8_t enable[7]={0x14};
  if (!p.settings.valid() || (p.sign!=1 && p.sign!=-1)) return nullptr;
  if (p.settings.enable_only) return enable;
  if (p.settings.spring && !(p.settings.overlay && p.play_ack))
    return p.config_ack?enable:springs[p.settings.level-1];
  const unsigned level=p.settings.overlay?p.settings.overlay:p.settings.level;
  const unsigned index=p.sign>0?5+level:6-level;
  return p.settings.newlg?single[index]:data[index];
}
#endif
bool IdfHost::safe4() const {
  if (!ffb_motion_safe() || ffb_errors_ || closing_ || !boot_epoch_ ||
      boot_epoch_!=transport_.epoch() || boot_epoch_!=pulse.epoch ||
      (!stop_sequence_ && !native_initialized()) || ffb_state_==4 || rc::supervised::stalled.load() ||
      rc::supervised::stop_needed.load()) return false;
  const auto& r=transport_.latest();
  const int raw=r.bytes[4]+256*r.bytes[5];
  return r.bytes[0]==8 && !r.bytes[1] && !r.bytes[2] && !r.bytes[3] &&
#ifdef G29_FFB_DRIVE_V5_3
      pulse.inside(raw);
#elif defined(G29_FFB_DRIVE_V5)
      std::abs(raw-pulse.center)<=pulse.travel();
#else
      std::abs(raw-pulse.center)<=(pulse.checking()?2500:(pulse.played?800:200));
#endif
}
bool IdfHost::request4(int sign,unsigned epoch,int center,Pulse4::Settings settings) {
  if (!settings.valid()) return false;
#ifdef G29_FFB_DRIVE_V5_3
  if (sign && (sign!=1 || settings.mode!=DriveMode::Spring || !settings.axis.valid(center))) return false;
  // STOP can cross a queued start. Consume only its cancellation and keep the
  // supervisor latched until the two OUT transfers complete on this epoch.
  if (sign && drive5::gate.load()==drive5::Released && epoch==drive5::checked_epoch.load() &&
      settings.first==drive5::first.load() && pulse.phase==Pulse4::Ready &&
      pulse.epoch==epoch && center==pulse.center && safe4() && !ffb_state_ &&
      !ffb_pending_ && !ffb_stop_pending_) {
    ++pulse.seq;
    pulse.sign=sign;
    pulse.settings=settings;
    pulse.drive.manual=true;
    pulse.phase=Pulse4::Stopping;
    pulse.last=pulse.sent=now_;
    pulse.baseline=stop_sequence_;
    pulse.origin=pulse.raw;
    ffb_stop(false);
    return true;
  }
#endif
#ifdef G29_FFB_DRIVE_V5
#ifdef G29_FFB_DRIVE_V5_1
  if (sign && !pulse.limits.allows(settings.mode,settings.cap)) return false;
#endif
  if (native_live || native_wait || !stop_sequence_ ||
      (sign ? (sign!=drive5::direction(settings.mode) ||
               !drive5::held(epoch,settings.first,now_) || now_-settings.first>=100) :
              settings.mode!=DriveMode::None)) return false;
#endif
  // Only the first trial on the first normal native session. No prior FE 0D.
  if (settings.enable_only && (sign!=1 || !pulse.first_ready() || native_used ||
      boot_count_!=1 || !stop_sequence_ || native_live)) return false;
  if (native_live && (!native_initialized() || settings.spring ||
      (sign && (settings.level!=1 || settings.ms!=60 || now_-native_start>=59000)))) return false;
  if (!sign && pulse.can_prepare() && center>=29768 && center<=35768) {
    if (ffb_pending_ || ffb_state_ || ffb_stop_pending_ || ffb_errors_ ||
        !epoch || epoch!=boot_epoch_ || epoch!=transport_.epoch()) return false;
    const auto previous=pulse;
    pulse=Pulse4{}; pulse.seq=previous.seq;
#ifdef G29_FFB_DRIVE_V5_1
    if (previous.epoch==epoch && previous.center==center) pulse.limits=previous.limits;
#endif
    pulse.center=center; pulse.epoch=epoch;
    if (!safe4()) { pulse=previous; return false; }
#ifdef G29_FFB_DRIVE_V5_3
    pulse.phase=Pulse4::Center;
#else
    pulse.phase=Pulse4::Left;
#endif
    pulse.last_check=pulse.check_start=now_;
    const auto& r=transport_.latest();
    pulse.raw=r.bytes[4]+256*r.bytes[5];
    return true;
  }
  if (!sign || !pulse.can_queue(sign) || epoch!=pulse.epoch ||
      center!=pulse.center || !pulse.remaining(now_) || now_-pulse.last_check>=30 || !safe4() || ffb_pending_ || ffb_state_) return false;
  const auto& r=transport_.latest();
  const int raw=r.bytes[4]+256*r.bytes[5];
  if (std::abs(raw-center)>200 || std::abs(raw-pulse.anchor)>48 || ffb_stop_pending_) return false;
  const auto prev=pulse;
  pulse=Pulse4{};
#ifdef G29_FFB_DRIVE_V5_1
  pulse.limits=prev.limits;
#endif
  pulse.seq=prev.seq+1; pulse.series=prev.series+1;
  pulse.center=center; pulse.epoch=epoch; pulse.verified=true;
  pulse.prepared=prev.prepared; pulse.anchor=prev.anchor; pulse.settings=settings;
  pulse.sign=sign;
  pulse.origin=r.bytes[4]+256*r.bytes[5];
  pulse.last=pulse.begin=now_;
#ifdef G29_FFB_DRIVE_V5
  pulse.raw=pulse.origin;
#endif
  pulse.phase=Pulse4::Before;
  return true;
}
void IdfHost::sample4(const std::uint8_t* p) {
  if (!pulse.active() && !pulse.follow()) return;
  const int raw=p[4]+256*p[5];
  if (pulse.follow()) {
    if (now_-pulse.last_check>=30 || std::abs(raw-pulse.center)>200 ||
        std::abs(raw-pulse.anchor)>48 || p[0]!=8 || p[1] || p[2] || p[3] ||
        p[6]<250 || p[7]<250 || p[8]<250) pulse.verified=false;
    pulse.last_check=now_;
    return;
  }
#ifdef G29_FFB_DRIVE_V5
#ifdef G29_FFB_DRIVE_V5_1
  // Keep the sample that caused an abort in the exported extrema.
  if (pulse.played) {
    pulse.low=std::min(pulse.low,raw-pulse.origin);
    pulse.high=std::max(pulse.high,raw-pulse.origin);
  }
#endif
#ifdef G29_FFB_DRIVE_V5_3
  // The STOP is already pending. Keep the triggering report and its reason
  // even when a later pedal or angle change arrives before the second ACK.
  if (pulse.phase==Pulse4::Stopping && pulse.cause) { pulse.cancelled=true; return; }
  const int previous_raw=pulse.raw;
#else
  if (pulse.played && std::abs(raw-pulse.raw)>300) pulse.cause="step_limit";
#endif
#endif
  pulse.raw=raw;
  if (p[0]!=8 || p[1] || p[2] || p[3]) pulse.cause="button";
  else if (p[6]<250 || p[7]<250 || p[8]<250) pulse.cause="pedal";
#ifdef G29_FFB_DRIVE_V5_3
  else if (!pulse.inside(raw))
#elif defined(G29_FFB_DRIVE_V5)
  else if (std::abs(raw-pulse.center)>pulse.travel())
#else
  else if (std::abs(raw-pulse.center)>(pulse.checking()?2500:(pulse.played?800:200)))
#endif
    pulse.cause=pulse.checking()?"travel_limit":"off_center";
  if (pulse.cause) {
    if (pulse.phase==Pulse4::Stopping) { pulse.cancelled=true; return; }
    ffb_stop(false); return;
  }
  if (pulse.checking()) {
    if (!pulse.check_sample(now_,raw)) ffb_stop(false);
    return;
  }
  if (pulse.phase==Pulse4::Ready) {
    if (now_-pulse.last_check>=30 || std::abs(raw-pulse.anchor)>48) {
      pulse.cause=now_-pulse.last_check>=30?"hid_gap":"center_moved";
      ffb_stop(false); return;
    }
    pulse.last_check=now_;
  }
  if (!pulse.collecting()) return;
  const int d=raw-pulse.origin;
  const unsigned gap=now_-pulse.last;
  pulse.gap=std::max(gap,pulse.gap);
#ifdef G29_FFB_DRIVE_V5_3
  auto& native=pulse.drive.native;
  if (gap>=30) pulse.cause="hid_gap";
  else if (!pulse.played && std::abs(d)>32) pulse.cause="center_moved";
  else if (pulse.played && !native.step.accept(previous_raw-pulse.center,
                                              raw-pulse.center,gap,native.live))
    pulse.cause="step_limit";
  if (pulse.cause) {
#elif defined(G29_FFB_DRIVE_V5)
  if (gap>=30 || std::abs(d)>(pulse.played?(drive5::spring(pulse.settings.mode)?2000:180):32)) {
    pulse.cause=gap>=30?"hid_gap":"travel_limit";
#else
  if (gap>=30 || std::abs(d)>(pulse.played?180:32)) {
#endif
    pulse.low=std::min(d,pulse.low); pulse.high=std::max(d,pulse.high);
    if (pulse.phase==Pulse4::Stopping) { pulse.cancelled=true; return; }
    ffb_stop(false); return;
  }
  if (!gap) return;
#ifdef G29_FFB_DRIVE_V5_3
  if (pulse.phase==Pulse4::Playing) native.sample(d,now_);
#endif
  pulse.last=now_;
  if (!pulse.played) ++pulse.pre;
  else {
    if (pulse.phase==Pulse4::After) ++pulse.post; else ++pulse.samples;
    pulse.low=std::min(d,pulse.low); pulse.high=std::max(d,pulse.high);
  }
}
void IdfHost::tick4() {
  if (pulse.follow() && (!safe4() || now_-pulse.prepared>=Pulse4::ready_ms ||
      now_-pulse.last_check>=30)) pulse.verified=false;
  if (!pulse.active()) return;
  if (pulse.phase==Pulse4::Stopping) {
    if (pulse.epoch!=transport_.epoch() || !transport_.connected() || ffb_state_==4) {
      pulse.phase=Pulse4::Abort; return;
    }
    if (stop_sequence_!=pulse.baseline && !ffb_stop_pending_) {
      pulse.stop_ack=true; pulse.ack_ms=now_-pulse.sent;
#ifdef G29_FFB_DRIVE_V5
      if (pulse.ack_ms-pulse.stop_ms>40) { pulse.cause="late_stop"; pulse.cancelled=true; }
      pulse.phase=pulse.cancelled || !pulse.play_ack ? Pulse4::Abort : Pulse4::After;
#else
      pulse.phase=pulse.cancelled || !pulse.play_ack || (pulse.settings.overlay && !pulse.overlay_ack) || pulse.ack_ms>pulse.settings.ms+40 ? Pulse4::Abort : Pulse4::After;
#endif
    }
    return;
  }
  if (!safe4() || (pulse.collecting() && now_-pulse.last>=30)) {
    pulse.cause=pulse.collecting() && now_-pulse.last>=30?"hid_gap":"usb_or_interlock";
    ffb_stop(false); return;
  }
  if ((pulse.checking() && !pulse.timely(now_)) ||
      (pulse.phase==Pulse4::Ready && (!pulse.remaining(now_) || now_-pulse.last_check>=30))) {
    if (pulse.phase==Pulse4::Ready) pulse.cause=pulse.remaining(now_)?"hid_gap":"ready_expired";
    ffb_stop(false); return;
  }
#ifdef G29_FFB_DRIVE_V5
  if (pulse.phase==Pulse4::After) {
    if (now_-pulse.sent>=pulse.ack_ms+200) {
      pulse.phase=pulse.post>=12?Pulse4::Done:Pulse4::Abort;
#if defined(G29_FFB_DRIVE_V5_1) && !defined(G29_FFB_DRIVE_V5_3)
      const auto& s=pulse.settings;
      if (pulse.complete() && pulse.drive.manual && !pulse.cause && !ffb_state_ &&
          !ffb_pending_ && !ffb_stop_pending_ && pulse.stop_ms>=drive5::rampMs &&
          pulse.drive.peak==drive5::ceiling(s.mode,s.cap) && pulse.gap<30 &&
          pulse.drive.updates && stop_sequence_>pulse.baseline && pulse.epoch==transfer_epoch_)
        pulse.limits.advance(s.mode,s.cap);
#endif
      pulse.verified=false;
    }
    return;
  }
  if (pulse.phase!=Pulse4::Before && pulse.phase!=Pulse4::Playing) return;
  const auto& cfg=pulse.settings;
  if (!drive5::held(pulse.epoch,cfg.first,now_)) {
#ifdef G29_FFB_DRIVE_V5_3
    const auto gate=drive5::gate.load();
    const bool released=gate==drive5::Released || gate==drive5::OperatorUp;
#elif defined(G29_FFB_DRIVE_V5_1)
    const auto gate=drive5::gate.load();
    pulse.drive.manual=gate==drive5::OperatorUp && pulse.epoch==drive5::checked_epoch.load() &&
        cfg.first==drive5::first.load() && drive5::recent(now_,cfg.first,5000) &&
        drive5::recent(now_,drive5::last.load(),250) && drive5::recent(now_,drive5::prepared.load(),10000);
    const bool released=pulse.drive.manual || gate==drive5::Released;
#else
    const bool released=drive5::gate.load()==drive5::Released;
#endif
#ifdef G29_FFB_DRIVE_V5_3
    if (released && !pulse.played && pulse.phase==Pulse4::Before &&
        cfg.first==drive5::first.load() && pulse.epoch==drive5::checked_epoch.load()) {
      pulse.drive.manual=true;
      pulse.sent=now_;
      pulse.baseline=stop_sequence_;
      pulse.phase=Pulse4::Stopping;
    }
#endif
    if (pulse.played && released) {
      pulse.stop_ms=now_-pulse.sent;
      pulse.phase=Pulse4::Stopping;
    }
    if (!released) pulse.cause="hold_lost";
    ffb_stop(false);
    return;
  }
  auto& run=pulse.drive;
  const bool refresh=pulse.phase==Pulse4::Playing;
  if (!refresh) {
    if (now_-pulse.begin<100) return;
    if (pulse.pre<7 || now_-pulse.begin>=120 || now_-pulse.last>15 || ffb_pending_ ||
        ffb_state_ || !pulse.proof(now_)) { pulse.cause="precheck"; ffb_stop(false); return; }
    pulse.sent=now_;
    pulse.baseline=stop_sequence_;
  } else {
    if (now_-run.updated>=40) { pulse.cause="update_gap"; ffb_stop(false); return; }
    if (ffb_pending_ || !pulse.play_ack || now_-run.updated<20) return;
  }
#ifdef G29_FFB_DRIVE_V5_3
  run.native.demand=center53::requested.load();
  if (!validDriveCap(run.native.demand)) { pulse.cause="gain"; ffb_stop(false); return; }
  run.tx=run.native.packet(pulse.center,refresh,now_);
#else
#ifdef G29_FFB_DRIVE_V5_2
  auto next=run;
  if (drive5::spring(cfg.mode))
    run.tx=next.dynamic(cfg.mode,pulse.center,pulse.raw,cfg.cap,cfg.tune,refresh,now_-pulse.sent,now_);
  else
#endif
  run.tx=drive5::Run::encode(cfg.mode,pulse.center,cfg.cap,refresh,now_-pulse.sent);
#endif
  if (!ffb_submit(run.tx.data())) {
    if (!drive5::held(pulse.epoch,cfg.first,now_)) ffb_stop(false);
    else ffb_fault();
    return;
  }
#ifdef G29_FFB_DRIVE_V5_2
  if (drive5::spring(cfg.mode)) {
    next.tx=run.tx;
    run=next;
  }
#endif
  run.updated=now_;
  if (!refresh) {
    pulse.phase=Pulse4::Playing; pulse.played=true;
    ffb_state_=3; ffb_started_=now_;
  }
#else
  if (pulse.phase==Pulse4::Before && now_-pulse.begin>=100) {
    if (pulse.configured && !pulse.config_ack) {
      if (now_-pulse.begin>=140) ffb_stop(false);
      return;
    }
    if (pulse.pre<7 || now_-pulse.begin>=(pulse.configured?140u:120u) || now_-pulse.last>15 || ffb_pending_ ||
        ffb_state_ || !pulse.proof(now_)) { ffb_stop(false); return; }
    if (pulse.settings.spring && !pulse.settings.enable_only && !pulse.configured) {
      if (!constant4(pulse) || !ffb_submit(constant4(pulse))) { ffb_fault(); return; }
      pulse.configured=true;
      return;
    }
    pulse.sent=now_;
    pulse.baseline=stop_sequence_;
    if (!constant4(pulse) || !ffb_submit(constant4(pulse))) { ffb_fault(); return; }
    pulse.phase=Pulse4::Playing;
    pulse.played=true;
    ffb_state_=3; ffb_started_=now_;
  }
  // One overlay only, after spring activation. Never extend the original deadline.
  if (pulse.phase==Pulse4::Playing && pulse.settings.overlay && !pulse.overlay_sent) {
    if (now_-pulse.sent>=30) { pulse.cause="enable_timeout"; ffb_stop(false); return; }
    if (!pulse.play_ack) return;
    if (!pulse.can_overlay(now_) || ffb_pending_) { ffb_stop(false); return; }
    if (!constant4(pulse) || !ffb_submit(constant4(pulse))) { ffb_fault(); return; }
    pulse.overlay_sent=true;
    pulse.overlay_delay=now_-pulse.sent;
  }
  if (pulse.phase==Pulse4::Playing && now_-pulse.sent>=pulse.settings.ms) {
    pulse.phase=Pulse4::Stopping;
    pulse.stop_ms=now_-pulse.sent;
    if (pulse.stop_ms>=pulse.settings.ms+20) pulse.cancelled=true;
    ffb_stop(false);
  }
  if (pulse.phase==Pulse4::After && now_-pulse.sent>=pulse.settings.ms+220) {
    pulse.phase=pulse.post>=12 ? Pulse4::Done : Pulse4::Abort;
    pulse.last_check=pulse.stable_since=now_;
    if (std::abs(pulse.raw-pulse.anchor)>48 || std::abs(pulse.raw-pulse.center)>200)
      pulse.verified=false;
  }
#endif
}
#endif
bool IdfHost::ffb_submit(const std::uint8_t* payload, bool stop_sequence) {
#ifndef RC_FFB_FAKE_MOTOR
#ifdef RC_PROTOTYPE
  if (!stop_sequence) {
    if (!prototype_live_ || payload!=prototype_packet_.data() || !prototype_ok() ||
        prototype_packet_!=proto::packet(prototype_lease_,proto::raw(transport_.latest().bytes.data()),
                                         ffb_state_==3)) return false;
  } else
#endif
#ifdef G29_FFB_SUPERVISED_V3
  if (!stop_sequence) {
    if ((payload!=leds[0] && payload!=leds[1]) || !boot_epoch_ ||
        boot_epoch_!=transport_.epoch() || ffb_state_ || ffb_stop_pending_) return false;
  } else
#endif
#ifdef G29_FFB_SUPERVISED_V4
  if (!stop_sequence) {
#ifdef G29_FFB_DRIVE_V5
    const auto& cfg=pulse.settings;
    const bool refresh=pulse.phase==Pulse4::Playing && pulse.played && pulse.play_ack &&
                       ffb_state_==3 && now_-pulse.drive.updated>=20 && now_-pulse.drive.updated<40;
    const bool start=pulse.phase==Pulse4::Before && pulse.proof(now_) && !pulse.played &&
                     !ffb_state_ && now_==pulse.sent && now_-pulse.begin>=100;
#ifdef G29_FFB_DRIVE_V5_1
    if (!pulse.limits.allows(cfg.mode,cfg.cap)) return false;
#endif
    if ((!start && !refresh) || pulse.cancelled || !cfg.valid() || !pulse.sign ||
        drive5::direction(cfg.mode)!=pulse.sign || !pulse.verified || pulse.pre<7 ||
        pulse.epoch!=transfer_epoch_ || !stop_sequence_ || pulse.baseline!=stop_sequence_ ||
        ffb_stop_pending_ || now_-pulse.last>=30 || !safe4() || native_live ||
        payload!=pulse.drive.tx.data() || !payload[0] ||
#ifdef G29_FFB_DRIVE_V5_3
        cfg.mode!=DriveMode::Spring || !cfg.axis.valid(pulse.center) ||
        pulse.drive.tx!=pulse.drive.native.packet(pulse.center,refresh,now_) ||
#elif defined(G29_FFB_DRIVE_V5_2)
        pulse.drive.tx!=(drive5::spring(cfg.mode) ?
          drive5::Run(pulse.drive).dynamic(cfg.mode,pulse.center,pulse.raw,cfg.cap,cfg.tune,refresh,now_-pulse.sent,now_) :
          drive5::Run::encode(cfg.mode,pulse.center,cfg.cap,refresh,now_-pulse.sent)) ||
#else
        pulse.drive.tx!=drive5::Run::encode(cfg.mode,pulse.center,cfg.cap,refresh,now_-pulse.sent) ||
#endif
        !drive5::held(pulse.epoch,cfg.first,now_)) return false;
#else
    if (pulse.settings.enable_only && (native_live || native_used || boot_count_!=1 ||
        !stop_sequence_ || pulse.seq!=1 || pulse.series!=1 || pulse.sign!=1 ||
        pulse.configured || pulse.config_ack || pulse.overlay_sent)) return false;
    const bool starting=pulse.phase==Pulse4::Before && pulse.proof(now_) && !pulse.played && !ffb_state_;
    const bool adding=pulse.can_overlay(now_) && ffb_state_==3 && !native_live &&
        pulse.baseline==stop_sequence_ && pulse.epoch==transfer_epoch_;
    if ((!starting && !adding) || pulse.pre<7 ||
        (pulse.sign!=1 && pulse.sign!=-1) || !pulse.settings.valid() || payload!=constant4(pulse) ||
        !safe4() || ffb_stop_pending_) return false;
#endif
  } else
#endif
  // Last-line allowlist, independent of the console, queue and task watchdog.
#ifdef RC_G29_WATCHDOG
  if (!stop_sequence) {
    const bool loop=payload[0]==0x0d &&
        ((wd_==Wd::Fixed && payload[1]==1) || (wd_==Wd::Restore && !payload[1]));
#ifdef G29_RAMP_QUAL
    const auto& expected=wd_trace.negative?ramp_minus:ramp_plus;
    if (wd_==Wd::Arm) {
      if (!wd_trace.fixed_ack || wd_trace.ramp_ack || !ffb_motion_safe() ||
          !std::equal(expected.begin(),expected.end(),payload)) return false;
    } else {
      if (!loop && !(wd_==Wd::Refresh && payload[0]==0x13 && !payload[1])) return false;
      for (int i=2;i<7;++i) if (payload[i]) return false;
    }
#elif defined(RC_G29_LED_SILENCE)
    const bool led=wd_==Wd::Led && payload[0]==0xf8 && payload[1]==0x12 && payload[2]==31;
    if (!led && !loop && !(wd_==Wd::Arm && payload[0]==0x0a &&
        payload[1]==wd_trace.cycles && (payload[1]==0 || payload[1]==100 || payload[1]==250))) return false;
    for (int i=led?3:2;i<7;++i) if (payload[i]) return false;
#else
#ifdef RC_G29_WD24
    const bool allowed=payload[1]==100 || payload[1]==250;
#else
    const bool allowed=payload[1]==50 || payload[1]==100;
#endif
    const bool timer=payload[0]==0x0a &&
        ((wd_==Wd::Arm && allowed && payload[1]==wd_trace.cycles) ||
         (wd_==Wd::Disable && !payload[1]));
    const bool refresh=wd_==Wd::Refresh && payload[0]==0x13 && payload[1]==0;
    if (!loop && !timer && !refresh) return false;
    for (int i=2;i<7;++i) if (payload[i]) return false;
#endif
  } else
#endif
  {
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
  if (!stop_sequence || !ffb_stop_pending_ || ffb_stage_>=kRampInitCount ||
      (ffb_stage_>=2 && (stop_sequence_ || !session_stop_started_ || closing_ ||
                         ffb_state_!=1)) ||
#ifdef G29_RAMP24_V2
      (ffb_stage_>=2 && (wd_!=Wd::Idle || wd_trace.cycles)) ||
#endif
      std::memcmp(payload,kRampInit[stop_index()],7)!=0) return false;
#else
  if (!stop_sequence || (payload[0]!=0x13 && payload[0]!=0xf5)) return false;
  for (int i=1;i<7;++i) if (payload[i]) return false;
#endif
  }
#endif
  if (!ffb_target() || ffb_pending_ || (!stop_sequence && closing_)) return false;
  std::memcpy(ffb_out_->data_buffer,payload,7);
  ffb_out_->device_handle=device_; ffb_out_->bEndpointAddress=interface_.out_endpoint;
  ffb_out_->num_bytes=7; ffb_out_->timeout_ms=kOutDeadline;
#ifdef RC_PROTOTYPE
  if (!stop_sequence && !prototype_lease_.current(transfer_epoch_)) return false;
#endif
  if (usb_host_transfer_submit(ffb_out_)!=ESP_OK) return false;
#ifdef G29_RAMP24_V2
  if (!stop_sequence && wd_==Wd::Arm) wd_trace.capture.trigger(now_);
#endif
  ffb_pending_=true; ffb_tx_stop_=stop_sequence; ffb_tx_started_=now_;
  ffb_cancelled_=false;
  return true;
}
void IdfHost::ffb_stop(bool fault) {
#ifdef RC_PROTOTYPE
  proto::revoke();
  prototype_live_=false;
#endif
#ifdef G29_FFB_DRIVE_V5
  drive5::cancel();
#endif
#ifdef G29_FFB_SUPERVISED_V4
  native_wait=false;
  if (native_live) native_cancel=true;
  if (pulse.follow()) pulse.verified=false;
  if (pulse.active() && pulse.phase!=Pulse4::Stopping) {
    pulse.cancelled=true;
    if (pulse.phase==Pulse4::Playing) {
      pulse.stop_ms=now_-pulse.sent;
      pulse.phase=Pulse4::Stopping;
    } else pulse.phase=Pulse4::Abort;
  }
#endif
#ifdef G29_RAMP24
  wd_trace.checking=wd_trace.ready=false;
  if (fault && wd_trace.stop_ack && !wd_trace.cleanup_ack) wd_trace.result="cleanup_failed";
#endif
#ifdef RC_G29_WATCHDOG
  if (wd_!=Wd::Idle) {
    wd_trace.result=fault?"usb_error":"aborted";
    wd_=Wd::Idle;
    fault=true; // unknown timer state, power cycle required
  }
#endif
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
  ++ffb_errors_;
  ffb_stop(true);
  ffb_stage_=0;
  ffb_recover_=true;
  ffb_retry_ms_=now_;
}
// API IDF de récupération : uniquement après faute, jamais pour la cadence normale.
// Attendre le callback avant clear ; ne jamais réutiliser un transfert non drainé.
bool IdfHost::ffb_out_recover() {
#ifdef RC_FFB_PREFLIGHT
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
#else
  return false;
#endif
}

bool IdfHost::ffb_request(int command, BenchSpring spring) {
#ifdef RC_PROTOTYPE
  if (command) return false;
  proto::revoke();
#endif
#ifdef G29_FFB_DRIVE_V5
  if (command) return false;
#endif
#ifdef G29_FFB_SUPERVISED_V4
  if (!command) native_wait=false;
#endif
  if (command && !spring.valid()) return false;
#ifndef RC_FFB_PREFLIGHT
  (void)command; return false;
#else
#ifdef RC_G29_WATCHDOG
#ifdef RC_G29_LED_SILENCE
  if (wd_trace.used && (command!=0 || wd_==Wd::Observe || wd_==Wd::Idle)) return false;
#endif
  const auto reject=[this](const char* reason) {
    if (!wd_trace.cycles) wd_trace.result=reason;
    return false;
  };
  if (!ffb_bench_command_valid(command)) return reject("invalid_command");
  if (!ffb_target()) return reject("target_unavailable");
#else
  if (!ffb_bench_command_valid(command) || !ffb_target()) return false;
#endif
  if (command==0) {
#ifdef G29_FFB_SUPERVISED_V4
    if (pulse.phase==Pulse4::Stopping) pulse.cancelled=true;
#endif
    ffb_stop(false);
    return true;
  }
#ifdef RC_G29_WATCHDOG
#ifdef G29_RAMP24
  if (command!=kRampCheck) {
    if (!wd_trace.checking || !wd_trace.ready || wd_!=Wd::Fixed ||
        now_-wd_start_>=10000 || !ffb_motion_safe() || closing_ ||
        wd_trace.epoch!=transfer_epoch_ || ffb_errors_ || ffb_pending_ || ffb_stop_pending_)
      return false;
    wd_trace.checking=wd_trace.ready=false;
    wd_trace.negative=command==kRampMinus;
    wd_trace.result="running";
    wd_start_=now_;
    return true;
  }
  if (ffb_errors_) return reject("prior_error");
#endif
  if (wd_trace.cycles) return false; // preserve the first trial
  if (wd_!=Wd::Idle || ffb_state_ || ffb_pending_ || ffb_stop_pending_) return reject("usb_busy");
  if (!stop_sequence_) return reject("stop_unconfirmed");
  if (!ffb_healthy()) {
    if (transport_.hid_dropped()) return reject("hid_dropped");
    const auto& report=transport_.latest();
    if (!report.valid || report.size!=12 || report.epoch!=transfer_epoch_) return reject("invalid_report");
    if (std::uint32_t(now_-report.local_ms)>=200) return reject("stale_report");
    return reject("usb_unhealthy");
  }
  if (ffb_button_held_) return reject("button_held");
#if defined(RC_G29_WD24) || defined(G29_RAMP_QUAL)
  if (!ffb_motion_safe()) {
    const auto& bytes=transport_.latest().bytes;
    if (bytes[6]<250 || bytes[7]<250 || bytes[8]<250) return reject("pedal_not_released");
    return reject("wheel_off_center");
  }
#endif
  wd_trace={"running",command==kWdShort?50u:100u,unsigned(transfer_epoch_),0,false,false,false};
#ifdef RC_G29_WD24
  const auto& sample=transport_.latest();
  wd_trace.baseline=unsigned(sample.bytes[4])|(unsigned(sample.bytes[5])<<8);
#endif
#ifdef G29_RAMP_QUAL
  wd_trace.cycles=40; // also latches the one-shot until reboot
  wd_trace.negative=command==kRampMinus;
  wd_start_=now_;
#ifdef G29_RAMP24
  const auto& base=transport_.latest();
  wd_trace.origin=int(base.bytes[4])|(int(base.bytes[5])<<8);
  wd_trace.last_sample=base.local_ms;
#ifdef G29_RAMP24_V2
  wd_trace.capture.begin(now_);
#endif
  wd_trace.checking=true;
  wd_trace.result="checking";
#endif
#endif
  wd_trace.refresh=command==kWdRefresh;
#ifdef RC_G29_WD24
  if (command==kWdRefresh500) { wd_trace.cycles=250; wd_trace.refresh=true; }
#endif
#ifdef RC_G29_LED_SILENCE
  wd_trace.used=true;
  wd_trace.cycles=command==kLedControl?0u:(command==kLed200?100u:250u);
  wd_=Wd::Drain;
  wd_start_=now_;
  if (input_pending_ && (usb_host_endpoint_halt(device_,interface_.endpoint)!=ESP_OK ||
      usb_host_endpoint_flush(device_,interface_.endpoint)!=ESP_OK)) {
    ffb_stop(true);
    return false;
  }
#else
  wd_=Wd::Fixed;
#endif
  ffb_state_=1;
  return true;
#endif
  if (!stop_sequence_) return false;
  if (ffb_state_==0 && command==kFfbBenchPrepare) spring_=spring;
  if (!ffb_motion_safe() || ffb_pending_ || ffb_stop_pending_ || ffb_state_==4) return false;
  if (command==kFfbBenchPrepare && ffb_state_==0) {
    ffb_stop(false); ffb_prepare_pending_=true;
    return true;
  }
  if (command==kFfbBenchPrepare || ffb_state_!=2 ||
      std::uint32_t(now_-ffb_ready_ms_)>=10000) return false;
  const auto& r=transport_.latest();
  const unsigned raw=unsigned(r.bytes[4])|(unsigned(r.bytes[5])<<8);
  if (std::abs(int(raw)-kG29BenchCenterRaw)>3000 || std::abs(int(raw)-spring_.center)>3000 || spring.center!=spring_.center ||
      spring.gain!=spring_.gain || spring.strength!=spring_.strength ||
      spring.damping!=spring_.damping) return false;
  last_error_=spring_.center-int(raw);
  // Une seule autorisation, consommée par une impulsion ou une session de recentrage.
  ffb_state_=3; ffb_started_=now_; ffb_last_update_=now_; ffb_level_=0;
  if (command==kFfbBenchCenterPositive || command==kFfbBenchCenterNegative) {
    // Sens validé explicitement par l'opérateur après les impulsions.
    ffb_center_polarity_=command==kFfbBenchCenterPositive?1:-1;
    return true;
  }
  ffb_center_polarity_=0;
  const std::uint8_t payload[]{0x11,8,static_cast<std::uint8_t>(128+command),128,0,0,0};
  if (!ffb_submit(payload)) { ffb_fault(); return false; }
  ffb_level_=command;
  return true;
#endif
}
#ifdef RC_G29_WATCHDOG
void IdfHost::wd_tick() {
#ifdef G29_RAMP24
  if (wd_trace.checking) {
    const unsigned age=now_-wd_start_;
    if (!ffb_motion_safe() || now_-wd_trace.last_sample>=180 || age>=10000 ||
        wd_trace.epoch!=transfer_epoch_ || ffb_errors_) {
      ffb_stop(true);
      wd_trace.result=age>=10000?"expired":"interlock";
    } else if (age>=500) {
      wd_trace.ready=true;
      wd_trace.result="ready";
    }
    return; // preparation can never submit an OUT
  }
  if ((wd_==Wd::Fixed || wd_==Wd::Arm || wd_==Wd::Observe) &&
      (now_-wd_trace.last_sample>=180 || wd_trace.epoch!=transfer_epoch_)) {
    ffb_stop(true); wd_trace.result="input_timeout"; return;
  }
#endif
#ifdef G29_RAMP_QUAL
  if (wd_!=Wd::Restore && wd_!=Wd::Refresh &&
      (!ffb_motion_safe() || (wd_!=Wd::Observe && now_-wd_start_>=100))) {
    ffb_stop(true);
    wd_trace.result="interlock";
    return;
  }
#endif
  if (ffb_pending_) return;
#ifdef G29_RAMP_QUAL
  if (wd_==Wd::Observe) {
    wd_trace.elapsed=now_-wd_start_;
    if (wd_trace.elapsed<kWdObserveMs) return;
    wd_=Wd::Refresh; // STOP before leaving fixed loop mode
  }
  if (wd_==Wd::Refresh) {
    const std::uint8_t stop[7]{0x13};
    if (!ffb_submit(stop)) ffb_fault();
    return;
  }
  if (wd_==Wd::Arm) {
    if (!ffb_submit((wd_trace.negative?ramp_minus:ramp_plus).data())) ffb_fault();
    return;
  }
#endif
#ifdef RC_G29_WD24
  if ((wd_==Wd::Fixed || wd_==Wd::Arm || wd_==Wd::Refresh) && !ffb_motion_safe()) {
    ffb_stop(true);
    return;
  }
#endif
#ifdef RC_G29_LED_SILENCE
  if (wd_==Wd::Arm && std::uint32_t(now_-wd_start_)<750) return;
  if (wd_==Wd::Drain) {
    if (now_-wd_start_>=500) { ffb_stop(true); return; }
    if (ctrl_pending_ || input_pending_) return;
    wd_=Wd::Fixed;
  }
  if (wd_==Wd::Observe) {
    wd_trace.elapsed=now_-wd_start_;
    wd_trace.suspended=rc_led_suspended();
    if (!wd_trace.suspended && wd_trace.elapsed<kWdObserveMs) return;
    wd_trace.result=wd_trace.suspended?"unexpected_suspend":"window_complete";
    wd_=Wd::Idle;
    ffb_state_=4;
    return;
  }
#endif
  if (wd_==Wd::Refresh) {
    const auto age=std::uint32_t(now_-wd_start_);
    if (!ffb_healthy() || ffb_button_held_ || age>=100) {
      ffb_stop(true);
      wd_trace.result="refresh_aborted";
      return;
    }
    if (age<50) return;
  }
  if (wd_==Wd::Observe) {
    wd_trace.elapsed=now_-wd_start_;
    if (wd_trace.elapsed<kWdObserveMs) return; // no OUT during observation
    wd_=Wd::Disable;
  }
  std::uint8_t report[7]{};
  switch (wd_) {
#ifdef RC_G29_LED_SILENCE
    case Wd::Led: report[0]=0xf8; report[1]=0x12; report[2]=31; break;
#endif
    case Wd::Fixed: report[0]=0x0d; report[1]=1; break;
    case Wd::Arm: report[0]=0x0a; report[1]=wd_trace.cycles; break;
    case Wd::Refresh: report[0]=0x13; break; // slot 1 STOP only
    case Wd::Disable: report[0]=0x0a; break;
    case Wd::Restore: report[0]=0x0d; break;
    default: return;
  }
  if (!ffb_submit(report)) ffb_fault();
}
#endif
#ifdef RC_PROTOTYPE
bool IdfHost::prototype_ok() const {
  const auto& r=transport_.latest();
  return prototype_lease_.current(transfer_epoch_) && prototype_lease_.valid(now_) &&
      transfer_epoch_==boot_epoch_ && transfer_epoch_==transport_.epoch() && stop_sequence_ &&
      !ffb_errors_ && (ffb_state_==0 || ffb_state_==3) && !ffb_stop_pending_ &&
      interface_.endpoint==0x81 && interface_.packet_bytes==16 && ffb_healthy() &&
      now_-r.local_ms<proto::lease_ms && !ffb_button_held_ && !proto::stop_button(r.bytes.data());
}

void IdfHost::prototype_tick() {
  if (!proto::qualified) return;
  auto next=prototype_lease_;
  proto::mailbox.read(next);
  // The station can publish on the other core during handle_events(). Defer
  // such an update to the next service tick, never use a future timestamp.
  if (next.sent_ms-now_>10 || next.sent_ms==now_) prototype_lease_=next;
  if (!prototype_lease_.current(transfer_epoch_)) {
    if (prototype_live_) ffb_stop(false);
    return;
  }
  if (!prototype_ok()) {
    ffb_stop(!ffb_button_held_ && prototype_lease_.current(transfer_epoch_));
    return;
  }
  prototype_live_=true;
  if (ffb_pending_) return;
  const bool refresh=ffb_state_==3;
  const auto packet=proto::packet(prototype_lease_,proto::raw(transport_.latest().bytes.data()),refresh);
  // Drop the slot immediately on centre crossing. Rate-limit only refreshes
  // and increases. A numerical zero does not authorize another ARM.
  if (!refresh && packet[0]==0x13) return;
  if (refresh && packet[6]>=prototype_packet_[6] && now_-ffb_last_update_<20) return;
  prototype_packet_=packet;
  if (!ffb_submit(prototype_packet_.data())) {
    if (prototype_lease_.current(transfer_epoch_)) ffb_fault();
    else ffb_stop(false);
    return;
  }
  ffb_state_=3;
  ffb_last_update_=now_;
}
#endif

void IdfHost::ffb_tick() {
#ifdef RC_FFB_PREFLIGHT
  // Stopping does not require fresh axes or a lossless HID history.
  if (!session_stop_started_ && station_idle_ && reading_ && idle_auto_attempted_ &&
      !closing_ && transport_.connected() && ffb_target()) {
    session_stop_started_=true;
#ifdef G29_FFB_SUPERVISED_V4
    const bool preserve=native_wait && now_-native_start<20000 && !ffb_state_ && !ffb_errors_ &&
        !ffb_stop_pending_ && !ffb_pending_ && !rc::supervised::stalled && !rc::supervised::stop_needed;
#endif
    ffb_stop(ffb_state_==4);
#ifdef G29_FFB_SUPERVISED_V4
    if (preserve) { native_live=true; native_start=now_; }
#endif
  }
  if (ffb_pending_ && !ffb_recover_ && std::uint32_t(now_-ffb_tx_started_)>=kOutDeadline) ffb_fault();
#ifdef RC_G29_WATCHDOG
  if (wd_!=Wd::Idle) { wd_tick(); return; }
#endif
#ifdef G29_FFB_SUPERVISED_V4
  if (native_wait && now_-native_start>=20000) native_wait=false;
  if (native_live && !native_cancel && (now_-native_start>=60000 || closing_ ||
      !transport_.connected() || rc::supervised::stalled || rc::supervised::stop_needed ||
      (boot_epoch_ && now_-native_start>=1000 && !ffb_healthy()))) ffb_stop(false);
  tick4();
#endif
#ifdef RC_PROTOTYPE
  if (!ffb_stop_pending_ && ffb_state_!=4) prototype_tick();
#else
  if (ffb_state_==3 && (!ffb_motion_safe() ||
#ifdef G29_FFB_DRIVE_V5_3
      now_-ffb_started_>=center53::sessionMs || !drive5::held(pulse.epoch,pulse.settings.first,now_))) {
#elif defined(G29_FFB_DRIVE_V5)
      now_-ffb_started_>=5000 || !drive5::held(pulse.epoch,pulse.settings.first,now_))) {
#else
      std::uint32_t(now_-ffb_started_) >= (ffb_center_polarity_?3000u:250u))) {
#endif
    // Défaut de santé = verrouillage ; fin de lease ou pédale = arrêt sans réactivation.
    ffb_stop(!ffb_healthy());
  }
  if (ffb_state_==2 && (!ffb_healthy() || std::uint32_t(now_-ffb_ready_ms_)>=10000)) ffb_state_=0;
  if (ffb_prepare_pending_ && !ffb_motion_safe()) ffb_prepare_pending_=false;
#endif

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
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
    if (ffb_stage_>=kRampInitCount || !ffb_submit(kRampInit[stop_index()],true)) {
#else
    const std::uint8_t stop[]{0x13,0,0,0,0,0,0};
    const std::uint8_t off[]{0xf5,0,0,0,0,0,0};
    if (!ffb_submit(ffb_stage_==0?stop:off,true)) {
#endif
      ++ffb_stop_failures_; ffb_fault();
    }
    return;
  }
#ifndef RC_PROTOTYPE
  // Aucun FIFO de forces : recalculer la dernière position au moment d'envoyer.
  if (ffb_state_!=3 || !ffb_center_polarity_ || ffb_pending_ ||
      std::uint32_t(now_-ffb_last_update_)<20) return;
  ffb_last_update_=now_;
  const auto& r=transport_.latest();
  const int error=spring_.center-(int(r.bytes[4])|(int(r.bytes[5])<<8));
  // Scale within the original bench envelope. Approach damping only reduces torque.
  const int distance=std::max(0,std::abs(error)-400);
  const int envelope=std::min(kFfbBenchMaxLevel,distance/800);
  int magnitude=std::min(envelope,int(distance*spring_.gain*spring_.strength/600000));
  if (std::abs(error)<std::abs(last_error_))
    magnitude=(magnitude*int(100-spring_.damping)+50)/100;
  last_error_=error;
  const int target=(error<0?-1:1)*ffb_center_polarity_*magnitude;
  // Baisse immédiate, inversion via zéro et montée d'une unité par tick.
  int level=target;
  if (ffb_level_*target<0) level=0;
  else if (std::abs(target)>std::abs(ffb_level_))
    level=ffb_level_+(target>0?1:-1);
  if (level==ffb_level_) return;
  const std::uint8_t force[]{0x11,8,static_cast<std::uint8_t>(128+level),128,0,0,0};
  const std::uint8_t zero[]{0x13,0,0,0,0,0,0};
  if (!ffb_submit(level?force:zero)) { ffb_fault(); return; }
  ffb_level_=level;
#endif
#endif
}

void IdfHost::open(std::uint8_t address) {
#ifdef RC_PROTOTYPE
  proto::revoke();
  prototype_live_=false;
  prototype_lease_={};
  ffb_button_held_=false;
#endif
#ifdef G29_FFB_DRIVE_V5
  drive5::cancel(); drive5::checked_epoch=0;
#ifdef G29_FFB_DRIVE_V5_1
  pulse.limits={};
#endif
#endif
#ifdef G29_FFB_SUPERVISED_V4
  native_live=native_cancel=false;
  if (pulse.active()) pulse.phase=Pulse4::Abort;
#endif
  session_stop_started_=false;
#ifdef G29_FFB_SUPERVISED_V3
  led_result_=0;
#endif
  boot_epoch_=0;
  stop_sequence_=0;
#ifdef RC_PROTOTYPE
  // Keep the latched fault across reconnects, but never let that prevent a
  // fresh STOP of all slots. prototype_ok() and station both check errors.
  if (ffb_state_==4 && !ffb_errors_) ++ffb_errors_;
  ffb_state_=0;
#else
  if (ffb_state_!=4) ffb_state_=0;
#endif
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
#ifdef RC_PROTOTYPE
    if (!h.ffb_tx_stop_) {
      if (h.transfer_epoch_!=h.transport_.epoch() ||
          std::memcmp(t->data_buffer,h.prototype_packet_.data(),7)!=0) h.ffb_fault();
      else if (h.prototype_live_ && !h.ffb_stop_pending_ && h.prototype_packet_[0]==0x13)
        h.ffb_state_=0;
      return;
    }
#endif
#ifdef G29_FFB_SUPERVISED_V4
    if (!h.ffb_tx_stop_) {
#ifdef G29_FFB_DRIVE_V5
      auto& p=h.pulse;
      if (!p.played || p.epoch!=h.transport_.epoch() || p.epoch!=h.transfer_epoch_ ||
          (p.phase!=Pulse4::Playing && p.phase!=Pulse4::Stopping) ||
          t->data_buffer[0]!=(p.play_ack?0x1c:0x11) ||
          std::memcmp(t->data_buffer,p.drive.tx.data(),7)) h.ffb_fault();
      else {
        if (p.play_ack) ++p.drive.updates;
        else { std::memcpy(p.play_bytes,t->data_buffer,7); p.play_ack=true; }
#ifdef G29_FFB_DRIVE_V5_3
        p.drive.native.acknowledged=t->data_buffer[6];
#endif
        p.drive.peak=std::max(p.drive.peak,p.drive.magnitude());
      }
#else
      if (h.pulse.settings.spring && h.pulse.configured && !h.pulse.config_ack) {
        if (h.pulse.phase!=Pulse4::Before || h.pulse.epoch!=h.transport_.epoch() ||
            !constant4(h.pulse) || std::memcmp(t->data_buffer,constant4(h.pulse),7)) h.ffb_fault();
        else h.pulse.config_ack=true;
        return;
      }
      if (h.pulse.overlay_sent) {
        if (!h.pulse.play_ack || h.pulse.overlay_ack || h.pulse.epoch!=h.transport_.epoch() ||
            !constant4(h.pulse) || std::memcmp(t->data_buffer,constant4(h.pulse),7)) h.ffb_fault();
        else {
          std::memcpy(h.pulse.overlay_bytes,t->data_buffer,7);
          h.pulse.overlay_ack=true;
        }
        return;
      }
      if (!h.pulse.played || h.pulse.epoch!=h.transport_.epoch() ||
          !constant4(h.pulse) || std::memcmp(t->data_buffer,constant4(h.pulse),7)) h.ffb_fault();
      else {
        std::memcpy(h.pulse.play_bytes,t->data_buffer,7);
        h.pulse.play_ack=true;
      }
#endif
      return;
    }
#endif
#ifdef G29_FFB_SUPERVISED_V3
    if (!h.ffb_tx_stop_) {
      if (h.closing_ || h.boot_epoch_!=h.transport_.epoch() || !h.transport_.connected() ||
          (std::memcmp(t->data_buffer,leds[0],7) && std::memcmp(t->data_buffer,leds[1],7))) {
        h.ffb_fault();
        return;
      }
      h.led_result_=t->data_buffer[2]?1:2;
      return;
    }
#endif
#ifdef RC_G29_WATCHDOG
    if (!h.ffb_tx_stop_ && h.wd_!=Wd::Idle) {
      switch (h.wd_) {
#ifdef RC_G29_LED_SILENCE
        case Wd::Fixed: h.wd_trace.fixed_ack=true; h.wd_=Wd::Led; break;
        case Wd::Led: h.wd_start_=h.now_; h.wd_trace.led_ack=true; h.wd_=Wd::Arm; break;
#else
        case Wd::Fixed: h.wd_trace.fixed_ack=true; h.wd_=Wd::Arm; break;
#endif
        case Wd::Arm:
#ifdef G29_RAMP_QUAL
          h.wd_trace.ramp_ack=true;
#ifdef G29_RAMP24
          // Never extend the software deadline by the USB acknowledgement delay.
          h.wd_start_=h.ffb_tx_started_;
#endif
#else
          h.wd_trace.watchdog_ack=true;
#endif
#ifndef G29_RAMP24
          h.wd_start_=h.now_;
#endif
          // Leave the root port active for SOF. The used latch prevents HID polling.
          h.wd_=h.wd_trace.refresh ? Wd::Refresh : Wd::Observe;
          break;
#ifdef G29_RAMP_QUAL
        case Wd::Refresh:
          h.wd_trace.stop_ack=true;
#ifdef G29_RAMP24
          h.wd_trace.stop_ms=h.now_-h.wd_start_;
#endif
          h.wd_=Wd::Restore; break;
        case Wd::Restore:
          h.wd_trace.result="stopping";
          h.wd_=Wd::Idle; h.ffb_stop(false); break;
#else
        case Wd::Refresh: {
          const unsigned gap=std::uint32_t(h.now_-h.wd_start_);
          h.wd_trace.max_gap_ms=std::max(h.wd_trace.max_gap_ms,gap);
          if (gap>=100) {
            h.ffb_stop(true);
            h.wd_trace.result="refresh_late";
            break;
          }
          h.wd_start_=h.now_;
          if (++h.wd_trace.stop_acks==10) h.wd_=Wd::Observe;
          break;
        }
        case Wd::Disable: h.wd_=Wd::Restore; break;
        case Wd::Restore:
          h.wd_trace.cleanup_ack=true; h.wd_trace.result="no_disconnect";
          h.wd_=Wd::Idle; h.ffb_stop(false); break;
#endif
        default: h.ffb_fault(); break;
      }
      return;
    }
#endif
    if (h.ffb_stop_pending_ && h.ffb_tx_stop_) {
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
      const bool boot=!h.stop_sequence_ && !h.boot_epoch_ && h.session_stop_started_ &&
          h.ffb_state_==1 && !h.closing_
#ifdef G29_RAMP24_V2
          && !h.wd_trace.cycles
#endif
          ;
      if (h.ffb_stage_>=kRampInitCount ||
          std::memcmp(t->data_buffer,kRampInit[h.stop_index()],7)!=0) {
        h.ffb_fault();
        return;
      }
      if (!boot && h.ffb_stage_>=2) { h.ffb_stage_=0; return; }
#ifdef G29_FFB_SUPERVISED_V4
      if (boot && h.native_live) {
        if (h.native_cancel && h.ffb_stage_>=2) {
          // A STOP arrived after skipping F5. Restart with the full sequence.
          h.native_live=false; h.ffb_stage_=0; return;
        }
        if (h.native_cancel) h.native_live=false;
        else if (!h.ffb_stage_) ++h.ffb_stage_; // omit only F5
      }
#endif
      if (++h.ffb_stage_ < (boot?kRampInitCount:2u)) return;
      {
#else
      if (h.ffb_stage_==0 && t->data_buffer[0]==0x13) h.ffb_stage_=1;
      else if (h.ffb_stage_==1 && t->data_buffer[0]==0xf5) {
#endif
        h.ffb_stop_pending_=false; h.ffb_stage_=0;
#ifdef RC_G29_WD24
        if (h.wd_trace.cycles && h.transfer_epoch_!=h.wd_trace.epoch)
          h.wd_trace.stop_epoch=h.transfer_epoch_;
#endif
        if (h.ffb_state_!=4) {
#ifdef G29_RAMP_QUAL
          if (h.wd_trace.stop_ack && !h.wd_trace.cleanup_ack) {
            h.wd_trace.cleanup_ack=true;
#ifdef G29_RAMP24
            h.wd_trace.result=h.wd_trace.stop_ms>150?"late_stop":"sequence_complete";
#else
            h.wd_trace.result="usb_complete";
#endif
          }
#endif
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
          // An early user STOP before automatic initialization cannot grant readiness.
#if defined(G29_FFB_SUPERVISED_V2) || defined(G29_FFB_SUPERVISED_V4) || defined(RC_PROTOTYPE)
          if (boot) {
            if (!h.transport_.connected() || h.transfer_epoch_!=h.transport_.epoch()) {
              h.ffb_fault();
              return;
            }
            h.boot_epoch_=h.transfer_epoch_;
            ++h.boot_count_;
          }
#endif
#ifdef G29_FFB_SUPERVISED_V4
          if (!boot && h.native_live) {
            h.native_live=false; h.pulse.verified=false;
            ++h.stop_sequence_;
          } else if (!h.native_live && (boot || h.stop_sequence_)) ++h.stop_sequence_;
#else
          if (boot || h.stop_sequence_) ++h.stop_sequence_;
#endif
#else
          ++h.stop_sequence_;
#endif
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
#ifdef RC_G29_LED_SILENCE
  if (!control && h.wd_==Wd::Drain && t->status==USB_TRANSFER_STATUS_CANCELED) return;
#endif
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
#ifdef RC_PROTOTYPE
          // A superseded EP0 position must never replace fresher interrupt
          // data, but its emergency button can still revoke the USB lease.
          if (proto::stop_button(p)) h.ffb_buttons(p);
#endif
        } else {
          h.ffb_buttons(p);
#ifdef RC_PROTOTYPE
          // The interrupt generation check above prevents EP0 overwriting newer
          // levels. A stationary wheel may need EP0 even for its first report.
          if (h.transport_.input(h.transfer_epoch_,p,12,h.now_)==Error::None)
            ++h.get_accepted_;
          else { ++h.get_invalid_; h.get_report_result_=3; }
#else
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
#endif
        }
      }
#ifdef RC_PROTOTYPE
      // SET_IDLE may legitimately STALL. A corrupt GET_REPORT during a
      // drive lease, however, cannot be hidden behind a good older sample.
      if (h.get_report_result_==3 && h.prototype_live_) h.ffb_stop(true);
#endif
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
#ifdef RC_G29_LED_SILENCE
  if (wd_trace.used) return;
#endif
  if (!device_ && !closing_ && pending_address_) {
    auto address=pending_address_; pending_address_=0; open(address); close_if_drained();
  }
  if (station_idle_ && reading_ && !closing_ && !idle_auto_attempted_ &&
      interface_.number==0 && observed_pid_==kPidG29Native) {
    idle_auto_attempted_=true;
    request_set_idle(5); // HID duration in 4 ms units
  }
#ifdef RC_PROTOTYPE
  const bool poll=!get_attempted_ || std::uint32_t(now-last_get_attempt_ms_)>=10;
#else
#ifdef G29_RAMP24_V2
  auto& capture=wd_trace.capture;
  const bool fast=wd_trace.cycles && wd_trace.epoch==transfer_epoch_ &&
      (wd_!=Wd::Idle || capture.sent) && capture.active(now) && ffb_state_!=4;
  const bool poll=fast ? (!ctrl_pending_ && capture.due(now)) :
#else
  const bool poll=
#ifdef G29_FFB_SUPERVISED_V4
      (pulse.active() || pulse.follow()) ? (!get_attempted_ || now-last_get_attempt_ms_>=10) :
#endif
#endif
      std::uint32_t(now-transport_.latest().local_ms)>=kPollMs &&
      (!get_attempted_ || std::uint32_t(now-last_get_attempt_ms_)>=kPollMs);
#endif
  if (station_idle_ && reading_ && !closing_ && !ctrl_pending_ &&
      interface_.number==0 && observed_pid_==kPidG29Native &&
      (observed_bcd_device_==0x6400 || observed_bcd_device_==0x6401) &&
#ifndef RC_PROTOTYPE
      (transport_.latest().valid
#ifdef G29_FFB_SUPERVISED_V4
       || native_live
#endif
      ) &&
#endif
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
