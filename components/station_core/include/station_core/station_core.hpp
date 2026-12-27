#pragma once

#include "contracts/parameters.hpp"
#include "contracts/types.hpp"
#include "g29_input/g29_input.hpp"
#include "usb_runtime.hpp"
#include "station_core/imu_wizard.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace rc::station {

enum class ParamId : std::uint16_t {
  None = 0,
  GainPct = 1,
  ProfileId = 2,
  AccelLimitPct = 3,
  BrightnessPct = 4,
  CenterPct = 5,
  DampingPct = 6,
  LateralPct = 7,
  YawPct = 8,
  RoadPct = 9,
  WheelRangeDeg = 10,
  FfbPreference = 11,
  FfbCapPermille = 12,
  SteeringExpoPct = 13,
  AccelProgressPct = 14,
};

struct DecodedInput {
  bool valid = false;
  std::uint8_t dpad_nibble = rc::g29::kDpadNeutral;
  std::uint32_t buttons_25bit = 0;
  std::uint16_t raw_steering_le16 = 0;
  std::uint8_t raw_pedal_ch0 = 255;
  std::uint8_t raw_pedal_ch1 = 255;
  std::uint8_t raw_pedal_ch2 = 255;
  std::uint16_t pedal_ch0_permille = 0;
  std::uint16_t pedal_ch1_permille = 0;
  std::uint16_t pedal_ch2_permille = 0;
};

// Invariants de securite imperatifs de la V1 (banc isole).
struct BenchSafetyPolicy {
  static constexpr bool kAllowArm = false;
  static constexpr bool kAllowArmPending = false;
  static constexpr bool kAllowFfb = false;
  static constexpr bool kAllowEspNow = false;
  static constexpr bool kAllowEsc = false;
  static constexpr bool kAllowServo = false;
  static constexpr bool kAllowActuators = false;
  static constexpr bool kAllowAutoRearm = false;
  static constexpr bool kAllowQualificationBypass = false;
  static constexpr bool kAllowNvsPersistence = false;
};

inline constexpr std::uint8_t kUnmappedBit = 0xFFu;

enum class LogicalAction : std::uint8_t {
  Validate = 0,
  Cancel = 1,
  Home = 2,
  FfbOff = 3,
  Disarm = 4,
  ArmHold = 5,
  Stop = 6,
  DegradedToggle = 7,
};

struct ButtonMapConfig {
  std::uint8_t validate_bit = kUnmappedBit;
  std::uint8_t cancel_bit = kUnmappedBit;
  std::uint8_t home_bit = kUnmappedBit;
  std::uint8_t ffb_off_bit = kUnmappedBit;
  std::uint8_t disarm_bit = kUnmappedBit;
  std::uint8_t arm_hold_bit = kUnmappedBit;
  std::uint8_t stop_bit = kUnmappedBit;
  std::uint8_t degraded_bit = kUnmappedBit;
};

struct PedalMapConfig {
  bool confirmed = false;
  std::uint8_t accel_channel = 0;
  std::uint8_t brake_channel = 1;
  std::uint8_t clutch_channel = 2;
};

struct InputQualification {
  bool usb_native_ready = false;
  bool report_fresh = false;
  bool dpad_qualified = true;
  bool pedals_qualified = false;
  bool steering_qualified = false; // Reste false tant que 24 V non qualifie
  bool buttons_qualified = false;  // Reste false tant que mapping non confirme
};

struct ButtonEvents {
  bool dpad_up_nav = false;
  bool dpad_down_nav = false;
  bool dpad_left_nav = false;
  bool dpad_right_nav = false;
  std::uint32_t raw_pressed_edges = 0;
  std::uint32_t raw_released_edges = 0;
  std::uint32_t raw_held = 0;
  std::uint32_t held_duration_ms[25]{};
  bool combo_active = false;
  bool invalidated = false;
};

class ButtonTracker {
public:
  static constexpr std::uint32_t kRepeatDelayMs = 400;
  static constexpr std::uint32_t kRepeatIntervalMs = 150;

  void invalidate();
  ButtonEvents update(std::uint32_t now_ms, std::uint32_t usb_epoch, bool input_valid,
                      std::uint8_t dpad_nibble, std::uint32_t buttons_25bit);

  std::uint32_t held_mask() const { return prev_buttons_; }
  std::uint32_t blocked_until_release_mask() const { return blocked_until_release_; }

private:
  struct DpadRepeatState {
    bool prev = false;
    std::uint32_t pressed_at_ms = 0;
    std::uint32_t last_repeat_ms = 0;
  };

  bool step_dpad(DpadRepeatState& st, bool level, std::uint32_t now_ms);

  std::uint32_t last_epoch_ = 0;
  std::uint32_t prev_buttons_ = 0;
  std::uint32_t blocked_until_release_ = 0;
  std::uint32_t press_ms_[25]{};
  DpadRepeatState dpad_[4]{};
  bool initialized_ = false;
};

struct Calibration {
  unsigned left=0, right=65535;
  unsigned center=rc::usb::kG29BenchCenterRaw;
  std::array<std::uint8_t,3> rest{255,255,255}, full{};
  bool valid() const {
    if (center<29768 || center>35768) return false;
    if (left>=center || right<=center || right>65535) return false;
    const auto lo=center-left, hi=right-center;
    if (lo<13107 || hi<13107 || 2*lo>3*hi || 2*hi>3*lo) return false;
    for (unsigned i=0;i<3;++i) if (rest[i]<240 || full[i]>55) return false;
    return true;
  }
};
using BenchRecord=std::array<std::uint8_t,50>;

class ParamStore {
public:
  ParamStore();

  std::int32_t get(ParamId id) const;
  bool begin_edit(ParamId id);
  bool adjust_candidate(int delta_steps);
  bool commit_edit();
  void cancel_edit();

  bool is_editing() const { return editing_param_ != ParamId::None; }
  ParamId editing_param() const { return editing_param_; }
  std::int32_t candidate() const { return candidate_; }
  std::uint32_t param_revision() const { return param_revision_; }
  std::uint32_t saved_revision() const { return saved_revision_; }
  BenchRecord record() const;
  bool restore(const BenchRecord&);
  void saved(std::uint32_t rev) { if (rev==param_revision_) saved_revision_=rev; }
  const Calibration& calibration() const { return calibration_; }
  void calibrate(const Calibration& c) {
    if (c.valid()) { calibration_=c; ++param_revision_; }
  }
  bool is_dirty() const { return param_revision_ != saved_revision_; }

private:
  Calibration calibration_{};
  std::array<rc::contracts::ProfileSettings,3> profiles_=rc::contracts::kProfileDefaults;
  std::array<std::int32_t, 15> values_{};
  ParamId editing_param_ = ParamId::None;
  std::int32_t candidate_ = 0;
  std::uint32_t param_revision_ = 1;
  std::uint32_t saved_revision_ = 1;
};

struct StationStats {
  std::uint32_t snapshots_sent = 0;
  std::uint32_t diags_sent = 0;
  std::uint32_t ui_status_rx = 0;
  std::uint32_t uart_tx_errors = 0;
  std::uint32_t uart_rx_errors = 0;
  std::uint32_t usb_disconnects = 0;
  std::uint32_t usb_epoch_changes = 0;
};

class StationApp {
public:
  static constexpr std::uint32_t kSnapshotPeriodMs = 50; // 20 Hz
  static constexpr std::uint32_t kDiagPeriodMs = 200;    // 5 Hz max
  static constexpr std::uint32_t kCydTimeoutMs = 1000;
  static constexpr std::uint32_t kReportStaleMs = 500;

  StationApp(std::uint64_t station_boot, std::uint64_t cyd_epoch);

  void set_cyd_epoch(std::uint64_t epoch) {
    if (prototype_ && epoch == cyd_epoch_) return;
    if (prototype_) cancel_controls();
    abort_calibration();
    cyd_epoch_=epoch; has_ui_status_=false; has_sent_snapshot_=false; has_sent_diag_=false;
  }

  // Optional prototype runtime on the station owner thread, before step().
  // The original bench profiles never opt in to remote service.
  void proto_enabled(bool enable) {
    if (prototype_ == enable) return;
    cancel_controls();
    prototype_ = enable;
    vehicle_visible_ = false;
    captured_here_ = 0;
    if (!enable) prototype_steering(false);
  }
  void prototype_steering(bool enable) {
    prototype_steering_ = prototype_ && enable;
    if (!prototype_steering_) disable_steering_display();
  }
  // The ESC is never configured remotely. The linked dashboard exposes
  // only the station's independent acceleration limit (parameter 3).
  void vehicle_visible(bool linked) {
    vehicle_visible_ = prototype_ && linked;
    if (!vehicle_visible_ && params_.editing_param() == ParamId::AccelLimitPct) {
      params_.cancel_edit();
      ui_mode_ = 0;
    }
  }
  void lock_controls(bool locked) {
    controls_locked_ = locked;
    if (prototype_ && locked) cancel_controls();
  }
  std::uint32_t pressed_this_step() const { return pressed_; }
  std::uint32_t released_this_step() const { return released_; }
  std::uint32_t held_this_step() const { return qual_.report_fresh ? decoded_.buttons_25bit : 0; }
  std::uint32_t observed_this_step() const { return observed_; }
  void imu_context(std::uint32_t now, contracts::SessionIdentity session, bool allowed,
                   bool neutral, std::uint32_t random_id) {
    if (prototype_) wizard_.context(now, session, allowed, neutral, random_id);
  }
  bool imu_status(const contracts::ImuCalStatus& status, std::uint32_t received) {
    return prototype_ && wizard_.receive(status, received);
  }
  bool imu_active() const { return wizard_.active(); }
  bool imu_visible() const { return wizard_.visible(); }
  std::optional<contracts::ImuCalRequest> imu_request(std::uint32_t now) {
    return wizard_.request(now);
  }
  bool take_imu_reset() { return wizard_.take_reset(); }
  void step(std::uint32_t now_ms, const rc::usb::UsbRuntimeSnapshot& usb_snap);
  bool on_ui_status(const rc::contracts::UiStatus& ui, std::uint64_t station_boot,
                    std::uint64_t cyd_epoch, std::uint32_t now_ms);

  bool should_emit_snapshot(std::uint32_t now_ms) const;
  void mark_snapshot_sent(std::uint32_t now_ms);
  bool should_emit_diag(std::uint32_t now_ms) const;
  void mark_diag_sent(std::uint32_t now_ms);

  rc::contracts::Snapshot build_snapshot(std::uint32_t now_ms) const;
  rc::contracts::Diag build_diag(std::uint32_t snapshot_seq) const;

  bool confirm_pedal_map(std::uint8_t accel_ch, std::uint8_t brake_ch, std::uint8_t clutch_ch = 2);
  void clear_pedal_map();
  bool enable_steering_display();
  void disable_steering_display() { steering_display_enabled_=false; qual_.steering_qualified=false; }
  bool set_button_bit(LogicalAction action, std::uint8_t bit);
  void clear_button_map();

  std::string handle_console_command(const char* line, rc::usb::UsbRuntimeService& usb_svc,
                                     bool* out_request_mode_switch = nullptr);

  std::uint8_t page() const { return page_; }
  std::uint8_t selection() const { return selection_; }
  std::uint8_t ui_mode() const { return wizard_.visible() ? 2 : ui_mode_; }
  bool cyd_ok(std::uint32_t now_ms) const;
  const InputQualification& qualification() const { return qual_; }
  const DecodedInput& last_decoded() const { return decoded_; }
  const ButtonEvents& last_button_events() const { return last_btn_events_; }
  const PedalMapConfig& pedal_map() const { return pedal_map_; }
  const ButtonMapConfig& button_map() const { return button_map_; }
  const ParamStore& params() const { return params_; }
  rc::usb::BenchSpring spring() const {
    return {int(params_.calibration().center),unsigned(params_.get(ParamId::GainPct)),
            unsigned(params_.get(ParamId::CenterPct)),unsigned(params_.get(ParamId::DampingPct))};
  }
  bool restore(const BenchRecord& r) {
    if (!params_.restore(r)) return false;
    captured_here_ = 0;
    return true;
  }
  // Volatile evidence for the first prototype write only. Do not infer this
  // from a valid default Calibration, a dirty setting or a restored blob.
  bool calibrated_here() const { return captured_here_ == 3; }
  void defer_calibration_save() {
    if (prototype_ && saving_ && !calibrated_here()) abort_calibration();
  }
  void saved(std::uint32_t rev) {
    params_.saved(rev);
    if (saving_ && !params_.is_dirty()) abort_calibration();
  }
  bool take_calibration_stop() {
    const bool request=stop_requested_;
    stop_requested_=false;
    return request;
  }
  bool waiting_stop() const { return waiting_stop_; }
  void save_failed() { if (saving_) capture_reason_=rc::contracts::Reason::SaveFailed; }
  StationStats& stats() { return stats_; }
  const StationStats& stats() const { return stats_; }

  // Test accessors
  std::uint8_t max_selection_for_page(std::uint8_t page) const;
  std::optional<ParamId> param_for_selection(std::uint8_t page, std::uint8_t sel) const;

private:
  ImuWizard wizard_{};
  bool prototype_{}, prototype_steering_{}, vehicle_visible_{}, controls_locked_{}, blocked_step_{};
  std::uint32_t pressed_{}, released_{}, observed_{};
  void cancel_controls() {
    wizard_.invalidate();
    abort_calibration();
    params_.cancel_edit();
    ui_mode_=0;
  }
  void auto_configure_pedal_map();
  void auto_configure_button_map();
  Calibration pending_{};
  struct Observation {
    std::uint32_t ms;
    std::array<int,3> axes;
  };
  std::array<Observation,64> history_{};
  unsigned count_{}, cursor_{};
  std::uint32_t clock_{}, activity_{};
  bool saving_{};
  rc::contracts::Reason capture_reason_{};
  bool stable();
  unsigned sample_center_{};
  std::array<std::uint8_t,3> sample_pedals_{};
  unsigned stop_sequence_{}, ffb_state_{};
  bool waiting_stop_{}, stop_requested_{}, calibration_allowed_{};
  std::uint8_t cal_step_{}, captured_here_{};
  void abort_calibration() {
    waiting_stop_=stop_requested_=false;
    count_=cursor_=0;
    capture_reason_=rc::contracts::Reason::None;
    saving_=false;
    if (subpage_) { subpage_=0; ui_mode_=0; cal_step_=0; }
  }
  void capture_step();
  void handle_navigation(const ButtonEvents& ev);
  bool action_pressed(const ButtonEvents& ev, LogicalAction action) const;

  std::uint64_t station_boot_ = 0;
  std::uint64_t cyd_epoch_ = 0;

  std::uint8_t page_ = 1;
  std::uint8_t selection_ = 0;
  std::uint8_t ui_mode_ = 0; // 0 VIEW, 1 EDIT
  std::uint8_t subpage_ = 0;

  std::uint32_t last_usb_epoch_ = 0;
  std::uint32_t auto_configured_epoch_ = 0;
  std::uint32_t last_report_seq_ = 0;
  std::uint32_t last_report_local_ms_ = 0;
  std::uint32_t last_snapshot_tx_ms_ = 0;
  std::uint32_t last_diag_tx_ms_ = 0;
  bool has_sent_snapshot_ = false;
  bool has_sent_diag_ = false;

  bool has_ui_status_ = false;
  std::uint32_t last_ui_status_ms_ = 0;
  rc::contracts::UiStatus last_ui_status_{};

  bool steering_display_enabled_{};
  bool steering_identity_ok_{};
  InputQualification qual_{};
  PedalMapConfig pedal_map_{};
  ButtonMapConfig button_map_{};
  ButtonTracker btn_tracker_{};
  ButtonEvents last_btn_events_{};
  DecodedInput decoded_{};
  std::uint16_t last_report_crc_ = 0;
  std::uint8_t last_report_len_ = 0;
  ParamStore params_{};
  StationStats stats_{};
};

} // namespace rc::station
