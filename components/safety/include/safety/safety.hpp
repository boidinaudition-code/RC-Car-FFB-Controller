#pragma once
#include "contracts/ports.hpp"
#include "contracts/parameters.hpp"

namespace rc::safety {
using namespace contracts;
constexpr std::uint32_t bit(Fault f) { return static_cast<std::uint32_t>(f); }
constexpr bool token_session_valid(SessionIdentity s) {
  return s.valid && s.station_nonce!=0 && s.car_epoch!=0;
}
constexpr bool same_session(SessionIdentity a, SessionIdentity b) {
  return token_session_valid(a) && token_session_valid(b) &&
    a.station_nonce==b.station_nonce && a.car_epoch==b.car_epoch;
}
constexpr bool fresh(Health h, std::uint32_t now, std::uint32_t limit, bool progress=false) {
  return h.valid && (!progress || h.progressing) &&
    elapsed_ms(now,progress?h.last_progress_ms:h.last_valid_ms)<limit;
}
constexpr bool neutral(const WheelInput& w) {
  return w.valid && w.steering_permille==0 && w.accelerator_permille==0 && w.brake_permille==0;
}
Reason fault_reason(std::uint32_t mask);
// État explicite, sans I/O. Les booléens ne sont pas des qualifications matérielles.
struct StationState {
  SafetyState core{};
  OperatingMode mode{OperatingMode::Normal};
  std::uint32_t active_mask{}, blocking_mask{}, previous_active{}, ps_since_ms{};
  Health previous_link{}, previous_ack{}, previous_ui{};
  SessionIdentity session{}, rejected_session{};
  bool session_invalidated{}, ffb_arm_authorized{}, ffb_off_latched{}, preference_off{}, ps_tracking{},
    ps_release_required{true}, previous_start{}, previous_ps{}, previous_select{},
    service_inhibited{};
  Reason refusal{Reason::None};
};
// Tous les événements du même cycle sont collectés avant cet appel unique.
// STOP d'une source éphémère doit rester capturé jusqu'à cet appel.
SafetyOutput station_step(StationState&, const SafetyInput&);
bool acknowledge_ffb(StationState&, const SafetyInput&); // commit/marker déjà relus, jamais NVS ici

struct CarInput {
  std::uint32_t now_ms{}, local_fault{};
  bool initialized{}, config_valid{}, pwm_healthy{}, nc_clear{}, imu_healthy{};
  SessionIdentity session{};
  Health command_health{}; // dernière COMMAND acceptée, pas IMU_CAL_REQ
  bool command_received{}, command_accepted{};
  std::uint32_t received_ms{};
  Command command{};
  std::uint8_t local_cap_pct{};
  bool service_inhibited{};
};
struct CarState {
  SafetyState core{};
  SessionIdentity session{}, rejected_session{};
  Health previous_command{};
  bool awaiting_run{}, arm_consumed{}, session_invalidated{}, run_active{};
  Command last_command{};
  std::uint32_t active_mask{}, previous_active{};
};
struct CarOutput {
  SafetyOutput safety{};
  ActuatorCommand command{};
  bool inhibit_pwm{true}, bounded_center{}, invalidate_session{}, awaiting_run{};
};
CarOutput car_step(CarState&, const CarInput&);
} // namespace rc::safety
