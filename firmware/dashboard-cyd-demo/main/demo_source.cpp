#include "demo_source.hpp"

#include <algorithm>
#include <cmath>

namespace rc::cyd_demo {
namespace {

using namespace contracts;

constexpr unsigned kCarValid = 1u << 0;
constexpr unsigned kRadioOk = 1u << 1;
constexpr unsigned kFfbEnabled = 1u << 3;
constexpr unsigned kImuFresh = 1u << 4;
constexpr unsigned kImuCalibrated = 1u << 5;

std::string_view trim(std::string_view sv) {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
    sv.remove_suffix(1);
  }
  return sv;
}

} // namespace

DemoSource::DemoSource() {
  snap_.local_state = State::Disarmed;
  snap_.car_state = State::Disarmed;
  snap_.page = 1;
  snap_.selection = 0;
  snap_.ui_mode = 0;
  snap_.gain_pct = 75;
  snap_.profile_id = 0;
  snap_.accel_limit_pct = 80;
  snap_.brightness_pct = 100;
  snap_.steering_expo_pct = 20;
  snap_.accel_progress_pct = 35;
  snap_.wheel_range_deg = 270;
  snap_.center_pct = 40;
  snap_.damping_pct = 30;
  snap_.lateral_pct = 65;
  snap_.yaw_pct = 45;
  snap_.road_pct = 25;
  snap_.battery_mv = 7900;
  snap_.rssi = -54;
  snap_.rtt_ms = 12;
  snap_.validity = kCarValid | kImuFresh | kImuCalibrated;
  snap_.flags = kRadioOk;
  diag_.diag_validity = 1;
  diag_.station_version = (1u << 24) | (5u << 16) | 0u;
  diag_.car_version = (1u << 24) | (5u << 16) | 0u;
  diag_.cyd_version = (1u << 24) | (5u << 16) | 0u;
}

void DemoSource::apply_scenario(Scenario s, std::uint32_t now_ms) {
  scenario_ = s;
  scenario_since_ms_ = now_ms;
  snap_.local_fault = 0;
  snap_.car_fault = 0;
  snap_.reason = Reason::None;
  snap_.operating_mode = OperatingMode::Normal;
  snap_.ui_mode = 0;
  snap_.subpage = 0;
  snap_.edit_param = 0;
  snap_.imu_cal_phase = ImuPhase::Absent;
  snap_.imu_cal_reason = ImuReason::None;
  notice_.reset();

  switch (s) {
    case Scenario::AutoTour:
    case Scenario::Drive:
      snap_.page = 1;
      snap_.local_state = State::Armed;
      snap_.car_state = State::Armed;
      snap_.flags = kRadioOk | kFfbEnabled;
      break;
    case Scenario::QuickEdit:
      snap_.page = 2;
      snap_.local_state = State::Disarmed;
      snap_.car_state = State::Disarmed;
      snap_.flags = kRadioOk;
      snap_.selection = 0;
      snap_.ui_mode = 1; // Edit
      snap_.edit_param = 1;
      snap_.candidate = 80;
      break;
    case Scenario::FfbView:
      snap_.page = 3;
      snap_.local_state = State::Disarmed;
      snap_.car_state = State::Disarmed;
      snap_.flags = kRadioOk;
      snap_.selection = 2;
      break;
    case Scenario::Telemetry:
      snap_.page = 4;
      snap_.local_state = State::Armed;
      snap_.car_state = State::Armed;
      snap_.flags = kRadioOk | kFfbEnabled;
      break;
    case Scenario::System:
      snap_.page = 5;
      snap_.local_state = State::Disarmed;
      snap_.car_state = State::Disarmed;
      snap_.flags = kRadioOk;
      snap_.selection = 2;
      break;
    case Scenario::ImuWizard:
      snap_.page = 5;
      snap_.subpage = 5;
      snap_.ui_mode = 2; // Subpage
      snap_.local_state = State::Disarmed;
      snap_.car_state = State::Disarmed;
      snap_.flags = kRadioOk;
      snap_.calibration_step = 2;
      snap_.calibration_total = 10;
      snap_.imu_cal_phase = ImuPhase::Capturing;
      snap_.imu_cal_progress_pct = 0;
      snap_.imu_cal_faces = 0x01;
      snap_.imu_cal_revision = 4;
      snap_.imu_cal_valid = 1;
      break;
    case Scenario::Degraded:
      snap_.operating_mode = OperatingMode::DegradedCyd;
      snap_.local_state = State::Disarmed;
      snap_.car_state = State::Disarmed;
      snap_.flags = kRadioOk;
      break;
    case Scenario::Failsafe:
      snap_.local_state = State::Failsafe;
      snap_.car_state = State::Failsafe;
      snap_.reason = Reason::Link;
      snap_.local_fault = static_cast<std::uint32_t>(Fault::TelemetryTimeout);
      snap_.flags = 0;
      break;
    case Scenario::Stop:
      snap_.local_state = State::Disarmed;
      snap_.car_state = State::Disarmed;
      snap_.reason = Reason::Stop;
      snap_.local_fault = static_cast<std::uint32_t>(Fault::StopGt);
      snap_.flags = kRadioOk;
      break;
  }
}

void DemoSource::step(std::uint32_t now_ms) {
  if (start_ms_ == 0) start_ms_ = now_ms;

  if (auto_tour_ && elapsed_ms(now_ms, scenario_since_ms_) >= 5000) {
    constexpr std::array<Scenario, 8> kTour{
        Scenario::Drive, Scenario::QuickEdit, Scenario::FfbView,
        Scenario::Telemetry, Scenario::System, Scenario::ImuWizard,
        Scenario::Degraded, Scenario::Failsafe};
    tour_idx_ = static_cast<std::uint8_t>((tour_idx_ + 1) % kTour.size());
    apply_scenario(kTour[tour_idx_], now_ms);
  }

  const double t = static_cast<double>(elapsed_ms(now_ms, start_ms_)) / 1000.0;
  const double s1 = std::sin(t * 1.4);
  const double s2 = std::sin(t * 0.7);

  snap_.steering = static_cast<std::int16_t>(s1 * 780.0);
  snap_.accel = static_cast<std::uint16_t>(std::max(0.0, s2) * 850.0);
  snap_.brake = static_cast<std::uint16_t>(std::max(0.0, -s2) * 620.0);
  snap_.ffb_permille = static_cast<std::int16_t>(s1 * 650.0);
  snap_.ay_cms2 = static_cast<std::int16_t>(s1 * 480.0);
  snap_.yaw_ddeg_s = static_cast<std::int16_t>(s1 * 320.0);
  snap_.battery_mv = static_cast<std::uint16_t>(7850 + static_cast<int>(s2 * 120.0));
  snap_.rssi = static_cast<std::int8_t>(-56 + static_cast<int>(s1 * 6.0));
  snap_.rtt_ms = static_cast<std::uint16_t>(11 + static_cast<int>(std::abs(s2) * 5.0));

  diag_.raw_steering = 32768 + static_cast<std::int32_t>(s1 * 18000.0);
  diag_.raw_accel = 255 - static_cast<std::int32_t>(snap_.accel * 255 / 1000);
  diag_.raw_brake = 255 - static_cast<std::int32_t>(snap_.brake * 255 / 1000);

  if (snap_.page == 2 && snap_.ui_mode == 1) {
    const std::uint32_t dt = elapsed_ms(now_ms, scenario_since_ms_);
    snap_.candidate = static_cast<std::int32_t>(70 + ((dt / 500) % 4) * 5);
  }

  if (snap_.page == 5 && snap_.subpage == 5) {
    const std::uint32_t dt = elapsed_ms(now_ms, scenario_since_ms_);
    const std::uint8_t step_idx = static_cast<std::uint8_t>(2 + ((dt / 700) % 9));
    snap_.calibration_step = step_idx;
    snap_.imu_cal_progress_pct = static_cast<std::uint8_t>((dt % 700) * 100 / 700);
    snap_.imu_cal_faces = static_cast<std::uint8_t>((1u << std::min<unsigned>(step_idx - 1, 6)) - 1u);
    if (step_idx == 10) {
      snap_.imu_cal_phase = ImuPhase::Committed;
      snap_.imu_cal_progress_pct = 100;
      snap_.imu_cal_faces = 0x3f;
      snap_.imu_cal_revision = 5;
    } else {
      snap_.imu_cal_phase = ImuPhase::Capturing;
    }
  }
}

bool DemoSource::handle_command(std::string_view line, std::uint32_t now_ms) {
  line = trim(line);
  if (line.empty()) return false;
  if (line == "auto on") { auto_tour_ = true; return true; }
  if (line == "auto off") { auto_tour_ = false; return true; }
  if (line == "page 1" || line == "scenario drive") { auto_tour_ = false; apply_scenario(Scenario::Drive, now_ms); return true; }
  if (line == "page 2" || line == "scenario edit") { auto_tour_ = false; apply_scenario(Scenario::QuickEdit, now_ms); return true; }
  if (line == "page 3" || line == "scenario ffb") { auto_tour_ = false; apply_scenario(Scenario::FfbView, now_ms); return true; }
  if (line == "page 4" || line == "scenario telemetry") { auto_tour_ = false; apply_scenario(Scenario::Telemetry, now_ms); return true; }
  if (line == "page 5" || line == "scenario system") { auto_tour_ = false; apply_scenario(Scenario::System, now_ms); return true; }
  if (line == "imu" || line == "scenario imu") { auto_tour_ = false; apply_scenario(Scenario::ImuWizard, now_ms); return true; }
  if (line == "scenario degraded") { auto_tour_ = false; apply_scenario(Scenario::Degraded, now_ms); return true; }
  if (line == "scenario failsafe") { auto_tour_ = false; apply_scenario(Scenario::Failsafe, now_ms); return true; }
  if (line == "scenario stop") { auto_tour_ = false; apply_scenario(Scenario::Stop, now_ms); return true; }
  if (line == "next") {
    auto_tour_ = false;
    const std::uint8_t next_p = static_cast<std::uint8_t>((snap_.page % 5) + 1);
    apply_scenario(static_cast<Scenario>(next_p), now_ms);
    return true;
  }
  if (line == "prev") {
    auto_tour_ = false;
    const std::uint8_t prev_p = static_cast<std::uint8_t>(snap_.page <= 1 ? 5 : snap_.page - 1);
    apply_scenario(static_cast<Scenario>(prev_p), now_ms);
    return true;
  }
  return false;
}

cyd_ui::SnapshotView DemoSource::view() const {
  return cyd_ui::SnapshotView{&snap_, &diag_, notice_, true, diag_.cyd_version};
}

} // namespace rc::cyd_demo
