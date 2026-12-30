#pragma once
#include "contracts/types.hpp"
#include <optional>

namespace rc::contracts {
struct Bytes { const std::uint8_t* data{}; std::size_t size{}; };
struct MutableBytes { std::uint8_t* data{}; std::size_t size{}; };
enum class Reject : std::uint8_t {
  None, Length, Magic, Crc, Version, Direction, Type, Value, Reserved, Validity,
  Identity, Evidence, Revision, Tuple, Sequence, Ack, Age, Busy, Uncertain
};
// Échec : aucune sortie partielle utilisable. value absent en cas de rejet.
template<class T> struct Result { Reject error{Reject::None}; std::optional<T> value{}; };
struct Fingerprint { std::array<std::uint8_t,32> bytes{}; };
enum class CalibrationKind : std::uint8_t { Wheel=1, Pedals, Vehicle, Imu, FfbCap };
inline constexpr std::uint16_t kCalibrationMagic=0x4341;
inline constexpr std::uint8_t kCalibrationSchema=1;
inline constexpr std::size_t kCalibrationHeaderBytes=12, kCrcBytes=2;
inline constexpr std::array<std::uint16_t,5> kCalibrationPayloadBytes{{48,50,48,66,66}};
inline constexpr std::size_t kOrdinaryV2PayloadBytes=24, kOrdinaryV2RecordBytes=34;
struct WheelCalibrationV1 {
  Fingerprint hid{}; std::uint16_t range_deg{}; std::int32_t raw_min{}, center{}, raw_max{};
  bool invert{}; std::uint8_t deadzone_pct{};
};
struct PedalCalibrationV1 {
  Fingerprint hid{}; std::int32_t accel_released{}, accel_pressed{}, brake_released{}, brake_pressed{};
  std::uint8_t deadzone_pct{};
};
enum class BrakeMode : std::uint8_t { NeutralOnly, QualifiedNoReverse };
struct VehicleCalibrationV1 {
  Fingerprint hardware{}; std::uint16_t servo_left_us{}, servo_center_us{}, servo_right_us{},
    esc_neutral_us{}, esc_forward_limit_us{}, esc_brake_limit_us{0xffff};
  BrakeMode brake_mode{}; std::uint8_t local_cap_pct{}; std::uint16_t pwm_hz{};
};
struct ImuCalibrationV1 {
  Fingerprint hardware{}; std::array<std::int8_t,9> transform{};
  std::array<std::int32_t,3> accel_bias_um_s2{}, gyro_bias_urad_s{};
};
struct FfbCapCalibrationV1 { Fingerprint hid{}; std::uint16_t cap_permille{}; Fingerprint evidence_digest{}; };
using CalibrationPayload = std::variant<WheelCalibrationV1,PedalCalibrationV1,VehicleCalibrationV1,ImuCalibrationV1,FfbCapCalibrationV1>;
struct CalibrationRecord { CalibrationKind kind{CalibrationKind::Wheel}; std::uint32_t revision{}; CalibrationPayload payload{}; };
struct CalibrationContext {
  Fingerprint current_identity{}; bool identity_attested{}, invalidation_marker{}, evidence_approved{};
  std::optional<std::uint16_t> confirmed_range_deg{};
  std::optional<std::array<std::int8_t,9>> attested_transform{};
};
// DEV-14 : encode/decode purs, pas d'I/O ni validation matérielle implicite.
struct CalibrationCodec {
  virtual ~CalibrationCodec() = default;
  virtual Result<CalibrationRecord> decode_calibration(Bytes, CalibrationKind, const CalibrationContext&) const = 0;
  virtual Result<std::size_t> encode_calibration(const CalibrationRecord&, const CalibrationContext&, MutableBytes) const = 0;
};
enum class RecordValidity : std::uint8_t { Absent, Valid, Invalid, Incompatible, Ambiguous, Uncertain };
struct ConfigCheck {
  CalibrationKind kind{CalibrationKind::Wheel}; RecordValidity validity{RecordValidity::Absent};
  std::optional<std::uint32_t> revision{}; bool marker_present{}; Reject cause{Reject::None};
};
enum class Slot : std::uint8_t { A, B };
struct SlotSelection { RecordValidity validity{RecordValidity::Absent}; std::optional<Slot> slot{}; };
enum class CommitState : std::uint8_t { Pending, Verified, Failed, Uncertain };
struct CommitHandle { std::uint32_t value{}; };
struct CommitResult { CommitHandle handle{}; CommitState state{CommitState::Pending}; std::optional<std::uint32_t> verified_revision{}; Reject cause{Reject::None}; };
struct CalibrationStore {
  virtual ~CalibrationStore() = default;
  virtual ConfigCheck config_check(CalibrationKind) const = 0; // cache relu, non bloquant
  // Copie complète avant retour : le blob de l'appelant n'est jamais conservé par pointeur.
  virtual Result<CommitHandle> request_commit(CalibrationKind, Bytes complete_record) = 0;
  virtual CommitResult poll(CommitHandle) const = 0;
};
struct OrdinaryRecordV2 { std::uint32_t revision{}; OrdinarySettingsV2 settings{}; };
struct OrdinaryCodec {
  virtual ~OrdinaryCodec() = default;
  virtual Result<OrdinaryRecordV2> decode(Bytes) const = 0;
  virtual Result<std::size_t> encode(const OrdinaryRecordV2&, MutableBytes) const = 0;
};
struct OrdinaryStore {
  virtual ~OrdinaryStore() = default;
  virtual Result<OrdinaryRecordV2> read_verified() const = 0;
  virtual Result<CommitHandle> request_commit(Bytes complete_record) = 0;
  virtual CommitResult poll(CommitHandle) const = 0;
};
// DEV-03 possède les codecs wire, pas le transport ni les records NVS.
struct WireCodec {
  virtual ~WireCodec() = default;
  virtual Result<RadioFrame> decode_radio(Bytes, Direction) const = 0;
  virtual Result<UartFrame> decode_uart(Bytes cobs_without_delimiter, Direction) const = 0;
  virtual Result<std::size_t> encode_radio(const RadioFrame&, Direction, MutableBytes) const = 0;
  virtual Result<std::size_t> encode_uart(const UartFrame&, Direction, MutableBytes) const = 0;
};
enum class ConsoleVerb : std::uint8_t {
  Help, Version, Status, Health, ServiceEnterIsolated, ServiceExit, Capture,
  ConfigCheck, UsbDescribe, UsbAxes, FfbStatus, ImuStatus, PwmStatus, RadioStatus,
  UiStatus, UiPattern, BenchPrepare, BenchConfirm, BenchHold, BenchCancel
};
enum class CaptureChannel : std::uint8_t { Usb, Imu, Radio, Ui, Pwm };
enum class Actuator : std::uint8_t { Ffb, Servo, Esc };
enum class Preset : std::uint8_t { Positive, Negative, Zero, Center, Left, Right, Neutral, ForwardSignal };
enum class Pattern : std::uint8_t { Red, Green, Blue, White, Black, Grid };
struct LeaseToken { std::array<std::uint8_t,16> bytes{}; }; // volatile, jamais LogEvent
struct CaptureArgs { CaptureChannel channel{}; std::uint8_t seconds{}; };
struct PrepareArgs { Actuator actuator{}; Preset preset{}; };
struct HoldArgs { LeaseToken token{}; std::uint32_t seq{}; };
using ConsoleArgs = std::variant<std::monostate,CaptureArgs,PrepareArgs,LeaseToken,HoldArgs,Pattern>;
struct ConsoleCommand { std::uint32_t request_id{}; ConsoleVerb verb{}; ConsoleArgs args{}; };
enum class LeasePhase : std::uint8_t { Inactive, Prepared, Confirmed, Active };
struct LeaseState {
  LeasePhase phase{}; std::uint32_t prepared_ms{}, confirmed_ms{}, first_hold_ms{}, last_hold_ms{}, last_seq{};
  bool bench_test_allowed{};
};
struct LeaseDecision { LeaseState state{}; bool stop_requested{}; Reject cause{Reject::None}; };
// Token remis une seule fois à la réponse directe locale, jamais au LogSink.
struct LeasePreparation { LeaseDecision decision{}; std::optional<LeaseToken> console_only_token{}; };
struct ConsoleParser {
  virtual ~ConsoleParser() = default;
  virtual void feed(Bytes, std::uint32_t local_rx_ms) = 0;
  virtual bool take_stop() = 0; // chemin hors FIFO, ne dépend jamais du log
  virtual std::optional<ConsoleCommand> take_command() = 0;
};
struct BenchLease {
  virtual ~BenchLease() = default;
  virtual LeasePreparation prepare(PrepareArgs, std::uint32_t now_ms) = 0;
  virtual LeaseDecision tick(std::uint32_t now_ms) = 0; // expiration même sans RX
  virtual LeaseDecision confirm(const LeaseToken&, std::uint32_t now_ms) = 0;
  virtual LeaseDecision hold(const HoldArgs&, std::uint32_t now_ms) = 0;
  virtual LeaseDecision cancel(std::uint32_t now_ms) = 0;
};
// Événements typés sans paquet brut, nonce, token ou champ texte libre.
enum class Node : std::uint8_t { Station, Car, Cyd };
enum class Provenance : std::uint8_t { Synthetic, Replay, Hil, Live };
struct StateLog { SafetyOutput output{}; std::uint32_t active_mask{}, latched_mask{}; bool indicator_qualified{}, indicator_healthy{}; };
struct FaultLog { std::uint32_t fault_mask{}, active_mask{}, latched_mask{}; Reason reason{}; Node source{}; };
struct ConfigLog { ConfigCheck check{}; CommitState result{}; bool dirty{}, save_failed{}; };
struct ImuLog {
  std::uint32_t correlation_id{}; // ordinal local pseudonymisé, pas transaction_id wire
  ImuPhase phase{}; ImuReason reason{}; std::uint8_t step{};
  std::optional<std::uint32_t> verified_revision{}; Fingerprint evidence_digest{};
};
struct RadioLog {
  std::uint32_t session_id{}, tx_seq{}, rx_seq{}; // session_id = ordinal local
  std::optional<std::uint32_t> ack_seq{}, rx_age_ms{}, ack_age_ms{}, rtt_ms{};
  std::optional<std::int8_t> rssi_dbm{}; std::uint32_t accepted{}, dropped{}, rejected{}; Reject reject_reason{};
};
struct UiLog { std::uint32_t snapshot_seq{}, rendered_seq{}, render_counter{}; std::optional<std::uint32_t> snapshot_age_ms{}, render_age_ms{}; bool available{}; std::uint8_t driver_fault{}; };
struct FfbLog { FfbOutput output{}; bool allowed{}, preference{}, locked{}, marker_present{}; std::uint16_t cap_permille{}; std::uint8_t gain_pct{}; };
struct HealthLog { std::uint32_t loop_us{}, max_loop_us{}, heap_free_bytes{}, stack_min_bytes{}, queue_depth{}, log_dropped_total{}; };
struct BenchLog { LeasePhase phase{}; Actuator actuator{}; Preset preset{}; std::uint32_t lease_remaining_ms{}; Reject result{}; };
using LogData = std::variant<StateLog,FaultLog,ConfigLog,ImuLog,RadioLog,UiLog,FfbLog,HealthLog,BenchLog>;
struct LogEvent { Node node{}; Provenance provenance{Provenance::Synthetic}; std::uint32_t local_ms{}, seq{}; std::uint64_t boot_pseudonym{}; LogData data{}; };
struct LogSink { virtual ~LogSink() = default; virtual bool try_publish(const LogEvent&) = 0; };
struct Clock { virtual ~Clock() = default; virtual std::uint32_t now_ms() const = 0; };
struct Transport {
  virtual ~Transport() = default;
  virtual bool try_send(Bytes complete_frame) = 0; // copie bornée avant retour
};
struct ActuatorWriter {
  virtual ~ActuatorWriter() = default;
  virtual void apply(const ActuatorCommand&) = 0;
  virtual void stop() = 0; // prioritaire, purge, ne signifie pas arrêt physique
};
struct FfbWriter {
  virtual ~FfbWriter() = default;
  virtual bool try_apply(const FfbOutput&) = 0;
  virtual void stop() = 0;
};
struct SnapshotSink { virtual ~SnapshotSink() = default; virtual bool try_publish(const UiModel&) = 0; };
} // namespace rc::contracts
