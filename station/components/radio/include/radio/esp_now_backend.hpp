#pragma once
#include "radio/session.hpp"
#include "radio/pairing.hpp"
// L'API C IDF emploie des tableaux flexibles ; exception bornée aux headers tiers.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include "esp_now.h"
#pragma GCC diagnostic pop

namespace rc::radio {
// Instance à vie de boot en RAM interne, propriétaire exclusif ESP-NOW/WIFI_STA.
// La composition initialise Wi-Fi STA et son canal fixe avant start_local().
class EspNowBackend final : public Backend {
 public:
  static EspNowBackend* start_local(const LocalPairing&);
  bool encrypted_peer_ready() const override;
  bool fresh_nonce(std::uint64_t&) override;
  bool try_send(Bytes) override;
  // Use the returned time for observation and scheduling after poll(). A
  // callback may have arrived after the caller first sampled esp_timer.
  std::uint32_t poll(Session&, std::uint32_t now_ms);
  bool tx_available() const {
    return ready_.load(std::memory_order_acquire) &&
      !in_flight_.load(std::memory_order_acquire) &&
      !failed_.load(std::memory_order_acquire);
  }
#ifdef RC_ISOLATED_IMU_BENCH
  // Only present in the exclusive bench image; no Session consumes this queue.
  std::optional<Packet> bench_receive() { return ingress_.pop(); }
  bool bench_loss() { return ingress_.take_loss(); }
#endif
  std::uint32_t rx_rejected() const { return ingress_.rejected(); }
  std::uint32_t rx_dropped() const { return ingress_.dropped(); }
  std::uint32_t tx_failed() const { return tx_failed_.load(std::memory_order_relaxed); }
 private:
  explicit EspNowBackend(Mac peer) : peer_(peer), ingress_(peer) {}
  static void on_receive(const esp_now_recv_info_t*, const std::uint8_t*, int);
  static void on_sent(const std::uint8_t*, esp_now_send_status_t);
  Mac peer_{}, local_mac_{}; std::uint8_t channel_{};
  Ingress ingress_; std::atomic<bool> ready_{}, in_flight_{}, failed_{};
  std::atomic<std::uint32_t> tx_failed_{};
};
} // namespace rc::radio
