#pragma once
#include "contracts/types.hpp"
#include <string_view>
namespace rc::contracts {
// Métadonnées de compatibilité UART v5. Seuls ID, minimum, maximum
// et pas servent à vérifier les trames. Les profils et valeurs initiales
// utilisés sur la S3 sont définis par tuning_store.hpp.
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
constexpr bool valid_parameter_value(std::uint16_t id, std::int32_t value) {
  for(const auto& p : kParameters) if(p.id==id)
    return value>=p.minimum && value<=p.maximum && (value-p.minimum)%p.step==0;
  return false;
}
} // namespace rc::contracts
