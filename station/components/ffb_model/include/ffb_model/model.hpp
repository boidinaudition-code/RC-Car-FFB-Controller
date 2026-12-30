#pragma once
#include "contracts/types.hpp"
#include <array>

namespace rc::ffb {
// Entrées SI déjà corrigées/anti-aliasées ; x calibré AVANT courbe direction.
// Double pour le rejeu de référence ; aucun transport ni estimation de vitesse.
struct Input {
  std::uint32_t now_ms{}, rx_age_ms{};
  std::uint16_t imu_age_ms{0xffff};
  double x{}, ax_m_s2{}, ay_m_s2{}, az_m_s2{}, yaw_rad_s{};
  bool allowed{}, input_valid{}, imu_valid{};
  contracts::ProfileSettings settings{};
  std::uint16_t cap_permille{};
};
struct Trace {
  double center{}, damp{}, lateral{}, yaw{}, road{}, gate{}, freshness{}, dynamic{}, raw{};
  int limit_permille{};
  double continuous{}, velocity_s_inv{};
  bool active{};
};
using Coefficients = std::array<double,5>; // Kc, Kd, Ka, Kr, Kb
Coefficients coefficients(const contracts::ProfileSettings& settings);

double blend(double source, double target, std::uint32_t elapsed_ms);
// Préconditions numériques : valeurs finies, limit>=0, dt dans [0.001,0.030].
double live_ramp(double previous, double target, double limit, double dt, bool stop=false);
enum class Envelope { LiveV4, HistoricalV1 };
class Model {
 public:
  explicit Model(Envelope envelope=Envelope::LiveV4) : envelope_(envelope) {}
  // Appel synchronisé après le dernier step ; qualification attestée par l'appelant.
  bool begin_transition(const contracts::ProfileSettings& target, std::uint32_t now_ms, bool qualified);
  bool transitioning() const { return transitioning_; }
  contracts::FfbOutput step(const Input& input);
  contracts::FfbOutput step(const contracts::FfbInput& input);
  void reset();
  const Trace& trace() const { return trace_; }
 private:
  Envelope envelope_;
  bool transitioning_{}, gain_ramping_{};
  std::uint32_t transition_ms_{};
  contracts::ProfileSettings previous_settings_{}, transition_target_{};
  Coefficients transition_source_{};
  bool initialized_{}, active_{};
  std::uint32_t time_ms_{}, on_ms_{}, off_ms_{};
  double prev_x_{}, velocity_{}, ax_{}, ay_{}, yaw_{}, base_z_{}, road_{}, gate_{}, u_{};
  Trace trace_{};
};
} // namespace rc::ffb
