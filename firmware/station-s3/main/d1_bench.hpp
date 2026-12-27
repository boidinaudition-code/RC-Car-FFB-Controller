#pragma once

#include "radio/session.hpp"

namespace rc::prototype::d1_bench {
using namespace contracts;

// Rebuild from safety events, never from axes or a drive request. DISARM is
// an edge, not the idle state: each urgent message invalidates the session.
constexpr Command command(const SafetyOutput& safety) {
  Command c{};
  if (safety.request_stop) c.flags=kCommandStop;
  else if (safety.request_disarm) c.flags=kCommandDisarm;
  return c;
}

// Last gate before ESP-NOW, including urgent commands and any direct Session
// calls. Reject rather than rewriting bytes already sequenced by the session.
class Backend final : public radio::Backend {
 public:
  explicit Backend(radio::Backend& peer) : peer_(peer) {}
  bool encrypted_peer_ready() const override { return peer_.encrypted_peer_ready(); }
  bool fresh_nonce(std::uint64_t& n) override { return peer_.fresh_nonce(n); }
  bool try_send(Bytes bytes) override {
    if (!encrypted_peer_ready()) return false;
    const auto decoded=codec_.decode_radio(bytes,Direction::StationToCar);
    if (!decoded.value) return false;
    const auto& frame=*decoded.value;
    switch (frame.header.type) {
      case RadioType::Hello:
      case RadioType::Confirm:
        break;
      case RadioType::Command: {
        const auto* c=std::get_if<Command>(&frame.payload);
        if (!c || c->steering || c->accelerator || c->brake ||
            (c->flags!=0 && c->flags!=kCommandStop && c->flags!=kCommandDisarm)) return false;
        break;
      }
      default: return false; // No service traffic, including IMU calibration.
    }
    return peer_.try_send(bytes);
  }
 private:
  radio::Backend& peer_;
  wire::Codec codec_{};
};
} // namespace rc::prototype::d1_bench