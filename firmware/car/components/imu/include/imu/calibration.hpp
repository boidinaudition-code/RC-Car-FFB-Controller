#pragma once
#include "imu/imu.hpp"

namespace rc::imu {
// Fixed storage (about 48 KiB); allocate in internal RAM, not on a task stack.
class StaticWindow {
 public:
  void reset();
  contracts::ImuReason append(const RawSample&, const Transform&, Vec direction,
                              Vec accel_bias={}, std::optional<Vec> gyro_bias={});
  bool complete() const { return complete_; }
  Vec mean_accel() const; Vec mean_gyro() const;
  unsigned progress() const;
 private:
  std::array<Vec,1002> accel_{},gyro_{};
  WindowStats a_{}, w_{};
  std::size_t count_{}; bool complete_{};
  std::uint64_t first_{},last_{}; std::uint32_t seq_{};
};
struct MeasurementStatus {
  contracts::ImuPhase phase{contracts::ImuPhase::Wait};
  contracts::ImuReason reason{};
  std::uint8_t step{2},progress_pct{},accepted_faces{};
};
// Measurement engine only. DEV-11 owns request deduplication, transaction,
// interlocks and SAVE; DEV-14 owns encode/commit/readback. No actuator/store I/O.
class Calibration {
 public:
  bool start(Transform attested, contracts::Fingerprint hardware, bool identity_attested);
  bool capture(unsigned step, std::uint64_t now_us); // fresh action, never a held button
  MeasurementStatus feed(const RawSample& sample, std::uint64_t now_us);
  MeasurementStatus tick(std::uint64_t now_us, bool interlocks_healthy);
  void cancel();
  MeasurementStatus status() const { return status_; }
  std::optional<contracts::ImuCalibrationV1> candidate() const;
 private:
  enum class Phase { Static, GyroEstimate, GyroCheck, YawInitial, YawWait, YawRamp, YawMove };
  bool active_{}, identity_{}; Transform r_{}; contracts::Fingerprint hardware_{};
  MeasurementStatus status_{}; StaticWindow window_{};
  std::array<Vec,6> faces_{}; Vec ba_{},bw_{};
  Phase phase_{Phase::Static};
  bool seen_{}, final_candidate_{};
  RawSample previous_{}; std::uint64_t capture_first_{},yaw_t0_{},final_t1_{};
  double yaw_{},perp_{},reverse_{},final_yaw_{},final_perp_{},final_reverse_{};
  MeasurementStatus reject(contracts::ImuReason);
  void accept(); bool solve_faces();
};
} // namespace rc::imu
