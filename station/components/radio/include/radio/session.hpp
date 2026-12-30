#pragma once
#include "contracts/ports.hpp"
#include "wire/codec.hpp"

namespace rc::radio {
using namespace contracts;
inline constexpr std::uint32_t kCommandTimeoutMs=120, kTelemetryTimeoutMs=150,
    kHandshakeTimeoutMs=500, kHelloPeriodMs=100, kNominalPeriodMs=20;
// Backend local uniquement : aucun provisioning ni secret ne traverse le wire.
struct Backend : Transport {
  virtual bool encrypted_peer_ready() const = 0;
  // Générateur matériel qualifié, non nul et neuf ; échec => aucune session.
  virtual bool fresh_nonce(std::uint64_t&) = 0;
};
enum class Role { Station, Car };
enum class Phase { Idle, Hello, Offer, Confirm, Active };
struct Observation {
  SessionIdentity session{};
  ArmRequestIdentity arm_request{}; ArmConfirmation arm_confirmation{};
  Health command_health{}, link_health{}, ack_health{};
  bool remote_state_valid{}; State remote_state{State::Unknown};
  std::uint32_t remote_fault{};
  std::uint32_t command_ack_sent_ms{}; // Heure locale d'émission de la commande acquittée
  std::optional<Telemetry> telemetry{};
  std::int8_t command_rssi{-128}; // only the last accepted COMMAND
};
struct ServiceEnvelope { RadioFrame frame{}; std::uint32_t received_ms{}; };
// Un seul propriétaire (tâche radio). Jamais appelé depuis le callback Wi-Fi.
class Session {
 public:
  Session(Role role, Backend& backend) : role_(role), backend_(backend) {}
  bool begin(std::uint32_t now_ms);
  void tick(std::uint32_t now_ms);
  void receive(Bytes, std::uint32_t now_ms);
  void receive_at(Bytes, std::uint32_t received_ms, std::uint32_t now_ms, std::int8_t rssi=-128);
  void invalidate();
  void set_local_telemetry(const Telemetry& t) { local_=t; }
  void set_outputs_safe(bool safe) { outputs_safe_=safe; }
  Observation observation(std::uint32_t now_ms) const;
  bool send_command(const Command&, std::uint32_t now_ms, std::uint32_t input_epoch=0);
  bool send_telemetry(std::uint32_t now_ms);
  bool send_service(const ImuCalRequest&, std::uint32_t now_ms);
  bool send_service(const ImuCalStatus&, std::uint32_t now_ms);
  std::optional<ServiceEnvelope> take_service() { auto f=service_; service_.reset(); return f; }
  // DEV-04/11 appelle ceci AVANT toute émission/réception en service.
  void inhibit_driving(bool value) { inhibited_=value; if(value && phase_==Phase::Active) service_latched_=true; }
  void input_epoch_changed(std::uint32_t epoch) {
    if(obs_.arm_request.valid && obs_.arm_request.input_epoch!=epoch) invalidate();
  }
  std::optional<Command> take_command() { auto c=command_; command_.reset(); return c; }
  bool take_stop() { const auto v=stop_; stop_=false; return v; }
  // Distinguish an explicit peer STOP from the local loss-of-session latch.
  bool take_received_stop() { const auto v=received_stop_; received_stop_=false; return v; }
  bool take_disarm() { const auto v=disarm_; disarm_=false; return v; }
  RadioLog status(std::uint32_t now_ms) const;
  bool start_capture(std::uint8_t seconds, std::uint32_t now_ms) {
    if(seconds<1 || seconds>10) return false;
    capture_start_=now_ms; capture_duration_=seconds*1000u; capture_read_=capture_write_=0; return true;
  }
  bool capture_active(std::uint32_t now_ms) const { return elapsed_ms(now_ms,capture_start_)<capture_duration_; }
  void stop_capture() { capture_duration_=0; }
  std::optional<RadioLog> take_capture() {
    if(capture_read_==capture_write_) return {};
    return capture_[capture_read_++%capture_.size()];
  }
  std::uint32_t capture_dropped() const { return capture_dropped_; }
 private:
  void receive_impl(Bytes, std::uint32_t received_ms, std::uint32_t now_ms, std::int8_t rssi);
  std::array<RadioLog,32> capture_{};
  std::uint32_t capture_start_{}, capture_duration_{}, capture_read_{}, capture_write_{}, capture_dropped_{};
  struct Tx {
    bool valid{}; std::uint32_t seq{}, sent_ms{}; RadioType type{}; Command command{};
    ArmRequestIdentity arm{};
  };
  std::optional<ServiceEnvelope> service_{};
  bool arm_used_{}, arm_confirmed_{}, inhibited_{}, outputs_safe_{}, service_latched_{};
  std::uint64_t rx_distance_{}, tx_distance_{};
  std::uint32_t driving_rx_seq_{};
  const Tx* find_ack(const RadioHeader&, std::uint32_t now_ms) const;
  void accept_ack(const RadioHeader&, const Tx&, std::uint32_t now_ms);
  void reject(Reject r) { ++rejected_; last_reject_=r; }
  std::array<Tx,64> history_{}; std::size_t history_next_{};
  bool ack_seen_{}, stop_{}, disarm_{}, received_stop_{};
  std::uint32_t ack_seq_{}, accepted_{}, rejected_{}, session_id_{};
  std::optional<std::uint32_t> rtt_{};
  Reject last_reject_{Reject::None}; std::optional<Command> command_{};
  bool send(RadioFrame, std::uint32_t now_ms);
  RadioFrame frame(RadioType, std::uint32_t seq) const;
  Role role_; Backend& backend_; wire::Codec codec_{}; Phase phase_{Phase::Idle};
  std::uint64_t nonce_{}, epoch_{}, previous_nonce_{};
  std::uint32_t phase_ms_{}, hello_ms_{}, tx_seq_{}, rx_seq_{};
  bool hello_sent_{};
  Telemetry local_{}; Observation obs_{};
};
} // namespace rc::radio
