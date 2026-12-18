#include "uart_link.hpp"

namespace rc::cyd_app {

using namespace contracts;

UartLink::UartLink(std::uint64_t cyd_epoch)
    : cyd_epoch_(cyd_epoch ? cyd_epoch : 1) {}

void UartLink::feed_byte(std::uint8_t byte, std::uint32_t now_ms) {
  const auto decoded = rx_.feed(byte, Direction::StationToCyd);
  if (!decoded || !decoded->value) return;

  const auto& frame = *decoded->value;
  const auto& h = frame.header;
  if (h.cyd_epoch != cyd_epoch_ || h.station_boot == 0) return;

  if (h.type == UartType::Snapshot) {
    const auto* snap = std::get_if<Snapshot>(&frame.payload);
    if (!snap) return;
    if (seen_snapshot_ && h.station_boot == station_boot_ &&
        !sequence_newer(h.seq, snapshot_seq_)) {
      return;
    }
    if (h.station_boot != station_boot_) {
      // Redemarrage station : reinitialiser l'etat correle.
      seen_diag_ = false;
      diag_seq_ = 0;
    }
    station_boot_ = h.station_boot;
    snapshot_seq_ = h.seq;
    snapshot_ = *snap;
    last_snapshot_ms_ = now_ms;
    seen_snapshot_ = true;
  } else if (h.type == UartType::Diag) {
    const auto* d = std::get_if<Diag>(&frame.payload);
    if (!d || !seen_snapshot_ || h.station_boot != station_boot_) return;
    if (seen_diag_ && !sequence_newer(h.seq, diag_seq_)) return;
    diag_seq_ = h.seq;
    diag_ = *d;
    last_diag_ms_ = now_ms;
    seen_diag_ = true;
  }
}

bool UartLink::should_send_hello(std::uint32_t now_ms) {
  if (!hello_sent_ || elapsed_ms(now_ms, last_hello_ms_) >= 200) {
    hello_sent_ = true;
    last_hello_ms_ = now_ms;
    return true;
  }
  return false;
}

std::optional<std::size_t> UartLink::encode_hello(MutableBytes out) {
  const UartFrame hello{{UartType::Hello, 0, cyd_epoch_, 0}, std::monostate{}};
  const auto res = codec_.encode_uart(hello, Direction::CydToStation, out);
  return res.value;
}

std::optional<std::size_t> UartLink::encode_ui_status(
    std::uint32_t render_counter, bool render_ok, MutableBytes out) const {
  if (!seen_snapshot_) return std::nullopt;
  UiStatus status{};
  status.rendered_snapshot_seq = snapshot_seq_;
  status.render_counter = render_counter;
  status.render_fault = render_ok ? 0 : 1;
  status.firmware_version = kCydFirmwareVersion;
  const UartFrame frame{{UartType::UiStatus, station_boot_, cyd_epoch_, snapshot_seq_}, status};
  const auto res = codec_.encode_uart(frame, Direction::CydToStation, out);
  return res.value;
}

bool UartLink::has_fresh_snapshot(std::uint32_t now_ms) const {
  return seen_snapshot_ && elapsed_ms(now_ms, last_snapshot_ms_) < kSnapshotTimeoutMs;
}

bool UartLink::has_fresh_diag(std::uint32_t now_ms) const {
  return has_fresh_snapshot(now_ms) && seen_diag_ &&
         elapsed_ms(now_ms, last_diag_ms_) < kDiagTimeoutMs &&
         diag_.snapshot_seq == snapshot_seq_;
}

cyd_ui::SnapshotView UartLink::view(std::uint32_t now_ms) const {
  cyd_ui::SnapshotView v{};
  v.is_demo = false;
  v.cyd_version = kCydFirmwareVersion;
  if (has_fresh_snapshot(now_ms)) {
    v.snapshot = &snapshot_;
    if (has_fresh_diag(now_ms)) {
      v.diag = &diag_;
    }
  }
  return v;
}

} // namespace rc::cyd_app
