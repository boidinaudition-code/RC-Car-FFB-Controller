#include "station_core/station_core.hpp"
#include "usb_transport.hpp"
#include "../../settings/include/settings/codecs.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rc::station {
namespace {

using namespace rc::contracts;

const char* host_state_str(rc::usb::UsbHostState st) {
  switch (st) {
    case rc::usb::UsbHostState::Disconnected: return "disconnected";
    case rc::usb::UsbHostState::ConnectedCompat: return "compat";
    case rc::usb::UsbHostState::Switching: return "switching";
    case rc::usb::UsbHostState::NativeReady: return "native_ready";
    case rc::usb::UsbHostState::Fault: return "fault";
  }
  return "unknown";
}

std::string format_diagnostic_json(const rc::usb::UsbRuntimeSnapshot& s) {
  char buf[320];
  std::snprintf(buf, sizeof(buf),
                "{\"state\":\"%s\",\"claimed\":%s,\"epoch\":%lu,\"vid\":\"%04X\",\"pid\":\"%04X\",\"bcd\":\"%04X\",\"report_seq\":%lu,\"report_valid\":%s,\"err\":%u,\"sw_state\":%u,\"sw_attempts\":%u}",
                host_state_str(s.state), s.interface_claimed ? "true" : "false",
                static_cast<unsigned long>(s.usb_epoch), s.device.vid, s.device.pid,
                s.device.bcd_device, static_cast<unsigned long>(s.report_seq),
                s.last_report_valid ? "true" : "false", static_cast<unsigned>(s.last_error),
                static_cast<unsigned>(s.mode_switch_state), s.mode_switch_attempts);
  return buf;
}

std::string format_raw_report_json(const std::vector<std::uint8_t>& bytes,
                                   std::uint32_t seq, std::uint32_t local_ms) {
  char hex[132]{};
  std::size_t pos = 0;
  for (std::size_t i = 0; i < bytes.size() && pos + 2 < sizeof(hex); ++i) {
    std::snprintf(hex + pos, sizeof(hex) - pos, "%02X", bytes[i]);
    pos += 2;
  }
  char buf[256];
  std::snprintf(buf, sizeof(buf),
                "{\"report_valid\":true,\"seq\":%lu,\"local_ms\":%lu,\"len\":%u,\"hex\":\"%s\"}",
                static_cast<unsigned long>(seq), static_cast<unsigned long>(local_ms),
                static_cast<unsigned>(bytes.size()), hex);
  return buf;
}

const ParameterSpec* find_meta(ParamId id) {
  for (const auto& m : kParameters) {
    if (m.id == static_cast<std::uint16_t>(id)) return &m;
  }
  return nullptr;
}

std::size_t param_index(ParamId id) {
  return static_cast<std::size_t>(id);
}

std::uint16_t crc16_ccitt(const std::uint8_t* data, std::size_t len) {
  std::uint16_t crc = 0xFFFFu;
  for (std::size_t i = 0; i < len; ++i) {
    crc ^= static_cast<std::uint16_t>(data[i]) << 8;
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 0x8000u) ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021u)
                            : static_cast<std::uint16_t>(crc << 1);
    }
  }
  return crc;
}

int popcount_u32(std::uint32_t v) {
  int c = 0;
  while (v != 0) {
    c += static_cast<int>(v & 1u);
    v >>= 1;
  }
  return c;
}

} // namespace

void ButtonTracker::invalidate() {
  blocked_until_release_ |= prev_buttons_;
  prev_buttons_ = 0;
  for (auto& d : dpad_) {
    d = DpadRepeatState{};
  }
  for (auto& t : press_ms_) {
    t = 0;
  }
}

bool ButtonTracker::step_dpad(DpadRepeatState& st, bool level, std::uint32_t now_ms) {
  bool trigger = false;
  if (level && !st.prev) {
    st.pressed_at_ms = now_ms;
    st.last_repeat_ms = now_ms;
    trigger = true;
  } else if (level && st.prev) {
    if (now_ms - st.pressed_at_ms >= kRepeatDelayMs &&
        now_ms - st.last_repeat_ms >= kRepeatIntervalMs) {
      st.last_repeat_ms = now_ms;
      trigger = true;
    }
  }
  st.prev = level;
  return trigger;
}

ButtonEvents ButtonTracker::update(std::uint32_t now_ms, std::uint32_t usb_epoch, bool input_valid,
                                   std::uint8_t dpad_nibble,
                                   std::uint32_t buttons_25bit) {
  ButtonEvents ev{};
  const std::uint32_t masked = buttons_25bit & 0x01FFFFFFu;

  if (!input_valid) {
    if (initialized_) {
      invalidate();
      ev.invalidated = true;
    }
    return ev;
  }

  if (!initialized_ || usb_epoch != last_epoch_) {
    initialized_ = true;
    last_epoch_ = usb_epoch;
    // Tout bouton deja presse a la connexion doit etre relache avant d'emettre un front.
    blocked_until_release_ = masked;
    prev_buttons_ = 0;
    for (auto& d : dpad_) d = DpadRepeatState{};
    for (auto& t : press_ms_) t = 0;
    ev.invalidated = true;
    return ev;
  }

  // Debloquer les boutons relaches
  blocked_until_release_ &= masked;
  const std::uint32_t effective = masked & ~blocked_until_release_;

  ev.raw_pressed_edges = effective & ~prev_buttons_;
  ev.raw_released_edges = prev_buttons_ & ~effective;
  ev.raw_held = effective;
  ev.combo_active = popcount_u32(effective) >= 2;

  for (int i = 0; i < 25; ++i) {
    const std::uint32_t bit = (1u << i);
    if (ev.raw_pressed_edges & bit) {
      press_ms_[i] = now_ms;
    }
    if (effective & bit) {
      ev.held_duration_ms[i] = now_ms - press_ms_[i];
    } else {
      press_ms_[i] = 0;
    }
  }

  prev_buttons_ = effective;

  const bool dpad_up = (dpad_nibble == 0 || dpad_nibble == 1 || dpad_nibble == 7);
  const bool dpad_right = (dpad_nibble == 1 || dpad_nibble == 2 || dpad_nibble == 3);
  const bool dpad_down = (dpad_nibble == 3 || dpad_nibble == 4 || dpad_nibble == 5);
  const bool dpad_left = (dpad_nibble == 5 || dpad_nibble == 6 || dpad_nibble == 7);
  ev.dpad_up_nav = step_dpad(dpad_[0], dpad_up, now_ms);
  ev.dpad_down_nav = step_dpad(dpad_[1], dpad_down, now_ms);
  ev.dpad_left_nav = step_dpad(dpad_[2], dpad_left, now_ms);
  ev.dpad_right_nav = step_dpad(dpad_[3], dpad_right, now_ms);
  return ev;
}

ParamStore::ParamStore() {
  for (const auto& m : kParameters) {
    if (m.id < values_.size()) {
      values_[m.id] = m.default_value;
    }
  }
}

std::int32_t ParamStore::get(ParamId id) const {
  const auto idx = param_index(id);
  if (idx >= values_.size()) return 0;
  const auto& p=profiles_[values_[2]];
  switch (idx) {
    case 1: return p.gain_pct;
    case 5: return p.center_pct;
    case 6: return p.damping_pct;
    case 7: return p.lateral_pct;
    case 8: return p.yaw_pct;
    case 9: return p.road_pct;
    default: return values_[idx];
  }
}

bool ParamStore::begin_edit(ParamId id) {
  const auto* m = find_meta(id);
  if (!m) return false;
  editing_param_ = id;
  candidate_ = get(id);
  return true;
}

bool ParamStore::adjust_candidate(int delta_steps) {
  const auto* m = find_meta(editing_param_);
  if (!m) return false;
  std::int32_t next = candidate_ + static_cast<std::int32_t>(delta_steps) * m->step;
  next = std::clamp(next, m->minimum, m->maximum);
  if (next == candidate_) return false;
  candidate_ = next;
  return true;
}

bool ParamStore::commit_edit() {
  const auto* m = find_meta(editing_param_);
  if (!m) return false;
  const std::int32_t clamped = std::clamp(candidate_, m->minimum, m->maximum);
  const auto idx = param_index(editing_param_);
  if (get(editing_param_) != clamped) {
    auto& p=profiles_[values_[2]];
    switch (idx) {
      case 1: p.gain_pct=clamped; break;
      case 5: p.center_pct=clamped; break;
      case 6: p.damping_pct=clamped; break;
      case 7: p.lateral_pct=clamped; break;
      case 8: p.yaw_pct=clamped; break;
      case 9: p.road_pct=clamped; break;
      default: values_[idx]=clamped; break;
    }
    ++param_revision_;
  }
  editing_param_ = ParamId::None;
  candidate_ = 0;
  return true;
}

// Bench record v1: OrdinaryV2 + range, wheel center, pedal endpoints + outer CRC.
BenchRecord ParamStore::record() const {
  BenchRecord b{};
  OrdinaryRecordV2 r{};
  r.revision=param_revision_;
  auto& v=r.settings;
  v.profiles=profiles_; v.profile_id=values_[2];
  v.accel_limit_pct=values_[3]; v.brightness_pct=values_[4];
  v.steering_expo_pct=values_[13]; v.accel_progress_pct=values_[14];
  if (!settings::OrdinaryV2{}.encode(r,{b.data(),34}).value) return {};
  settings::put(b.data()+34,values_[10],2);
  settings::put(b.data()+36,calibration_.center,2);
  std::copy_n(calibration_.rest.begin(),3,b.begin()+38);
  std::copy_n(calibration_.full.begin(),3,b.begin()+41);
  settings::put(b.data()+44,calibration_.left,2);
  settings::put(b.data()+46,calibration_.right,2);
  settings::put(b.data()+48,settings::crc16({b.data(),48}),2);
  return b;
}

bool ParamStore::restore(const BenchRecord& b) {
  if (settings::get(b.data()+48,2)!=settings::crc16({b.data(),48})) return false;
  const auto decoded=settings::OrdinaryV2{}.decode({b.data(),34});
  const auto range=settings::get(b.data()+34,2);
  Calibration c{};
  c.left=settings::get(b.data()+44,2);
  c.right=settings::get(b.data()+46,2);
  c.center=settings::get(b.data()+36,2);
  std::copy_n(b.begin()+38,3,c.rest.begin());
  std::copy_n(b.begin()+41,3,c.full.begin());
  if (!decoded.value || !valid_parameter_value(10,range) || !c.valid()) return false;
  const auto& v=decoded.value->settings;
  if (v.ffb_preference || !decoded.value->revision) return false;
  profiles_=v.profiles; values_[2]=v.profile_id;
  values_[3]=v.accel_limit_pct; values_[4]=v.brightness_pct;
  values_[10]=range; values_[13]=v.steering_expo_pct; values_[14]=v.accel_progress_pct;
  calibration_=c;
  param_revision_=saved_revision_=decoded.value->revision;
  cancel_edit();
  return true;
}

void ParamStore::cancel_edit() {
  editing_param_ = ParamId::None;
  candidate_ = 0;
}

StationApp::StationApp(std::uint64_t station_boot, std::uint64_t cyd_epoch)
    : station_boot_(station_boot), cyd_epoch_(cyd_epoch) {}

std::uint8_t StationApp::max_selection_for_page(std::uint8_t page) const {
  // Page 2 (Réglages rapides): 6 lignes (0-5), Page 3 (FFB avancé): 6 lignes (0-5)
  return (page == 2 || page == 3) ? 5 : 4;
}

std::optional<ParamId> StationApp::param_for_selection(std::uint8_t page, std::uint8_t sel) const {
  if (page == 5 && sel == 3 && vehicle_visible_) return ParamId::AccelLimitPct;
  if (page == 2) {
    // Page Réglages rapides (selon UI approuvée) :
    // 0: Gain FFB global, 1: Profil actif, 2: Luminosité, 3: Expo direction,
    // 4: Progressivité accélérateur, 5: Plage volant
    switch (sel) {
      case 0: return ParamId::GainPct;
      case 1: return ParamId::ProfileId;
      case 2: return ParamId::BrightnessPct;
      case 3: return ParamId::SteeringExpoPct;
      case 4: return ParamId::AccelProgressPct;
      case 5: return ParamId::WheelRangeDeg;
      default: return std::nullopt;
    }
  }
  if (page == 3) {
    // Page FFB avancé (selon UI approuvée) :
    // 0: Recentrage, 1: Amortissement, 2: Effort latéral, 3: Lacet, 4: Bosses, 5: Gain global
    switch (sel) {
      case 0: return ParamId::CenterPct;
      case 1: return ParamId::DampingPct;
      case 2: return ParamId::LateralPct;
      case 3: return ParamId::YawPct;
      case 4: return ParamId::RoadPct;
      case 5: return ParamId::GainPct;
      default: return std::nullopt;
    }
  }
  return std::nullopt;
}

// Vérifie si une action logique a été pressée (front montant).
// Pour Validate, accepte aussi le centre de la molette (bit 23) comme alternative.
bool StationApp::action_pressed(const ButtonEvents& ev, LogicalAction action) const {
  std::uint8_t bit = kUnmappedBit;
  switch (action) {
    case LogicalAction::Validate: bit = button_map_.validate_bit; break;
    case LogicalAction::Cancel: bit = button_map_.cancel_bit; break;
    case LogicalAction::Home: bit = button_map_.home_bit; break;
    case LogicalAction::FfbOff: bit = button_map_.ffb_off_bit; break;
    case LogicalAction::Disarm: bit = button_map_.disarm_bit; break;
    case LogicalAction::ArmHold: bit = button_map_.arm_hold_bit; break;
    case LogicalAction::Stop: bit = button_map_.stop_bit; break;
    case LogicalAction::DegradedToggle: bit = button_map_.degraded_bit; break;
  }
  if (bit >= 25) return false;
  const std::uint32_t mask = 1u << bit;
  // Validate accepte aussi le centre molette (bit 23) si mappé ou par défaut.
  if (action == LogicalAction::Validate) {
    return (ev.raw_pressed_edges & mask) != 0 || (ev.raw_pressed_edges & (1u << 23)) != 0;
  }
  return (ev.raw_pressed_edges & mask) != 0;
}

bool StationApp::stable() {
  std::array<int,64> values{};
  if (count_<10) return false;
  std::array<int,3> med{};
  for (unsigned axis=0;axis<3;++axis) {
    unsigned n=0, prev=0;
    for (unsigned i=0;i<count_;++i) {
      const auto& item=history_[(cursor_+63-i)%64];
      const unsigned age=clock_-item.ms;
      if (age-prev>100) return false;
      prev=age;
      values[n++]=item.axes[axis];
      if (age>=500) break;
    }
    if (n<10 || prev<500) return false;
    std::sort(values.begin(),values.begin()+n);
    if (values[n-1]-values[0]>(axis==0?327:2) && (axis!=0 || subpage_==2)) return false;
    med[axis]=(values[(n-1)/2]+values[n/2])/2;
  }
  sample_center_=med[0];
  sample_pedals_={std::uint8_t(med[1]),std::uint8_t(med[2]),255};
  return true;
}

void StationApp::capture_step() {
  activity_=clock_;
  if (saving_) return;
  if (cal_step_==5) {
    if (!pending_.valid()) { capture_reason_=Reason::OutOfRange; return; }
    params_.calibrate(pending_);
    if (prototype_) captured_here_ |= subpage_ == 2 ? 1u : 2u;
    saving_=true;
    capture_reason_=Reason::Busy;
    disable_steering_display();
    return;
  }
  capture_reason_=Reason::NotNeutral;
  if (!stable()) return;
  capture_reason_=Reason::OutOfRange;
  if (subpage_==2) {
    if (sample_pedals_[0]<240 || sample_pedals_[1]<240) return;
    if (cal_step_==1) {
      if (sample_center_<29768 || sample_center_>35768) return;
      pending_.center=sample_center_;
    } else if (cal_step_==2) {
      if (sample_center_+13107>pending_.center) return;
      pending_.left=sample_center_;
    } else if (cal_step_==3) {
      pending_.right=sample_center_;
      if (!pending_.valid()) return;
    } else {
      const unsigned half=std::min(pending_.center-pending_.left,pending_.right-pending_.center);
      if (unsigned(std::abs(int(sample_center_)-int(pending_.center)))>half/50) return;
    }
  } else if (cal_step_==1) {
    if (sample_pedals_[0]<240 || sample_pedals_[1]<240) return;
    pending_.rest=sample_pedals_;
  } else {
    for (unsigned i=0;i<2;++i) {
      if (cal_step_==i+2) {
        if (sample_pedals_[i]>55) return;
      } else if (std::abs(sample_pedals_[i]-pending_.rest[i])>7) return;
    }
    if (cal_step_<4) pending_.full[cal_step_-2]=sample_pedals_[cal_step_-2];
  }
  count_=cursor_=0;
  capture_reason_=Reason::None;
  if (++cal_step_==5) ui_mode_=3;
}

void StationApp::handle_navigation(const ButtonEvents& ev) {
  pressed_ |= ev.raw_pressed_edges;
  released_ |= ev.raw_released_edges;
  if (prototype_) {
    if (blocked_step_ || ev.invalidated) {
      cancel_controls();
      return;
    }
    if (wizard_.visible()) {
      const bool home = action_pressed(ev,LogicalAction::Home);
      if (home || action_pressed(ev,LogicalAction::Cancel)) {
        wizard_.close();
        if (home) { page_=1; selection_=0; }
      } else if (!ev.combo_active && !controls_locked_ && action_pressed(ev,LogicalAction::Validate)) {
        wizard_.confirm(clock_);
      } else if (!ev.raw_held && ev.dpad_up_nav && !controls_locked_) {
        wizard_.confirm(clock_, true);
      }
      return;
    }
  }
  if (waiting_stop_) {
    if (ev.invalidated || action_pressed(ev,LogicalAction::Cancel) ||
        action_pressed(ev,LogicalAction::Home)) abort_calibration();
    return;
  }
  if (subpage_ && (action_pressed(ev,LogicalAction::Stop) ||
      action_pressed(ev,LogicalAction::FfbOff) || action_pressed(ev,LogicalAction::Disarm))) {
    abort_calibration();
    return;
  }
  if (ev.invalidated || action_pressed(ev,LogicalAction::Home)) abort_calibration();
  if (subpage_) {
    if (action_pressed(ev,LogicalAction::Cancel)) abort_calibration();
    else if (calibration_allowed_ && action_pressed(ev,LogicalAction::Validate)) capture_step();
    return;
  }
  if (ev.invalidated) {
    if (ui_mode_ == 1) {
      params_.cancel_edit();
      ui_mode_ = 0;
    }
    return;
  }

  if (action_pressed(ev, LogicalAction::Home)) {
    if (ui_mode_ == 1) {
      params_.cancel_edit();
      ui_mode_ = 0;
    }
    page_ = 1;
    selection_ = 0;
    return;
  }

  if (ui_mode_ == 1) {
    // En mode édition : Croix OU centre molette = validation, Rond = annulation
    // Molette CW/CCW = incrément/décrément d'un pas
    if (action_pressed(ev, LogicalAction::Cancel)) {
      params_.cancel_edit();
      ui_mode_ = 0;
      return;
    }
    if (action_pressed(ev, LogicalAction::Validate)) {
      params_.commit_edit();
      ui_mode_ = 0;
      return;
    }
    // Molette horaire (bit 21) : +1 pas
    if (ev.raw_pressed_edges & (1u << 21)) {
      params_.adjust_candidate(+1);
      return;
    }
    // Molette antihoraire (bit 22) : -1 pas
    if (ev.raw_pressed_edges & (1u << 22)) {
      params_.adjust_candidate(-1);
      return;
    }
    // D-pad haut/bas aussi pour compatibilité
    if (ev.dpad_up_nav || ev.dpad_right_nav) {
      params_.adjust_candidate(+1);
    } else if (ev.dpad_down_nav || ev.dpad_left_nav) {
      params_.adjust_candidate(-1);
    }
    return;
  }

  // Mode VIEW (ui_mode_ == 0)
  // Rond : annulation et retour à la page 1 (accueil)
  if (action_pressed(ev, LogicalAction::Cancel) && page_ != 1) {
    page_ = 1;
    selection_ = 0;
    return;
  }

  // D-pad gauche/droite : changement de page
  if (ev.dpad_left_nav) {
    page_ = (page_ <= 1) ? 5 : static_cast<std::uint8_t>(page_ - 1);
    selection_ = 0;
    return;
  }
  if (ev.dpad_right_nav) {
    page_ = (page_ >= 5) ? 1 : static_cast<std::uint8_t>(page_ + 1);
    selection_ = 0;
    return;
  }

  // D-pad haut/bas : sélection
  const std::uint8_t max_sel = max_selection_for_page(page_);
  if (ev.dpad_up_nav && selection_ > 0) {
    --selection_;
  } else if (ev.dpad_down_nav && selection_ < max_sel) {
    ++selection_;
  }

  // Croix OU centre molette : entrée en édition (pages 2 et 3) ou validation
  if (action_pressed(ev, LogicalAction::Validate)) {
    if (prototype_ && controls_locked_) return;
    if (prototype_ && page_ == 5 && selection_ == 2 && !ev.combo_active) {
      wizard_.open(clock_);
    } else if (page_ == 1) {
      page_ = 2;
      selection_ = 0;
    } else if (page_==5 && selection_<2 && calibration_allowed_) {
      activity_=clock_;
      waiting_stop_=stop_requested_=true;
      disable_steering_display();
    } else if (auto pid = param_for_selection(page_, selection_)) {
      if (params_.begin_edit(*pid)) {
        ui_mode_ = 1;
      }
    }
  }
}

bool StationApp::enable_steering_display() {
  if (!steering_identity_ok_ || !qual_.report_fresh) return false;
  steering_display_enabled_=true;
  return true;
}

void StationApp::step(std::uint32_t now_ms, const rc::usb::UsbRuntimeSnapshot& usb_snap) {
  pressed_ = released_ = observed_ = 0;
  blocked_step_ = false;
  const bool native_ready =
      (usb_snap.state == rc::usb::UsbHostState::NativeReady) && usb_snap.interface_claimed;

  if (qual_.usb_native_ready && !native_ready) {
    ++stats_.usb_disconnects;
  }
  if (usb_snap.usb_epoch != last_usb_epoch_) {
    const bool is_epoch_change = (last_usb_epoch_ != 0);
    if (is_epoch_change) ++stats_.usb_epoch_changes;
    disable_steering_display();
    if (prototype_) cancel_controls();
    abort_calibration();
    captured_here_ = 0;
    last_usb_epoch_ = usb_snap.usb_epoch;
    last_report_seq_ = 0;
    last_report_local_ms_ = 0;
    decoded_ = DecodedInput{};
    last_report_crc_ = 0;
    last_report_len_ = 0;
    // Réinitialiser les qualifications lors d'un changement d'epoch USB
    if (is_epoch_change) {
      pedal_map_.confirmed = false;
      button_map_ = ButtonMapConfig{};
    }
  }

  // A dropped event breaks continuity. Stay inhibited until station restart.
  const bool hid_loss = usb_snap.hid_dropped != 0;
  qual_.usb_native_ready = native_ready && !hid_loss;

  // Auto-configuration du mapping pédales et boutons dès que natif prêt (une fois par epoch USB)
  if (native_ready && usb_snap.usb_epoch != 0 && usb_snap.usb_epoch != auto_configured_epoch_) {
    auto_configured_epoch_ = usb_snap.usb_epoch;
    if (!pedal_map_.confirmed) {
      auto_configure_pedal_map();
    }
    if (button_map_.validate_bit >= 25 && button_map_.cancel_bit >= 25 && button_map_.home_bit >= 25) {
      auto_configure_button_map();
    }
  }

  const bool new_sample=usb_snap.report_seq!=last_report_seq_;
  if (native_ready && usb_snap.last_report_valid && usb_snap.last_report_bytes.size() == 12) {
    if (usb_snap.report_seq != last_report_seq_) {
      last_report_seq_ = usb_snap.report_seq;
      last_report_local_ms_ = usb_snap.hid_batch_valid ? usb_snap.last_report_ms : now_ms;
      // La direction reste explicitement non qualifiee tant que 24 V non qualifie.
      if (const auto raw = rc::g29::decode_native_report(usb_snap.last_report_bytes.data(),
                                                         usb_snap.last_report_bytes.size())) {
        decoded_.valid = true;
        decoded_.dpad_nibble = raw->dpad;
        decoded_.buttons_25bit = raw->buttons_mask;
        decoded_.raw_steering_le16 = raw->steering_le16;
        decoded_.raw_pedal_ch0 = raw->pedals[0];
        decoded_.raw_pedal_ch1 = raw->pedals[1];
        decoded_.raw_pedal_ch2 = raw->pedals[2];
        decoded_.pedal_ch0_permille = rc::g29::pedal_byte_to_permille(raw->pedals[0]);
        decoded_.pedal_ch1_permille = rc::g29::pedal_byte_to_permille(raw->pedals[1]);
        decoded_.pedal_ch2_permille = rc::g29::pedal_byte_to_permille(raw->pedals[2]);
      } else {
        decoded_ = DecodedInput{};
      }
      last_report_len_ = static_cast<std::uint8_t>(usb_snap.last_report_bytes.size());
      last_report_crc_ = crc16_ccitt(usb_snap.last_report_bytes.data(),
                                     usb_snap.last_report_bytes.size());
    }
  } else if (!native_ready) {
    decoded_ = DecodedInput{};
    last_report_len_ = 0;
    last_report_crc_ = 0;
  }

  // Le G29 peut suspendre les rapports HID au repos ; une donnee est fraiche si recue recemment
  // et l'etat USB reste toujours pilote par usb_native_ready.
  qual_.report_fresh = native_ready && !hid_loss && decoded_.valid && (last_report_local_ms_ != 0) &&
                       (now_ms - last_report_local_ms_ < kReportStaleMs);

  // Validité des pédales : mapping confirmé ET rapport frais
  qual_.pedals_qualified = native_ready && decoded_.valid && pedal_map_.confirmed && qual_.report_fresh;
  // Display only, explicit operator confirmation of powered/calibrated wheel.
  steering_identity_ok_ = native_ready && usb_snap.device.vid==0x046d &&
      usb_snap.device.pid==0xc24f && usb_snap.device.bcd_device==0x6401 &&
      usb_snap.device.has_interface_0;
  if (!steering_identity_ok_ || hid_loss) {
    captured_here_ = 0;
    disable_steering_display();
  }
  if (prototype_steering_ && !waiting_stop_ && !subpage_) enable_steering_display();
  qual_.steering_qualified = steering_display_enabled_ && qual_.report_fresh &&
      qual_.pedals_qualified;
  // Boutons qualifiés : mapping configuré ET rapport frais
  qual_.buttons_qualified =
      (button_map_.validate_bit < 25) && (button_map_.cancel_bit < 25) &&
      (button_map_.home_bit < 25) && qual_.report_fresh;

  clock_=now_ms;
  ffb_state_=usb_snap.ffb_state;
  const bool healthy=steering_identity_ok_ && qual_.pedals_qualified && cyd_ok(now_ms) &&
      (!prototype_ || (usb_snap.last_report_valid && usb_snap.last_report_bytes.size()==12 &&
                       usb_snap.usb_epoch && usb_snap.stop_epoch==usb_snap.usb_epoch &&
                       !usb_snap.ffb_errors));
  calibration_allowed_=healthy && ffb_state_==0 && usb_snap.stop_sequence!=0 &&
                       (!prototype_ || !controls_locked_);
  if (waiting_stop_) {
    if (!healthy || ffb_state_>1 || now_ms-activity_>=1500) abort_calibration();
    else if (calibration_allowed_ && usb_snap.stop_sequence!=stop_sequence_) {
      waiting_stop_=false;
      count_=cursor_=0;
      pending_=params_.calibration();
      subpage_=2+selection_; ui_mode_=2; cal_step_=1;
    }
  }
  stop_sequence_=usb_snap.stop_sequence;
  if (subpage_ && (!calibration_allowed_ || now_ms-activity_>=60000)) abort_calibration();
  // Keep the entire 500 ms stability window even when the station polls
  // faster than 125 Hz. The HID event FIFO remains processed in full.
  if (subpage_ && new_sample && (!count_ ||
      last_report_local_ms_ - history_[(cursor_+63)%64].ms >= (prototype_ ? 10u : 1u))) {
    history_[cursor_]={last_report_local_ms_,{decoded_.raw_steering_le16,
        decoded_.raw_pedal_ch0,decoded_.raw_pedal_ch1}};
    cursor_=(cursor_+1)%64;
    if (count_<64) ++count_;
  }
  if (prototype_) {
    if (!healthy || !qual_.buttons_qualified) {
      blocked_step_ = true;
      cancel_controls();
    }
    wizard_.tick(now_ms, calibration_allowed_ && qual_.buttons_qualified &&
                 qual_.steering_qualified && !waiting_stop_ && !ui_mode_ &&
                 !params_.is_dirty() && !params_.is_editing());
  }
  observed_ = held_this_step();
  const auto observe_controls = [&]() {
    if (!prototype_) return;
    for (const auto bit : {button_map_.stop_bit, button_map_.disarm_bit,
                           button_map_.ffb_off_bit, button_map_.arm_hold_bit}) {
      if (bit < 25 && (observed_ & (1u << bit))) blocked_step_ = true;
    }
    if (blocked_step_) cancel_controls();
  };
  if (usb_snap.hid_batch_valid) {
    // Prevalidate the entire bounded batch before applying any UI action.
    bool valid = native_ready && !hid_loss;
    for (const auto& ev : usb_snap.hid_batch) {
      if (ev.epoch != usb_snap.usb_epoch || ev.size != 12 ||
          now_ms - ev.timestamp_ms >= kReportStaleMs) { valid = false; continue; }
      const auto raw = rc::g29::decode_native_report(ev.data.data(), ev.size);
      if (!raw || (prototype_ && !raw->dpad_is_valid())) { valid = false; continue; }
      observed_ |= raw->buttons_mask;
      if (prototype_) {
        // An excursion within the batch must not disappear behind a neutral
        // final report. The runtime also checks calibrated pre-curve axes.
        const auto& cal = params_.calibration();
        if (std::abs(int(raw->steering_le16)-int(cal.center)) > 400 ||
            int(raw->pedals[0]) + 3 < cal.rest[0] || int(raw->pedals[1]) + 3 < cal.rest[1] ||
            int(raw->pedals[2]) + 3 < cal.rest[2]) wizard_.invalidate();
      }
    }
    if (!valid) {
      qual_.usb_native_ready = false;
      qual_.report_fresh = qual_.pedals_qualified = qual_.buttons_qualified = false;
      disable_steering_display();
      decoded_ = DecodedInput{};
      last_btn_events_ = btn_tracker_.update(now_ms, usb_snap.usb_epoch, false, 8, 0);
      handle_navigation(last_btn_events_);
      return;
    }
    observe_controls();
    // Process press/release in FIFO order, never replay the latest snapshot.
    for (const auto& ev : usb_snap.hid_batch) {
      const auto raw = rc::g29::decode_native_report(ev.data.data(), ev.size);
      last_btn_events_ = btn_tracker_.update(ev.timestamp_ms, ev.epoch, true,
                                             raw->dpad, raw->buttons_mask);
      handle_navigation(last_btn_events_);
    }
  } else {
    observe_controls();
    last_btn_events_ = btn_tracker_.update(now_ms, usb_snap.usb_epoch, qual_.report_fresh,
                                           decoded_.dpad_nibble, decoded_.buttons_25bit);
    handle_navigation(last_btn_events_);
  }
}

bool StationApp::on_ui_status(const UiStatus& ui, std::uint64_t station_boot,
                              std::uint64_t cyd_epoch, std::uint32_t now_ms) {
  if (station_boot != station_boot_ || cyd_epoch != cyd_epoch_) {
    return false;
  }
  if (prototype_ && has_ui_status_ && !ui.render_fault &&
      (!sequence_newer(ui.rendered_snapshot_seq, last_ui_status_.rendered_snapshot_seq) ||
       !sequence_newer(ui.render_counter, last_ui_status_.render_counter))) return false;
  if (prototype_ && (ui.render_fault || (has_ui_status_ &&
      now_ms - last_ui_status_ms_ >= kCydTimeoutMs))) cancel_controls();
  last_ui_status_ = ui;
  last_ui_status_ms_ = now_ms;
  has_ui_status_ = true;
  ++stats_.ui_status_rx;
  return true;
}

bool StationApp::cyd_ok(std::uint32_t now_ms) const {
  return has_ui_status_ && (now_ms - last_ui_status_ms_ < kCydTimeoutMs) &&
         (last_ui_status_.render_fault == 0);
}

bool StationApp::should_emit_snapshot(std::uint32_t now_ms) const {
  return !has_sent_snapshot_ || (now_ms - last_snapshot_tx_ms_ >= kSnapshotPeriodMs);
}

void StationApp::mark_snapshot_sent(std::uint32_t now_ms) {
  has_sent_snapshot_ = true;
  last_snapshot_tx_ms_ = now_ms;
  ++stats_.snapshots_sent;
}

bool StationApp::should_emit_diag(std::uint32_t now_ms) const {
  if (page_ != 5) return false;
  return !has_sent_diag_ || (now_ms - last_diag_tx_ms_ >= kDiagPeriodMs);
}

void StationApp::mark_diag_sent(std::uint32_t now_ms) {
  has_sent_diag_ = true;
  last_diag_tx_ms_ = now_ms;
  ++stats_.diags_sent;
}

Snapshot StationApp::build_snapshot(std::uint32_t now_ms) const {
  Snapshot s{};
  // Securite V1 : jamais ARMED, jamais ARM_PENDING, jamais FFB/radio/actionneur.
  s.local_state = State::Disarmed;
  s.car_state = State::Unknown;
  s.car_fault = 0;
  s.page = page_;
  s.selection = selection_;
  s.ui_mode = ui_mode_;
  s.subpage = subpage_;
  if (subpage_) { s.reason=capture_reason_; s.calibration_step=cal_step_; s.calibration_total=5; }
  s.edit_param = (ui_mode_ == 1) ? static_cast<std::uint16_t>(params_.editing_param()) : 0;
  s.candidate = (ui_mode_ == 1) ? params_.candidate() : 0;
  s.param_revision = params_.param_revision();
  s.saved_revision = params_.saved_revision();

  s.gain_pct = static_cast<std::uint8_t>(params_.get(ParamId::GainPct));
  s.profile_id = static_cast<std::uint8_t>(params_.get(ParamId::ProfileId));
  s.accel_limit_pct = static_cast<std::uint8_t>(params_.get(ParamId::AccelLimitPct));
  s.brightness_pct = static_cast<std::uint8_t>(params_.get(ParamId::BrightnessPct));
  s.center_pct = static_cast<std::uint8_t>(params_.get(ParamId::CenterPct));
  s.damping_pct = static_cast<std::uint8_t>(params_.get(ParamId::DampingPct));
  s.lateral_pct = static_cast<std::uint8_t>(params_.get(ParamId::LateralPct));
  s.yaw_pct = static_cast<std::uint8_t>(params_.get(ParamId::YawPct));
  s.road_pct = static_cast<std::uint8_t>(params_.get(ParamId::RoadPct));
  s.wheel_range_deg = static_cast<std::uint16_t>(params_.get(ParamId::WheelRangeDeg));
  s.steering_expo_pct = static_cast<std::uint8_t>(params_.get(ParamId::SteeringExpoPct));
  s.accel_progress_pct = static_cast<std::uint8_t>(params_.get(ParamId::AccelProgressPct));
  s.ffb_preference = static_cast<std::uint8_t>(params_.get(ParamId::FfbPreference));

  std::uint16_t flags = (1u << 6) | (1u << 11); // CONFIG_OK | FFB_LOCKED
  // Existing CYD convention: BENCH hides unqualified steering. No arm authority.
  if (!(steering_identity_ok_ && qual_.report_fresh && qual_.pedals_qualified)) flags |= (1u << 10);
  if (qual_.usb_native_ready) flags |= (1u << 0);            // USB_OK
  if (cyd_ok(now_ms)) flags |= (1u << 5);                    // CYD_OK
  if (params_.is_dirty()) flags |= (1u << 8);                // DIRTY
  if (ffb_state_==3) {
    flags &= ~(1u<<11);
    flags |= (1u<<3);
  } else if (ffb_state_==4) s.reason=Reason::Usb;
  else if (ffb_state_==1 || waiting_stop_) s.reason=Reason::Busy;
  else if (ffb_state_==2 || !stop_sequence_ || !steering_identity_ok_ || !qual_.report_fresh)
    s.reason=Reason::FfbLocked;
  s.flags = flags;

  auto channel_permille = [&](std::uint8_t ch) -> std::uint16_t {
    if (ch>=3) return 0;
    const auto& c=params_.calibration();
    const int raw[]={decoded_.raw_pedal_ch0,decoded_.raw_pedal_ch1,decoded_.raw_pedal_ch2};
    const int span=c.rest[ch]-c.full[ch];
    return std::clamp(((c.rest[ch]-raw[ch])*1000+span/2)/span,0,1000);
  };

  // Validité Snapshot (contrat v5) :
  // bit 1: INPUT_AXES (requis par wire::valid si accel/brake/steering != 0)
  // Les bits 9, 10, 11 sont réservés aux sentinelles ESC/IMU/cap (ne pas les mettre sans voiture).
  s.validity = 0;
  if (qual_.pedals_qualified || qual_.steering_qualified) {
    s.validity |= (1u << 1);  // INPUT_AXES
  }

  // Physical full travel, signed permille (+left per contracts.md), no driving expo or range applied.
  const std::int32_t center=params_.calibration().center;
  const std::int32_t delta=static_cast<std::int32_t>(decoded_.raw_steering_le16)-center;
  const auto& cal=params_.calibration();
  const std::int32_t span=delta<0 ? center-int(cal.left) : int(cal.right)-center;
  const auto direction=std::abs(delta)<=400 ? 0 : std::clamp<std::int32_t>(-delta*1000/span,-1000,1000);
  s.steering = (steering_identity_ok_ && qual_.report_fresh && qual_.pedals_qualified) ? static_cast<std::int16_t>(direction) : 0;
  s.accel = qual_.pedals_qualified ? channel_permille(pedal_map_.accel_channel) : 0;
  s.brake = qual_.pedals_qualified ? channel_permille(pedal_map_.brake_channel) : 0;

  s.ffb_cap_permille = 0;
  s.ffb_permille = 0;
  if (prototype_) {
    s.flags &= ~(1u << 10);
    // A real, unexpected active FFB indication must never be hidden
    // behind a CAL_IMU snapshot, even during interlock loss.
    if (!(s.flags & (1u<<3))) wizard_.project(s, now_ms);
  }
  return s;
}

Diag StationApp::build_diag(std::uint32_t snapshot_seq) const {
  Diag d{};
  d.snapshot_seq = (snapshot_seq == 0) ? 1u : snapshot_seq;
  d.station_version = 0x01000000u;
  d.diag_validity = (1u << 2); // station_version
  if (qual_.usb_native_ready && decoded_.valid) {
    d.diag_validity |= (1u << 0) | (1u << 1) | (1u << 5); // buttons | raw_axes | report_meta
    d.buttons = decoded_.buttons_25bit & 0x1FFFFu;
    d.raw_steering = static_cast<std::int32_t>(decoded_.raw_steering_le16);
    d.raw_accel = static_cast<std::int32_t>(decoded_.raw_pedal_ch0);
    d.raw_brake = static_cast<std::int32_t>(decoded_.raw_pedal_ch1);
    d.raw_report_id = 0;
    d.raw_report_len = last_report_len_;
    d.raw_report_crc = last_report_crc_;
  }
  return d;
}

bool StationApp::confirm_pedal_map(std::uint8_t accel_ch, std::uint8_t brake_ch,
                                   std::uint8_t clutch_ch) {
  if (accel_ch > 2 || brake_ch > 2 || clutch_ch > 2) return false;
  if (accel_ch == brake_ch || accel_ch == clutch_ch || brake_ch == clutch_ch) return false;
  pedal_map_.confirmed = true;
  pedal_map_.accel_channel = accel_ch;
  pedal_map_.brake_channel = brake_ch;
  pedal_map_.clutch_channel = clutch_ch;
  return true;
}

void StationApp::clear_pedal_map() { pedal_map_.confirmed = false; }

// Configuration permanente du mapping pédales pour G29 natif (identité qualifiée)
void StationApp::auto_configure_pedal_map() {
  if (!pedal_map_.confirmed) {
    // Mapping validé physiquement : Accélérateur=ch0, Frein=ch1, Embrayage=ch2
    confirm_pedal_map(0, 1, 2);
  }
}

// Configuration permanente du mapping boutons pour G29 natif (identité qualifiée)
void StationApp::auto_configure_button_map() {
  // Seulement si pas déjà configuré (bits < 25)
  if (button_map_.validate_bit >= 25) button_map_.validate_bit = 0;   // Croix
  if (button_map_.cancel_bit >= 25) button_map_.cancel_bit = 2;       // Rond
  if (button_map_.home_bit >= 25) button_map_.home_bit = 3;           // Triangle
  if (prototype_) {
    if (button_map_.ffb_off_bit >= 25) button_map_.ffb_off_bit = 1;   // Carre
    if (button_map_.disarm_bit >= 25) button_map_.disarm_bit = 8;     // Share
    if (button_map_.arm_hold_bit >= 25) button_map_.arm_hold_bit = 9; // Options
    if (button_map_.stop_bit >= 25) button_map_.stop_bit = 24;        // PS
    return;
  }
  if (button_map_.ffb_off_bit >= 25) button_map_.ffb_off_bit = 24;    // PS (désactivé V2)
  if (button_map_.disarm_bit >= 25) button_map_.disarm_bit = 25;      // non mappé
  if (button_map_.arm_hold_bit >= 25) button_map_.arm_hold_bit = 25;  // non mappé
  if (button_map_.stop_bit >= 25) button_map_.stop_bit = 25;          // non mappé
  if (button_map_.degraded_bit >= 25) button_map_.degraded_bit = 25;  // non mappé
}

bool StationApp::set_button_bit(LogicalAction action, std::uint8_t bit) {
  if (bit >= 25 && bit != kUnmappedBit) return false;
  switch (action) {
    case LogicalAction::Validate: button_map_.validate_bit = bit; return true;
    case LogicalAction::Cancel: button_map_.cancel_bit = bit; return true;
    case LogicalAction::Home: button_map_.home_bit = bit; return true;
    case LogicalAction::FfbOff: button_map_.ffb_off_bit = bit; return true;
    case LogicalAction::Disarm: button_map_.disarm_bit = bit; return true;
    case LogicalAction::ArmHold: button_map_.arm_hold_bit = bit; return true;
    case LogicalAction::Stop: button_map_.stop_bit = bit; return true;
    case LogicalAction::DegradedToggle: button_map_.degraded_bit = bit; return true;
  }
  return false;
}

void StationApp::clear_button_map() { button_map_ = ButtonMapConfig{}; }

std::string StationApp::handle_console_command(const char* line,
                                               rc::usb::UsbRuntimeService& usb_svc,
                                               bool* out_request_mode_switch) {
  if (out_request_mode_switch) *out_request_mode_switch = false;
  if (!line || !*line) return {};
  rc::usb::UsbRuntimeSnapshot usb_snap = usb_svc.snapshot();

  if (std::strcmp(line, "help") == 0) {
    return "cmds: status, usb, g29, switch_mode, desc, report, decoded, validity, buttons, cyd, uart, stats, capture, diag, pedal_map <a> <b> [c], pedal_clear, btn_map <action> <bit>, hid_events, hid_pop, auto_switch, mapping, set_idle [ms], get_report, idle_status, steer_display_on, steer_display_off";
  }
  if (std::strcmp(line, "status") == 0 || std::strcmp(line, "diag") == 0 ||
      std::strcmp(line, "usb") == 0 || std::strcmp(line, "g29") == 0) {
    return format_diagnostic_json(usb_snap);
  }
  if (std::strcmp(line, "capture") == 0 || std::strcmp(line, "report") == 0) {
    if (usb_snap.last_report_valid) {
      return format_raw_report_json(usb_snap.last_report_bytes, usb_snap.report_seq,
                                    usb_snap.last_report_ms);
    }
    return "{\"report_valid\":false}";
  }
  if (std::strcmp(line, "switch_mode") == 0) {
    if (out_request_mode_switch) *out_request_mode_switch = true;
    return "{\"cmd\":\"switch_mode\",\"queued\":true}";
  }
  if (std::strcmp(line, "desc") == 0) {
    char buf[192];
    std::snprintf(buf, sizeof(buf),
                  "{\"vid\":\"%04X\",\"pid\":\"%04X\",\"bcd\":\"%04X\",\"if0\":%s,\"in_ep\":\"0x%02X\",\"out_ep\":\"0x%02X\",\"in_mps\":%u}",
                  usb_snap.device.vid, usb_snap.device.pid, usb_snap.device.bcd_device,
                  usb_snap.device.has_interface_0 ? "true" : "false",
                  usb_snap.device.in_ep, usb_snap.device.out_ep, usb_snap.device.in_mps);
    return buf;
  }
  if (std::strcmp(line, "decoded") == 0) {
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "{\"valid\":%s,\"dpad\":%u,\"buttons\":\"0x%07lX\",\"steer_raw\":%u,\"steer_qual\":%s,\"pedals_raw\":[%u,%u,%u],\"pedals_permille\":[%u,%u,%u]}",
                  decoded_.valid ? "true" : "false", decoded_.dpad_nibble,
                  static_cast<unsigned long>(decoded_.buttons_25bit), decoded_.raw_steering_le16,
                  qual_.steering_qualified ? "true" : "false", decoded_.raw_pedal_ch0,
                  decoded_.raw_pedal_ch1, decoded_.raw_pedal_ch2, decoded_.pedal_ch0_permille,
                  decoded_.pedal_ch1_permille, decoded_.pedal_ch2_permille);
    return buf;
  }
  if (std::strcmp(line, "validity") == 0) {
    char buf[192];
    std::snprintf(buf, sizeof(buf),
                  "{\"usb_native\":%s,\"report_fresh\":%s,\"pedals_qual\":%s,\"steer_qual\":%s,\"buttons_qual\":%s,\"bench_only\":true}",
                  qual_.usb_native_ready ? "true" : "false",
                  qual_.report_fresh ? "true" : "false",
                  qual_.pedals_qualified ? "true" : "false",
                  qual_.steering_qualified ? "true" : "false",
                  qual_.buttons_qualified ? "true" : "false");
    return buf;
  }
  if (std::strcmp(line, "buttons") == 0) {
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "{\"held\":\"0x%07lX\",\"blocked\":\"0x%07lX\",\"dpad\":%u}",
                  static_cast<unsigned long>(btn_tracker_.held_mask()),
                  static_cast<unsigned long>(btn_tracker_.blocked_until_release_mask()),
                  decoded_.dpad_nibble);
    return buf;
  }
  if (std::strcmp(line, "cyd") == 0) {
    char buf[128];
    std::snprintf(buf, sizeof(buf),
                  "{\"page\":%u,\"selection\":%u,\"ui_mode\":%u,\"ui_status_rx\":%lu}",
                  page_, selection_, ui_mode_, static_cast<unsigned long>(stats_.ui_status_rx));
    return buf;
  }
  if (std::strcmp(line, "uart") == 0 || std::strcmp(line, "stats") == 0) {
    char buf[384];
    std::snprintf(buf, sizeof(buf),
                  "{\"snapshots\":%lu,\"diags\":%lu,\"ui_rx\":%lu,\"tx_err\":%lu,\"rx_err\":%lu,\"usb_disc\":%lu,\"usb_epochs\":%lu,"
                  "\"hid_received\":%lu,\"hid_consumed\":%lu,\"hid_dropped\":%lu,\"hid_max_occ\":%lu,\"hid_curr_occ\":%lu,\"hid_cw\":%lu,\"hid_ccw\":%lu}",
                  static_cast<unsigned long>(stats_.snapshots_sent),
                  static_cast<unsigned long>(stats_.diags_sent),
                  static_cast<unsigned long>(stats_.ui_status_rx),
                  static_cast<unsigned long>(stats_.uart_tx_errors),
                  static_cast<unsigned long>(stats_.uart_rx_errors),
                  static_cast<unsigned long>(stats_.usb_disconnects),
                  static_cast<unsigned long>(stats_.usb_epoch_changes),
                  static_cast<unsigned long>(usb_snap.hid_received),
                  static_cast<unsigned long>(usb_snap.hid_consumed),
                  static_cast<unsigned long>(usb_snap.hid_dropped),
                  static_cast<unsigned long>(usb_snap.hid_max_occupancy),
                  static_cast<unsigned long>(usb_snap.hid_current_occupancy),
                  static_cast<unsigned long>(usb_snap.hid_cw_ticks),
                  static_cast<unsigned long>(usb_snap.hid_ccw_ticks));
    return buf;
  }
  if (std::strcmp(line, "hid_events") == 0) {
    char buf[128];
    std::snprintf(buf, sizeof(buf),
                  "{\"queue_size\":%zu,\"empty\":%s}",
                  usb_svc.hid_queue_size(),
                  usb_svc.hid_queue_empty() ? "true" : "false");
    return buf;
  }
  if (std::strcmp(line, "hid_pop") == 0) {
    return "{\"ok\":false,\"reason\":\"station_owns_fifo\"}";
  }
  if (std::strcmp(line,"steer_display_on")==0)
    return enable_steering_display() ? "{\"ok\":true}" : "{\"ok\":false}";
  if (std::strcmp(line,"steer_display_off")==0) {
    disable_steering_display(); return "{\"ok\":true}";
  }
  if (std::strcmp(line,"idle_status")==0) {
    char buf[256];
    std::snprintf(buf,sizeof(buf),"{\"idle_result\":%u,\"idle_attempts\":%u,\"get_report_result\":%u,\"get_report_attempts\":%u,\"get_accepted\":%u,\"get_superseded\":%u,\"get_invalid\":%u}",
      usb_snap.idle_result,usb_snap.idle_attempts,usb_snap.get_report_result,usb_snap.get_report_attempts,
      usb_snap.get_accepted,usb_snap.get_superseded,usb_snap.get_invalid);
    return buf;
  }
  if (std::strcmp(line,"set_idle")==0 || std::strncmp(line,"set_idle ",9)==0) {
    unsigned ms=20; char extra{};
    if (line[8] && std::sscanf(line+9,"%u %c",&ms,&extra)!=1)
      return "{\"queued\":false}";
    return usb_svc.request_set_idle(ms) ? "{\"queued\":true}" : "{\"queued\":false}";
  }
  if (std::strcmp(line,"get_report")==0)
    return usb_svc.request_get_report() ? "{\"queued\":true}" : "{\"queued\":false}";
  if (std::strcmp(line, "auto_switch") == 0) {
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "{\"state\":%u,\"attempts\":%u,\"expected_reconnect\":%s,\"switch_state\":%u}",
                  usb_snap.mode_switch_req, usb_snap.mode_switch_attempts,
                  usb_snap.expected_reconnect ? "true" : "false",
                  static_cast<unsigned>(usb_snap.mode_switch_state));
    return buf;
  }
  if (std::strcmp(line, "mapping") == 0) {
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "{\"pedal_confirmed\":%s,\"accel_ch\":%u,\"brake_ch\":%u,\"clutch_ch\":%u,"
                  "\"validate_bit\":%u,\"cancel_bit\":%u,\"home_bit\":%u}",
                  pedal_map_.confirmed ? "true" : "false",
                  pedal_map_.accel_channel, pedal_map_.brake_channel, pedal_map_.clutch_channel,
                  button_map_.validate_bit, button_map_.cancel_bit, button_map_.home_bit);
    return buf;
  }
  if (std::strcmp(line, "pedal_clear") == 0) {
    clear_pedal_map();
    return "{\"cmd\":\"pedal_clear\",\"ok\":true}";
  }
  if (std::strncmp(line, "pedal_map ", 10) == 0) {
    unsigned a = 0, b = 1, c = 2;
    const int n = std::sscanf(line + 10, "%u %u %u", &a, &b, &c);
    const bool ok = (n >= 2) && confirm_pedal_map(static_cast<std::uint8_t>(a),
                                                   static_cast<std::uint8_t>(b),
                                                   static_cast<std::uint8_t>(c));
    return ok ? "{\"cmd\":\"pedal_map\",\"ok\":true}" : "{\"cmd\":\"pedal_map\",\"ok\":false}";
  }
  if (std::strncmp(line, "btn_map ", 8) == 0) {
    char act[24]{};
    unsigned bit = 255;
    if (std::sscanf(line + 8, "%23s %u", act, &bit) == 2) {
      LogicalAction la = LogicalAction::Validate;
      bool found = true;
      if (std::strcmp(act, "validate") == 0) la = LogicalAction::Validate;
      else if (std::strcmp(act, "cancel") == 0) la = LogicalAction::Cancel;
      else if (std::strcmp(act, "home") == 0) la = LogicalAction::Home;
      else if (std::strcmp(act, "ffb_off") == 0) la = LogicalAction::FfbOff;
      else if (std::strcmp(act, "disarm") == 0) la = LogicalAction::Disarm;
      else if (std::strcmp(act, "arm_hold") == 0) la = LogicalAction::ArmHold;
      else if (std::strcmp(act, "stop") == 0) la = LogicalAction::Stop;
      else if (std::strcmp(act, "degraded") == 0) la = LogicalAction::DegradedToggle;
      else found = false;
      if (found && set_button_bit(la, static_cast<std::uint8_t>(bit))) {
        return "{\"cmd\":\"btn_map\",\"ok\":true}";
      }
    }
    return "{\"cmd\":\"btn_map\",\"ok\":false}";
  }
  return "{\"error\":\"unknown_cmd\"}";
}

} // namespace rc::station
