#pragma once

#include "contracts/types.hpp"
#include "cyd_ui/render.hpp"
#include "wire/codec.hpp"

#include <cstdint>
#include <optional>

namespace rc::cyd_app {

inline constexpr std::uint32_t kSnapshotTimeoutMs = 500;
inline constexpr std::uint32_t kHoldTimeoutMs = 180; // 3 trames manquées à 20 Hz
inline constexpr std::uint32_t kDiagTimeoutMs = 500;
inline constexpr std::uint32_t kCydFirmwareVersion = contracts::kCydHoldVersion;

class UartLink {
public:
  explicit UartLink(std::uint64_t cyd_epoch);

  void feed_byte(std::uint8_t byte, std::uint32_t now_ms);
  bool epoch_expired(std::uint32_t now_ms) const;
  bool should_send_hello(std::uint32_t now_ms);
  std::optional<std::size_t> encode_hello(contracts::MutableBytes out);
  std::optional<std::size_t> encode_ui_status(std::uint32_t render_counter,
                                              bool render_ok,
                                              contracts::MutableBytes out);

  bool has_fresh_snapshot(std::uint32_t now_ms) const;
  bool has_fresh_diag(std::uint32_t now_ms) const;
  cyd_ui::SnapshotView view(std::uint32_t now_ms) const;

  std::uint64_t cyd_epoch() const { return cyd_epoch_; }
  std::uint64_t station_boot() const { return station_boot_; }
  std::uint32_t snapshot_seq() const { return snapshot_seq_; }

private:
  std::uint64_t cyd_epoch_{1};
  std::uint64_t station_boot_{};
  std::uint32_t snapshot_seq_{};
  std::uint32_t diag_seq_{};
  std::uint32_t last_snapshot_ms_{};
  std::uint32_t last_diag_ms_{};
  std::uint32_t last_hello_ms_{};
  std::uint32_t first_hello_ms_{};
  std::uint32_t rx_seq_{}, status_seq_{};
  bool hello_sent_{};
  bool seen_snapshot_{};
  bool seen_diag_{};
  contracts::Snapshot snapshot_{};
  contracts::Diag diag_{};
  wire::Codec codec_{};
  wire::UartReceiver rx_{};
};

} // namespace rc::cyd_app
