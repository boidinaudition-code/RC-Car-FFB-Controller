#pragma once
#include "contracts/ports.hpp"
#include <array>
#include <optional>

namespace rc::imu {
using Vec = std::array<double,3>;
using Transform = std::array<std::int8_t,9>;
inline constexpr double kGravity=9.80665, kPi=3.14159265358979323846;
inline constexpr Transform kIdentity{1,0,0,0,1,0,0,0,1};
double norm(Vec v);
bool finite(Vec v);
// Accumulate on acquisition. On a quiet vehicle the entire bounding box
// usually fits in the stability sphere. Otherwise check the exact samples.
// Avoid hundreds of software double divisions and square roots in a single
// FIFO interval, especially between the two adjacent gyro windows.
struct WindowStats {
  Vec sum{}, low{}, high{};
  void add(Vec sample, bool first);
  Vec mean(std::size_t count) const;
  bool stable(const Vec* samples, std::size_t count, double limit) const;
};
bool proper_rotation(const Transform& r);
Vec transform_vector(const Transform& r, Vec v);
// Extend a free-running u32 acquisition counter. Sample more often than half
// its range; resets, duplicates and backwards/ambiguous jumps are rejected.
class AcquisitionClock {
 public:
  std::optional<std::uint64_t> extend(std::uint32_t ticks_us) {
    if(!seen_) {seen_=true;previous_=ticks_us;extended_=ticks_us;return extended_;}
    const std::uint32_t delta=ticks_us-previous_;
    if(delta==0||delta>=0x80000000u) {seen_=false;return {};}
    extended_+=delta;previous_=ticks_us;return extended_;
  }
 private:
  bool seen_{};std::uint32_t previous_{};std::uint64_t extended_{};
};
struct RawSample {
  Vec accel{}, gyro{};
  std::uint64_t acquired_us{};
  std::uint32_t sequence{};
  bool healthy{}, consecutive{}, cadence_qualified{};
};
enum class Error { None, Io, Timeout, Identity, Configuration, Fifo, Gap, Saturation, Nonfinite, Calibration, Warmup, Stale };
Error sample_error(const RawSample& s);
// timeout_ms is mandatory for every transaction; no bus access in radio callbacks.
struct I2c {
  virtual ~I2c()=default;
  virtual Error read(std::uint8_t reg, std::uint8_t* out, std::size_t n, unsigned timeout_ms)=0;
  virtual Error write(std::uint8_t reg, std::uint8_t value, unsigned timeout_ms)=0;
};
class Lsm6dsox {
 public:
  explicit Lsm6dsox(I2c& bus):bus_(bus){}
  Error configure();
  // One bounded FIFO pair. Acquisition timestamp/sequence must come from a
  // qualified FIFO/clock backend, NEVER the time of this I2C read or nominal ODR.
  Error read_pair(const RawSample& timing, RawSample& out);
  // Timestamped FIFO also uses this decoder after separating the time word.
  using Pair = std::array<std::array<std::uint8_t,7>,2>;
  Error decode_pair(const Pair& words, const RawSample& timing, RawSample& out);
  std::uint32_t overruns() const { return overruns_; }
  std::optional<std::uint8_t> identity() const { return identity_; }
  bool configured() const { return configured_; }
 private:
  std::optional<std::uint8_t> identity_{};
  I2c& bus_; bool configured_{}; bool counter_seen_{}; std::uint8_t counter_{};
  std::uint64_t last_acquired_us_{};
  std::uint32_t last_sequence_{};
  std::uint32_t overruns_{};
};
struct GravityResult { Vec up{}, acceleration{}; bool corrected{}; };
std::optional<GravityResult> gravity_step(Vec up, Vec specific, Vec omega, double dt_s);
class AntiAlias {
 public:
  Vec accel(Vec input); Vec gyro(Vec input);
  void reset() { state_={}; }
 private:
  std::array<std::array<std::array<double,2>,2>,6> state_{};
  Vec filter(Vec input, unsigned offset);
};
struct Reading {
  contracts::ImuSample sample{};
  std::optional<std::uint16_t> age_ms{};
  Error error{Error::Calibration};
};
class Pipeline {
 public:
#ifdef DEV10_NATIVE_PROOF
  // Process-local value, not serializable as a protocol or persistent identity.
  class Ticket {
    friend class Pipeline;
    std::uint64_t serial_;
    explicit Ticket(std::uint64_t serial):serial_(serial) {}
  };
  struct InstalledV1 {
    static constexpr auto kind=contracts::CalibrationKind::Imu;
    std::uint32_t revision;
    contracts::ImuCalibrationV1 payload;
    contracts::CalibrationContext context;
    Ticket ticket;
  };
  Pipeline()=default;
  Pipeline(const Pipeline&)=delete;
  Pipeline& operator=(const Pipeline&)=delete;
  bool install(const contracts::CalibrationRecord&, const contracts::CalibrationContext&);
  std::optional<InstalledV1> installed() const { return proof_; }
  bool current(Ticket t) const { return proof_ && proof_->ticket.serial_==t.serial_; }
  enum class Check { Unavailable, Withdrawn, Current };
  // Caller supplies null when no exclusive owner turn is available. This
  // does not acquire ownership, try a lock, or consult a cached snapshot.
  static Check check(const Pipeline* owner, Ticket t) {
    if(!owner) return Check::Unavailable;
    return owner->current(t) ? Check::Current : Check::Withdrawn;
  }
  void context_lost() { proof_.reset(); }
#endif
  bool calibration(const contracts::ImuCalibrationV1& record,
                   const contracts::CalibrationContext& context);
  void withdraw_calibration() { begin_attempt(); }
  // Volatile attitude must be acquired at flat +Z for 3 continuous seconds.
  bool initialize_flat(const RawSample& s);
  bool process(const RawSample& s);
  Reading reading(std::uint64_t now_us);
  void invalidate(Error error);
  bool calibrated() const { return calibrated_; }
  bool attitude_initialized() const { return attitude_; }
  std::optional<Transform> transform() const { return calibrated_?std::optional<Transform>(r_):std::nullopt; }
  std::optional<double> observed_odr_hz() const;
  std::optional<Vec> raw_accel_bias_m_s2() const { return calibrated_?std::optional<Vec>(ba_):std::nullopt; }
  std::optional<Vec> raw_gyro_bias_rad_s() const { return calibrated_?std::optional<Vec>(bw_):std::nullopt; }
 private:
  Transform r_{}; Vec ba_{}, bw_{}, up_{};
  WindowStats flat_a_{}, flat_w_{};
  void begin_attempt();
  bool apply(const contracts::ImuCalibrationV1&,const contracts::CalibrationContext&);
#ifdef DEV10_NATIVE_PROOF
  std::optional<InstalledV1> proof_;
#endif
  std::array<Vec,1002> flat_accel_{},flat_gyro_{};
  bool calibrated_{}, attitude_{}, seen_{}, flat_seen_{};
  std::uint64_t last_us_{}, warm_us_{}, flat_first_{}, flat_last_{}, accepted_intervals_{};
  std::uint32_t last_seq_{}, flat_seq_{}, flat_count_{};
  AntiAlias filter_{}; contracts::ImuSample latest_{}; Error error_{Error::Calibration};
};
// Data-only diagnostic endpoint. Parser, envelopes and scheduling belong to
// DEV-13/19. Invalid measurements remain absent, not a held last valid value.
struct Diagnostic {
  Reading reading{}; std::uint32_t fifo_overruns{};
  std::optional<std::array<std::int16_t,6>> wire_values{};
};
Diagnostic diagnostic(Pipeline& pipeline, std::uint64_t now_us, std::uint32_t overruns);
class Capture {
 public:
  bool begin(std::uint64_t now_us, unsigned seconds, bool isolated_passive);
  std::optional<Diagnostic> take(Pipeline&, std::uint64_t now_us, std::uint32_t overruns, bool isolated_passive);
  void cancel() { active_=false; }
 private:
  bool active_{}; std::uint64_t start_{}, end_{}, next_{};
};
} // namespace rc::imu
