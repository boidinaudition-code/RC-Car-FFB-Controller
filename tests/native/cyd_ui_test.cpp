#include "cyd_ui/render.hpp"
#include "wire/codec.hpp"

#include <array>
#include <cassert>
#include <cstring>
#include <vector>

namespace {

using namespace rc::contracts;
using namespace rc::cyd_ui;

struct TestSink {
  int stripes_written{};
  std::vector<int> ys{};
  std::array<Color, kWidth * kHeight> fb{};
};

bool test_write(void* ctx, int y, const Color* pixels, std::size_t count) {
  auto* s = static_cast<TestSink*>(ctx);
  assert(count == static_cast<std::size_t>(kWidth * kStripeRows));
  assert(y >= 0 && y + kStripeRows <= kHeight);
  std::memcpy(&s->fb[static_cast<std::size_t>(y) * kWidth], pixels, count * sizeof(Color));
  s->ys.push_back(y);
  ++s->stripes_written;
  return true;
}

} // namespace

int main() {
  StripeBuffer stripe{};
  StripeHashes hashes{};
  TestSink sink{};
  StripeSink ss{&sink, &test_write, nullptr, nullptr};
  const auto pages = default_pages();

  // 1. Snapshot null -> ecran "Station indisponible"
  {
    SnapshotView v{};
    v.is_demo = false;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, true));
    assert(sink.stripes_written == kStripeCount);
  }

  // 2. Rafraichissement partiel sans changement -> 0 bande ecrite
  {
    Snapshot s{};
    s.local_state = State::Disarmed;
    s.car_state = State::Disarmed;
    s.page = 1;
    s.gain_pct = 75;
    s.flags = 1u << 1; // radio ok
    s.validity = 1u << 0; // car valid

    SnapshotView v{};
    v.snapshot = &s;
    v.is_demo = false;

    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, true));
    assert(sink.stripes_written == kStripeCount);

    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, false));
    assert(sink.stripes_written == 0);

    // Changement mineur (gain) -> rafraichissement partiel (< 30 bandes)
    s.gain_pct = 80;
    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, false));
    assert(sink.stripes_written > 0 && sink.stripes_written < kStripeCount);
  }

  // 3. Toutes les pages (1..5) + assistant IMU (subpage 5) + mode Demo + Failsafe
  for (std::uint8_t p = 1; p <= 5; ++p) {
    Snapshot s{};
    s.local_state = State::Disarmed;
    s.car_state = State::Disarmed;
    s.page = p;
    s.flags = 1u << 1;
    s.validity = (1u << 0) | (1u << 4) | (1u << 5);
    if (p == 2) {
      s.ui_mode = 1;
      s.edit_param = 1;
      s.candidate = 65;
    }
    SnapshotView v{&s, nullptr, std::nullopt, true, 0x01050000u};
    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, true));
    assert(sink.stripes_written == kStripeCount);
  }

  // Assistant IMU
  {
    Snapshot s{};
    s.local_state = State::Disarmed;
    s.page = 5;
    s.subpage = 5;
    s.ui_mode = 2;
    s.calibration_step = 4;
    s.imu_cal_phase = ImuPhase::Capturing;
    s.imu_cal_progress_pct = 60;
    s.imu_cal_faces = 0x07;
    SnapshotView v{&s, nullptr, std::nullopt, false, 0x01050000u};
    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, true));
    assert(sink.stripes_written == kStripeCount);
  }

  // Failsafe prioritaire
  {
    Snapshot s{};
    s.local_state = State::Failsafe;
    s.reason = Reason::Link;
    s.local_fault = static_cast<std::uint32_t>(Fault::TelemetryTimeout);
    SnapshotView v{&s, nullptr, std::nullopt, false, 0x01050000u};
    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, true));
    assert(sink.stripes_written == kStripeCount);
  }

  // Indicateurs de pagination creux 6x6 pour FFB/Systeme en mode Armed
  {
    Snapshot s{};
    s.local_state = State::Armed;
    s.car_state = State::Armed;
    s.page = 1;
    s.validity = (1u << 0);
    s.flags = (1u << 1) | (1u << 5);
    SnapshotView v{&s, nullptr, std::nullopt, false, 0x01050000u};
    sink.stripes_written = 0;
    assert(render_frame_partial(v, pages, stripe, ss, hashes, true));
    // Page 3 (i=2) : x=124, y=226 -> bord kMuted, centre (125, 227) = kBackground
    assert(sink.fb[226 * kWidth + 124] == kMuted);
    assert(sink.fb[227 * kWidth + 125] == kBackground);
  }

  return 0;
}
