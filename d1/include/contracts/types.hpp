#pragma once
#include "dashboard.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace rc::contracts {
// DTO natifs uniquement : jamais memcpy/cast sur un transport ou un record.
inline constexpr std::uint8_t kWireVersion = 6; // V11, écran CYD 1.8 et station uniquement
inline constexpr std::uint8_t kRadioVersion = 6; // V9 radio includes calibrated roll
inline constexpr std::size_t kMaxDecodedBytes = 128, kMaxCobsBytes = 129;
inline constexpr std::size_t kRadioHeaderBytes = 32, kUartHeaderBytes = 26;
inline constexpr std::uint32_t kImuStatusTimeoutMs = 300, kServiceIdleMs = 60000,
    kServiceTotalMs = 300000;
constexpr std::uint32_t elapsed_ms(std::uint32_t now, std::uint32_t then) {
  return now - then;
}
constexpr bool sequence_newer(std::uint32_t next, std::uint32_t previous) {
  const auto delta = next - previous;
  return delta != 0 && delta < 0x80000000u;
}
enum class State : std::uint8_t { Boot, Disarmed, Armed, Failsafe, ArmPending, Unknown=255 };
enum class OperatingMode : std::uint8_t { Normal, DegradedCyd };
enum class Reason : std::uint8_t {
  None=0, Stop=1, Link=3, Usb, Imu, Cyd, Config, PwmPower, Session,
  NotDisarmed, NotNeutral, NotDrivePage, EditActive, NotCalibrated,
  OutOfRange, Unsupported, SaveFailed, FfbLocked, ArmTimeout, Busy, Internal,
  StartReleaseRequired
};
enum class Fault : std::uint32_t {
  StopGt=1u<<0, StopNc=1u<<1, CommandTimeout=1u<<3, TelemetryTimeout=1u<<4,
  AckTimeout=1u<<5, UsbInvalid=1u<<6, ImuInvalid=1u<<7, CydInvalid=1u<<8,
  ConfigInvalid=1u<<9, PwmUnsafe=1u<<10, PowerFault=1u<<11,
  SessionLost=1u<<12, WatchdogReset=1u<<13, ProtocolMismatch=1u<<14,
  FfbTransport=1u<<15, InternalFault=1u<<16
};
inline constexpr std::uint32_t kFaultMask = 0x1fffbu;
enum class Button : std::uint8_t {
  Gt, Select, Start, LeftPaddle, RightPaddle, Square, Circle, Triangle, Enter,
  DpadLeft, DpadRight, DpadUp, DpadDown, Cross, Plus, Minus, Ps
};
enum class EventKind : std::uint8_t { Press, Release, RotaryDelta };
struct Event {
  EventKind kind{}; Button button_id{}; std::int16_t delta{};
  std::uint32_t at_ms{}, input_epoch{};
};
struct WheelInput {
  bool valid{}; std::uint32_t received_ms{};
  std::uint32_t input_epoch{}; // DEV-05/06 : même identité que Event, invalidée au detach.
  std::int16_t steering_permille{};
  std::uint16_t accelerator_permille{}, brake_permille{};
  std::uint32_t buttons{}; bool raw_axes_valid{};
  std::array<std::int32_t,3> raw_axes{};
};
struct ImuSample {
  bool valid{}; std::uint32_t sampled_ms{}, sample_seq{};
  float ax_m_s2{}, ay_m_s2{}, az_m_s2{}, gx_rad_s{}, gy_rad_s{}, gz_rad_s{};
};
// Tous les temps ci-dessous sont locaux au consommateur, jamais un temps distant.
struct Health {
  bool valid{}, progressing{}; std::uint32_t last_valid_ms{}, last_progress_ms{};
};
enum class Page : std::uint8_t { Unknown=0, Drive=1, Quick, Ffb, Telemetry, System };
struct AdmissionContext {
  bool valid{}; Page page{Page::Unknown};
  bool edit_active{}; // Édition ouverte, même propre ; indépendant de DIRTY.
};
struct SessionIdentity {
  bool valid{}; std::uint64_t station_nonce{}, car_epoch{};
};
struct ArmRequestIdentity {
  bool valid{}; SessionIdentity session{}; std::uint32_t input_epoch{},
    sent_ms{}, arm_seq{}; // Émission effective, horloge locale station, DEV-12.
};
enum class ArmAckKind : std::uint8_t { None, Arm, PostArmNeutral };
// Métadonnées vérifiées dans l'historique TX par DEV-12, jamais une autorisation.
// valid = TELEMETRY intègre/acceptée ; None garde représentable un ACK pré-ARM.
struct ArmConfirmation {
  bool valid{}; SessionIdentity session{};
  std::uint32_t input_epoch{}, arm_seq{}, arm_sent_ms{}, telemetry_seq{},
    ack_seq{}, ack_sent_ms{}, received_ms{};
  ArmAckKind ack_kind{ArmAckKind::None};
};
struct SafetyInput {
  std::uint32_t now_ms{}; WheelInput wheel{}; std::uint32_t local_fault{};
  AdmissionContext admission{}; SessionIdentity session{};
  ArmRequestIdentity arm_request{}; // Retour d'émission réelle DEV-12, pas intention.
  ArmConfirmation arm_confirmation{};
  bool remote_state_valid{}; State remote_state{State::Unknown};
  std::uint32_t remote_fault{}; Health command_health{}, link_health{}, ack_health{}, ui_health{}, usb_health{}, ffb_health{};
  bool config_valid{}, local_stop_clear{}; OperatingMode operating_mode{};
  std::uint32_t active_fault_mask{}, latched_fault_mask{}, blocking_fault_mask{};
  bool indicator_qualified{}, indicator_healthy{}, ps_level{}, ps_event{},
    ffb_preference{}, ffb_marker_verified{}, ffb_locked{true}, ffb_qualified{},
    dirty{}, save_failed{}, commit_busy{}, calibration_active{},
    gt_level{}, select_level{}, nc_clear{}, start_level{}, start_press{}, start_released{};
};
struct SafetyState {
  State state{State::Boot}; std::uint32_t state_since_ms{}, neutral_since_ms{},
    start_since_ms{}, latched_fault_mask{};
  ArmRequestIdentity arm_request{};
  bool input_epoch_valid{}; std::uint32_t input_epoch{};
  bool neutral_tracking{}, start_tracking{}, start_release_required{true};
};
struct SafetyOutput {
  State state{State::Boot}; OperatingMode operating_mode{};
  std::uint32_t fault_mask{}, blocking_fault_mask{}; Reason reason{};
  bool request_arm{}, request_stop{}, request_disarm{}, run_allowed{}, ffb_allowed{};
};
struct ActuatorCommand {
  bool run_allowed{}; std::int16_t steering_permille{};
  std::uint16_t accelerator_permille{}, brake_permille{};
};
struct ActuatorFeedback {
  std::uint8_t pwm_valid{}; std::uint16_t steering_pwm_us{0xffff}, esc_pwm_us{0xffff};
  std::uint32_t fault_mask{};
};
struct ProfileSettings {
  std::uint8_t gain_pct{}, center_pct{}, damping_pct{}, lateral_pct{}, yaw_pct{}, road_pct{};
};
struct OrdinarySettingsV2 {
  std::uint8_t profile_id{}; std::array<ProfileSettings,3> profiles{};
  std::uint8_t accel_limit_pct{}, brightness_pct{}; bool ffb_preference{};
  std::uint8_t steering_expo_pct{}, accel_progress_pct{};
};
struct FfbInput {
  std::uint32_t now_ms{}, rx_age_ms{}; std::uint16_t imu_age_ms{0xffff};
  bool rx_valid{}, imu_age_valid{}; WheelInput wheel{}; ImuSample imu{};
  ProfileSettings settings{}; std::uint16_t cap_permille{}; bool allowed{};
};
struct FfbOutput { std::int16_t command_permille{}; bool valid{}, saturated{}, stop_requested{}; };

enum class ImuAction : std::uint8_t { Begin=1, Capture, Save, Cancel, Exit, Query };
enum class ImuPhase : std::uint8_t { Absent, Wait, Capturing, Retry, Review, Saving, Committed, Cancelled, Error, RecordStatus };
enum class ImuReason : std::uint8_t { None, Moving, WrongFace, Sensor, Orientation, Interlock, Timeout, SaveFailed, Busy, Link, InvalidRequest };
struct ImuCalRequest {
  std::uint32_t transaction_id{}; std::uint16_t request_id{};
  ImuAction action{ImuAction::Query}; std::uint8_t step{};
};
struct ImuCalStatus {
  std::uint32_t transaction_id{}; std::uint16_t request_id{};
  std::uint8_t step{}; ImuPhase phase{ImuPhase::Absent}; ImuReason reason{};
  std::uint8_t progress_pct{}, accepted_faces{}, record_flags{};
  std::uint32_t durable_revision{};
};
enum class RadioType : std::uint8_t { Hello=1, Offer=2, Confirm=3, Command=0x10, Telemetry=0x11, ImuCalReq=0x20, ImuCalStatus=0x21 };
enum class UartType : std::uint8_t { Hello=1, Snapshot=2, Diag=3, UiStatus=4 };
struct WireSize { std::uint8_t type; std::uint16_t payload_bytes; };
inline constexpr std::array<WireSize,7> kRadioSizes{{{1,0},{2,0},{3,0},{16,8},{17,36},{32,8},{33,16}}};
inline constexpr std::array<WireSize,4> kUartSizes{{{1,0},{2,32},{3,40},{4,13}}};
enum class Direction : std::uint8_t { StationToCar, CarToStation, StationToCyd, CydToStation };
struct RadioHeader {
  RadioType type{}; std::uint64_t station_nonce{}, car_epoch{};
  std::uint32_t seq{}, ack_seq{}; bool ack_valid{};
};
struct UartHeader { UartType type{}; std::uint64_t station_boot{}, cyd_epoch{}; std::uint32_t seq{}; };
inline constexpr std::uint16_t kCommandArm=2, kCommandStop=4, kCommandDisarm=8, kCommandRun=16;
struct Command { std::int16_t steering{}; std::uint16_t accelerator{}, brake{}, flags{}; };
struct Telemetry {
  std::int16_t ax{}, ay{}, az{}, gx{}, gy{}, gz{};
  std::uint16_t battery_mv{0xffff}, steering_pwm_us{0xffff}, esc_pwm_us{0xffff};
  State state{State::Boot}; std::uint32_t fault_mask{}; std::int8_t rssi{-128};
  std::uint16_t validity{}, imu_age_ms{0xffff}; std::uint8_t local_accel_cap_pct{};
  std::uint32_t firmware_version{};
  std::int16_t roll_ddeg{}; // 0.1 degrees, positive when the right side drops
};
// Depuis le CYD 1.7, en page Conduite, les deux octets réservés aux
// étapes sur les autres pages indiquent le geste et son avancement.
inline constexpr std::uint32_t kCydHoldVersion=(1u<<24)|(8u<<16);
enum class HoldAction : std::uint8_t { None, Ffb, Arm };
struct HoldProgress { HoldAction action{}; std::uint8_t percent{}; };
struct Snapshot {
  State local_state{State::Boot}, car_state{State::Unknown};
  std::uint32_t local_fault{}, car_fault{};
  Reason reason{}; std::uint8_t page{1}, selection{255}, ui_mode{}, subpage{};
  std::uint16_t edit_param{}; std::int32_t candidate{};
  std::uint32_t param_revision{}, saved_revision{}, validity{}; std::uint16_t flags{};
  std::uint8_t gain_pct{}, profile_id{255}, accel_limit_pct{}, brightness_pct{},
    center_pct{}, damping_pct{}, lateral_pct{}, yaw_pct{}, road_pct{};
  std::uint16_t wheel_range_deg{}, ffb_cap_permille{};
  std::int16_t ffb_permille{}, steering{};
  std::uint16_t accel{}, brake{}, battery_mv{0xffff};
  std::int16_t ay_cms2{}, yaw_ddeg_s{}; std::int8_t rssi{-128};
  std::uint16_t telemetry_age_ms{0xffff}, rtt_ms{0xffff}, steering_pwm_us{0xffff},
    esc_pwm_us{0xffff}, imu_age_ms{0xffff};
  std::uint8_t car_accel_cap_pct{}, calibration_step{}, calibration_total{},
    steering_expo_pct{}, accel_progress_pct{};
  bool ffb_preference{}; OperatingMode operating_mode{}; std::uint8_t live_adjustment_flags{};
  // step est porté uniquement par calibration_step sur UART, pas dupliqué ici.
  std::uint32_t imu_cal_transaction{}, imu_cal_revision{};
  std::uint16_t imu_cal_request{}; ImuPhase imu_cal_phase{}; ImuReason imu_cal_reason{};
  std::uint8_t imu_cal_progress_pct{}, imu_cal_faces{}, imu_cal_valid{}, imu_cal_record_flags{};
  HoldProgress hold{};
  Dashboard dashboard{}; // seule partie transmise à l’écran en UART v6
};
using UiModel = Snapshot;
struct UiStatus { std::uint32_t rendered_snapshot_seq{}, render_counter{}; std::uint8_t render_fault{}; std::uint32_t firmware_version{}; };
struct Diag {
  std::uint32_t snapshot_seq{}; std::uint16_t diag_validity{}; std::uint32_t buttons{};
  std::int32_t raw_steering{}, raw_accel{}, raw_brake{};
  std::uint32_t station_version{}, car_version{}, cyd_version{};
  std::uint8_t raw_report_id{}, raw_report_len{}; std::uint16_t raw_report_crc{};
};
using RadioPayload = std::variant<std::monostate,Command,Telemetry,ImuCalRequest,ImuCalStatus>;
struct RadioFrame { RadioHeader header{}; RadioPayload payload{}; };
using UartPayload = std::variant<std::monostate,Snapshot,Diag,UiStatus>;
struct UartFrame { UartHeader header{}; UartPayload payload{}; };
} // namespace rc::contracts