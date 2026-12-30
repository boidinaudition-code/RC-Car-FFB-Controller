#pragma once
#include "radio/session.hpp"
#include <cassert>
#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

#ifdef NDEBUG
#error Assertions must remain active in every configuration
#endif
#if !defined(__linux__) || defined(ESP_PLATFORM) || defined(ARDUINO) || defined(RC_D1_RADIO_BENCH) || defined(RC_FFB_QUALIFIED) || defined(RC_CONTROLS_QUALIFIED)
#error This is not a firmware profile or a physical qualification
#endif

namespace host {
using namespace rc::contracts;
using Datagram = std::vector<std::uint8_t>;
inline Bytes bytes(const Datagram& d) { return {d.data(), d.size()}; }
inline constexpr unsigned kHidLeft = 8500, kHidCenter = 32000, kHidRight = 60000;
inline constexpr unsigned kRange = 600, kExpo = 35, kStationCap = 15;
inline constexpr unsigned kServoLeft = 1130, kServoCenter = 1479, kServoRight = 1856;
inline constexpr unsigned kVehicleCap = 13;
inline constexpr std::array<std::uint8_t, 3> kRest{249, 246, 243}, kFull{21, 33, 17};
inline constexpr unsigned kOptions = 1u << 9;

// A reservation never invokes the receiver. The fixture moves committed bytes
// across the transport at a separately scheduled RX event.
class Transport final : public rc::radio::Backend {
 public:
  explicit Transport(std::uint64_t nonce) : nonce_(nonce) {}
  bool encrypted_peer_ready() const override { return true; } // isolated simulated peer
  bool fresh_nonce(std::uint64_t& n) override { n = ++nonce_; return true; }
  bool try_send(Bytes b) override {
    if (!pending_.empty() || !out_.empty()) return false;
    pending_.assign(b.data, b.data + b.size);
    return true;
  }
  bool reserved() const { return !pending_.empty(); }
  void abort() { pending_.clear(); }
  bool commit() {
    if (pending_.empty() || !out_.empty()) return false;
    out_.swap(pending_);
    return true;
  }
  Datagram take() { return std::exchange(out_, {}); }
 private:
  std::uint64_t nonce_;
  Datagram pending_, out_;
};

// Test observations, never fed into either decision maker.
struct StationAudit {
  bool qualified{}, admissible{};
  State state{};
  ArmAckKind proof{};
};
struct RunEvent {
  SessionIdentity tuple{};
  unsigned seq{}, rx_ms{}, decision_ms{}, nc_generation{};
  int steering{};
};
struct ServoCall {
  RunEvent run{};
  unsigned published_ms{}, applied_ms{}, width_us{};
};
struct ServoEvent {
  enum class Kind { Request, Invocation, Accepted, Refused };
  Kind kind;
  RunEvent run;
  unsigned published_ms, at_ms, width_us;
};
struct Journal {
  std::vector<RunEvent> admitted;
  std::vector<ServoCall> delivered;
  struct OverflowVeto { RunEvent run; unsigned applied_ms; };
  std::vector<OverflowVeto> overflow_vetoes;
  std::vector<ServoEvent> servo_events;
  bool servo_online{true}; // simulated port availability, not a safety decision
  bool servo_accepts{true}; // response of the simulated sink, independent of lane qualification
  void record_servo(ServoEvent event) {
    servo_events.push_back(event);
    const auto& r = event.run;
    const char* kind = event.kind == ServoEvent::Kind::Request ? "request" :
        event.kind == ServoEvent::Kind::Invocation ? "invocation" :
        event.kind == ServoEvent::Kind::Accepted ? "accepted" : "refused";
    std::printf("V servo %s tuple=%llu/%llu seq=%u rx=%u decision=%u publish=%u at=%u nc_generation=%u width_us=%u\n",
        kind, static_cast<unsigned long long>(r.tuple.station_nonce), static_cast<unsigned long long>(r.tuple.car_epoch),
        r.seq, r.rx_ms, r.decision_ms, event.published_ms, event.at_ms, r.nc_generation, event.width_us);
  }
  std::optional<ServoCall> write_servo(ServoCall call) {
    record_servo({ServoEvent::Kind::Invocation, call.run, call.published_ms, call.applied_ms, call.width_us});
    if (!servo_online) return {};
    if (!servo_accepts) {
      std::printf("fixture servo returned negative seq=%u at=%u\n", call.run.seq, call.applied_ms);
      return {};
    }
    delivered.push_back(call);
    return call;
  }
};
struct VehicleAudit {
  bool nc_closed{};
  std::optional<unsigned> neutral_rx_ms;
};

class Station {
 public:
  Station();
  ~Station();
  void rx(Datagram data, unsigned rx_ms);
  StationAudit cycle(unsigned now, unsigned raw, unsigned buttons);
  Datagram transmit();
 private:
  struct Impl;
  std::unique_ptr<Impl> p_;
};
class Vehicle {
 public:
  explicit Vehicle(Journal& journal);
  ~Vehicle();
  void nc(bool low, unsigned generation);
  bool poll_nc(unsigned now);
  void sample_imu(unsigned now);
  void rx(const Datagram& data, unsigned rx_ms);
  VehicleAudit cycle(unsigned now);
  void apply(unsigned now);
  Datagram transmit();
 private:
  struct Impl;
  std::unique_ptr<Impl> p_;
};
}
