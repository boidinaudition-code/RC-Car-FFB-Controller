#pragma once
#include "usb_transport.hpp"
#include "contracts/ports.hpp"

namespace rc::usb {
// Sous-ensemble de bring-up passif ; remplaçable par le ConsoleParser DEV-04.
// Aucun verbe actif, aucun lease. Une commande en attente, STOP hors file.
// La commande "mode switch" est gérée directement (pas via ConsoleVerb).
class PassiveParser final : public contracts::ConsoleParser {
 public:
  void feed(contracts::Bytes bytes, std::uint32_t local_rx_ms) override;
  bool take_stop() override { bool v=stop_; stop_=false; return v; }
  std::optional<contracts::ConsoleCommand> take_command() override {
    auto v=pending_; pending_.reset(); return v;
  }
  // Drapeau explicite pour la bascule de mode (commande "mode switch").
  bool take_mode_switch() { bool v=mode_switch_; mode_switch_=false; return v; }
  std::uint32_t rejected() const { return rejected_; }
 private:
  void complete();
  std::array<char,129> line_{};
  std::size_t length_{};
  std::uint32_t started_{}, rejected_{};
  bool discard_{}, stop_{}, mode_switch_{};
  std::optional<contracts::ConsoleCommand> pending_{};
};

class Diagnostic {
 public:
  // handle — traite les commandes ConsoleVerb standard.
  // mode_switch_state : état courant de la bascule (pour journalisation dans status).
  void handle(const contracts::ConsoleCommand&, Transport&, std::uint32_t now_ms,
              char*, std::size_t, ModeSwitchState, std::uint16_t bcd_device,
              unsigned switch_attempts);
  // Surcharge de compatibilité sans mode switch (pour les tests existants).
  void handle(const contracts::ConsoleCommand& c, Transport& t, std::uint32_t now_ms,
              char* out, std::size_t n) {
    handle(c, t, now_ms, out, n, ModeSwitchState::Idle, 0, 0);
  }
  void stop(Transport& t) { t.stop_capture(); }
  bool service() const { return service_; }
 private:
  bool service_{};
};
// Hex brut HID uniquement ; jamais de chaîne USB, ni token.
void hex(const std::uint8_t*, std::size_t, char*);
void start_passive_host(); // ESP-IDF seulement, pas de flash implicite.
} // namespace rc::usb
