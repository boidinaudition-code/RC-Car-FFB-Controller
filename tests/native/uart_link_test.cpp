#include "uart_link.hpp"
#include "wire/codec.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>

namespace {

using namespace rc::contracts;
using namespace rc::cyd_app;

void feed_frame(UartLink& link, const UartFrame& frame, std::uint32_t now_ms) {
  rc::wire::Codec codec;
  std::array<std::uint8_t, kMaxCobsBytes + 1> buf{};
  const auto res = codec.encode_uart(frame, Direction::StationToCyd, {buf.data(), buf.size()});
  assert(res.value.has_value());
  for (std::size_t i = 0; i < *res.value; ++i) {
    link.feed_byte(buf[i], now_ms);
  }
}

Snapshot make_snapshot(std::uint8_t page = 1) {
  Snapshot s{};
  s.local_state = State::Disarmed;
  s.car_state = State::Unknown;
  s.page = page;
  s.wheel_range_deg = 270;
  return s;
}

void test_freshness_and_comm_loss() {
  UartLink link(0x1111ULL);
  assert(!link.has_fresh_snapshot(100));
  assert(link.view(100).snapshot == nullptr);
  assert(!link.view(100).is_demo);

  Snapshot snap = make_snapshot(1);
  snap.gain_pct = 55;
  feed_frame(link, UartFrame{{UartType::Snapshot, 0xAAAAULL, 0x1111ULL, 1}, snap}, 100);

  assert(link.has_fresh_snapshot(100));
  assert(link.has_fresh_snapshot(599));
  assert(link.view(599).snapshot != nullptr);
  assert(link.view(599).snapshot->gain_pct == 55);

  // Timeout >= 500 ms -> donnees perimees, aucune donnee fictive
  assert(!link.has_fresh_snapshot(600));
  assert(link.view(600).snapshot == nullptr);
  assert(link.view(600).diag == nullptr);
}

void test_station_restart_resets_diag() {
  UartLink link(0x2222ULL);
  Snapshot snap = make_snapshot(4);
  feed_frame(link, UartFrame{{UartType::Snapshot, 0x0001ULL, 0x2222ULL, 10}, snap}, 1000);

  Diag diag{};
  diag.snapshot_seq = 10;
  feed_frame(link, UartFrame{{UartType::Diag, 0x0001ULL, 0x2222ULL, 1}, diag}, 1005);
  assert(link.has_fresh_diag(1010));
  assert(link.view(1010).diag != nullptr);

  // Station redemarre (nouveau station_boot, seq remis a 1)
  snap.page = 1;
  feed_frame(link, UartFrame{{UartType::Snapshot, 0x0002ULL, 0x2222ULL, 1}, snap}, 1100);
  assert(link.station_boot() == 0x0002ULL);
  assert(link.snapshot_seq() == 1);
  assert(!link.has_fresh_diag(1100));
  assert(link.view(1100).diag == nullptr);
}

void test_cyd_restart_epoch_isolation() {
  UartLink link(0x9999ULL);
  Snapshot snap = make_snapshot(1);
  snap.gain_pct = 88;
  // Trame d'un ancien epoch CYD -> ignoree
  feed_frame(link, UartFrame{{UartType::Snapshot, 0x0001ULL, 0x8888ULL, 1}, snap}, 200);
  assert(!link.has_fresh_snapshot(200));
  assert(link.view(200).snapshot == nullptr);
}

void test_ui_status_requires_snapshot() {
  UartLink link(0x3333ULL);
  std::array<std::uint8_t, kMaxCobsBytes + 1> out{};
  assert(!link.encode_ui_status(1, true, {out.data(), out.size()}).has_value());

  Snapshot snap = make_snapshot(1);
  feed_frame(link, UartFrame{{UartType::Snapshot, 0x0001ULL, 0x3333ULL, 7}, snap}, 300);
  assert(link.encode_ui_status(1, true, {out.data(), out.size()}).has_value());
}

} // namespace

int main() {
  test_freshness_and_comm_loss();
  test_station_restart_resets_diag();
  test_cyd_restart_epoch_isolation();
  test_ui_status_requires_snapshot();
  return 0;
}
