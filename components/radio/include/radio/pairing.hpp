#pragma once
#include "radio/ingress.hpp"
namespace rc::radio {
// Secret temporaire fourni par provisioning LOCAL séparé ; jamais loggé/persisté ici.
// Aucune valeur par défaut utilisable, aucune commande réseau de maintenance.
struct LocalPairing {
  Mac peer{}; std::uint8_t channel{};
  std::array<std::uint8_t,16> pmk{}, lmk{};
  bool isolated{}, outputs_safe{}, operator_attested{}, entropy_verified{};
};
inline bool valid_pairing(const LocalPairing& c) {
  const auto nonzero=[](const auto& a) { return std::any_of(a.begin(),a.end(),[](auto b){return b!=0;}); };
  return c.isolated && c.outputs_safe && c.operator_attested && c.entropy_verified &&
      c.channel>=1 && c.channel<=14 && !(c.peer[0]&1) && nonzero(c.peer) &&
      nonzero(c.pmk) && nonzero(c.lmk) && c.pmk!=c.lmk;
}
} // namespace rc::radio
