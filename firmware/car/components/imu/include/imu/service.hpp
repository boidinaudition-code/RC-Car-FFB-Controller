#pragma once
#include "imu/calibration.hpp"

namespace rc::imu {
// Local acquisition evidence only; never calibration provenance or permission.
enum class RawState { Unknown, Responding, Lost };
struct RawObservation {
  RawState state{RawState::Unknown};
  std::optional<std::uint64_t> observed_us{}, acquired_us{};
  Error error{Error::None};
};
// Named data fields for the JSONL imu event; nullopt serializes as null.
struct LogSample {
  bool valid{};
  std::optional<std::uint16_t> age_ms{};
  std::optional<std::int16_t> ax_cms2{}, ay_cms2{}, az_cms2{}, gx_ddeg_s{}, gy_ddeg_s{}, gz_ddeg_s{};
  std::uint32_t fifo_overruns{};
};
struct Status {
  std::optional<std::uint8_t> identity{};
  bool configured{}, calibrated{}, attitude_initialized{};
  unsigned nominal_odr_hz{208};
  std::optional<double> observed_odr_hz{}, raw_accel_norm_m_s2{};
  std::optional<Transform> transform{};
  std::optional<Vec> raw_accel_bias_m_s2{}, raw_gyro_bias_rad_s{};
  Error error{Error::Calibration};
  LogSample data{};
};
// IMU predicate only. Caller still checks live RX/session and global interlocks.
inline bool imu_rx_ready(bool valid, std::optional<std::uint16_t> transmitted_age_ms) {
  return valid && transmitted_age_ms && *transmitted_age_ms<30;
}
// Single task owner, no actuator/transport/storage. The supplied time is from
// the same monotone clock domain as the qualified FIFO acquisition timestamps.
class Service {
 public:
  Service(Lsm6dsox& driver, Pipeline& pipeline, Calibration& measurement)
    : driver_(driver),pipeline_(pipeline),measurement_(measurement) {}
  Error configure(std::uint64_t now_us);
  Error acquire(const RawSample& timing, std::uint64_t now_us, bool isolated_passive);
  void tick(std::uint64_t now_us, bool isolated_passive);
  Status imu_status(std::uint64_t now_us);
  RawObservation raw_observation(std::uint64_t now_us) const;
  bool capture_imu(std::uint64_t now_us, unsigned seconds, bool isolated_passive);
  std::optional<LogSample> capture_sample(std::uint64_t now_us, bool isolated_passive);
  bool imu_ready(std::uint64_t now_us, bool isolated_passive);
 private:
  void invalidate(Error, std::uint64_t now_us);
  bool expire(std::uint64_t now_us);
  Lsm6dsox& driver_;
  Pipeline& pipeline_;
  Calibration& measurement_;
  Capture capture_{};
  std::optional<std::uint64_t> last_us_{}, reject_through_us_{};
  std::optional<double> raw_norm_{};
  RawObservation raw_{};
};
} // namespace rc::imu
