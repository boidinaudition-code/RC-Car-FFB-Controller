#pragma once
#include "contracts/types.hpp"
#include <string_view>
namespace rc::contracts {
// Généré par tools/reference/contracts_tables.py ; source config/parameters.json.
struct ParameterSpec { std::uint16_t id; std::string_view key, type, unit; std::int32_t minimum, maximum, step, default_value; std::string_view scope, access, persistence; };
inline constexpr std::array<ParameterSpec,14> kParameters{{
  {1, "gain_pct", "integer", "percent", 0, 100, 5, 30, "profile", "disarmed_edit_or_armed_decrease_or_qualified_armed_increase", "profile_nvs"},
  {2, "profile_id", "enum", "id", 0, 2, 1, 0, "global", "disarmed_edit_or_qualified_armed_switch", "station_nvs"},
  {3, "accel_limit_pct", "integer", "percent", 0, 20, 5, 20, "global", "disarmed_edit", "station_nvs"},
  {4, "brightness_pct", "integer", "percent", 0, 100, 10, 80, "global", "disarmed_edit_or_qualified_armed_edit", "station_nvs"},
  {5, "center_pct", "integer", "percent", 0, 100, 5, 25, "profile", "disarmed_edit", "profile_nvs"},
  {6, "damping_pct", "integer", "percent", 0, 100, 5, 20, "profile", "disarmed_edit", "profile_nvs"},
  {7, "lateral_pct", "integer", "percent", 0, 100, 5, 15, "profile", "disarmed_edit", "profile_nvs"},
  {8, "yaw_pct", "integer", "percent", 0, 100, 5, 10, "profile", "disarmed_edit", "profile_nvs"},
  {9, "road_pct", "integer", "percent", 0, 100, 5, 30, "profile", "disarmed_edit", "profile_nvs"},
  {10, "wheel_range_deg", "integer", "degree", 180, 900, 30, 270, "global", "disarmed_calibration", "station_calibration"},
  {11, "ffb_preference", "boolean", "bool", 0, 1, 1, 0, "global", "off_anytime_on_explicit_disarmed", "station_nvs"},
  {12, "ffb_cap_permille", "integer", "permille", 0, 150, 5, 50, "safety_calibration", "local_service_only", "station_safety_nvs"},
  {13, "steering_expo_pct", "integer", "percent", 0, 70, 5, 35, "global", "disarmed_edit", "station_nvs"},
  {14, "accel_progress_pct", "integer", "percent", 0, 100, 5, 50, "global", "disarmed_edit", "station_nvs"},
}};
struct SafetyConstant { std::string_view key; std::uint32_t value; };
inline constexpr std::array<SafetyConstant,15> kSafetyConstants{{
  {"command_timeout_ms", 120},
  {"telemetry_timeout_ms", 150},
  {"ack_timeout_ms", 150},
  {"arm_pending_timeout_ms", 150},
  {"first_run_timeout_ms", 150},
  {"cyd_snapshot_timeout_ms", 500},
  {"cyd_render_timeout_ms", 1000},
  {"handshake_timeout_ms", 500},
  {"start_hold_ms", 1000},
  {"neutral_hold_ms", 500},
  {"accel_hard_max_pct", 20},
  {"ffb_initial_cap_permille", 50},
  {"ffb_absolute_max_permille", 150},
  {"reverse_allowed", 0},
  {"auto_rearm", 0},
}};
inline constexpr std::array<ProfileSettings,3> kProfileDefaults{{
  {30, 25, 20, 15, 10, 30},
  {50, 40, 35, 30, 15, 15},
  {40, 25, 30, 20, 20, 70},
}};
constexpr bool valid_parameter_value(std::uint16_t id, std::int32_t value) {
  for(const auto& p : kParameters) if(p.id==id)
    return value>=p.minimum && value<=p.maximum && (value-p.minimum)%p.step==0;
  return false;
}
} // namespace rc::contracts
