#include "host.hpp"
#include "settings/codecs.hpp"
#include "proto_station.cpp" // single TU; app_main and the FFB writer are not called

namespace {
using namespace host;
constexpr auto kBoot = 211ull, kCyd = 313ull;
struct Cyd {
  rc::wire::Codec codec;
  std::optional<UartFrame> pending{UartFrame{{UartType::Hello, 0, kCyd, 0}, {}}};
  unsigned render{};
};
Cyd* uart{};
}

int uart_read_bytes(int port, std::uint8_t* dst, size_t capacity, int) {
  assert(port == UART_NUM_1 && uart);
  if (!uart->pending) return 0;
  const auto& f = *uart->pending;
  const auto n = uart->codec.encode_uart(f, Direction::CydToStation, {dst, capacity});
  assert(n.value);
  if (const auto* u = std::get_if<UiStatus>(&f.payload))
    std::printf("CYD UI_STATUS S.ms=%u seq=%u rendered=%u counter=%u\n",
        sim::ms, f.header.seq, u->rendered_snapshot_seq, u->render_counter);
  uart->pending.reset();
  return int(*n.value);
}

int uart_write_bytes(int port, const std::uint8_t* src, size_t n) {
  assert(port == UART_NUM_1 && uart && n && src[n-1] == 0);
  const auto f = uart->codec.decode_uart({src, n-1}, Direction::StationToCyd);
  assert(f.value);
  if (std::get_if<Snapshot>(&f.value->payload)) {
    const auto& h = f.value->header;
    assert(h.station_boot == kBoot && h.cyd_epoch == kCyd && !uart->pending);
    // The synthetic display renders only a decoded snapshot that crossed UART.
    std::printf("CYD SNAPSHOT rendered S.ms=%u tuple=211/313 seq=%u\n", sim::ms, h.seq);
    ++uart->render;
    uart->pending = UartFrame{{UartType::UiStatus, h.station_boot, kCyd, uart->render},
                              UiStatus{h.seq, uart->render, 0, 1}};
  }
  return int(n);
}

namespace host {
namespace {
StationApp station_app() {
  ParamStore provisioned;
  provisioned.calibrate({kHidLeft, kHidRight, kHidCenter, kRest, kFull});
  // Set fixture parameters through their ordinary validators, then restore bytes.
  for (const auto& setting : std::array<std::pair<ParamId, int>, 3>{{
      {ParamId::WheelRangeDeg, (int(kRange)-270)/30},
      {ParamId::SteeringExpoPct, (int(kExpo)-35)/5},
      {ParamId::AccelLimitPct, (int(kStationCap)-20)/5}}}) {
    if (!setting.second) continue;
    assert(provisioned.begin_edit(setting.first));
    assert(provisioned.adjust_candidate(setting.second));
    assert(provisioned.commit_edit());
  }
  StationApp app(kBoot, 0);
  assert(app.restore(provisioned.record()));
  app.proto_enabled(true);
  app.prototype_steering(true); // host record/identity only, no physical qualification
  assert(app.params().get(ParamId::WheelRangeDeg) == kRange);
  assert(app.params().get(ParamId::SteeringExpoPct) == kExpo);
  assert(app.params().get(ParamId::AccelLimitPct) == kStationCap);
  assert(app.params().calibration().center == kHidCenter);
  return app;
}

UsbRuntimeSnapshot hid_report(unsigned time, unsigned raw, unsigned buttons, unsigned sequence) {
  UsbRuntimeSnapshot u{};
  u.state = UsbHostState::NativeReady;
  u.device = {0x046d, 0xc24f, 0x6401, true, 0x81, 1, 16, 64};
  u.interface_claimed = u.last_report_valid = u.hid_batch_valid = true;
  u.usb_epoch = u.stop_epoch = 7;
  u.stop_sequence = 1; // synthetic completed USB STOP at the transport boundary
  u.report_seq = sequence;
  u.last_report_ms = time;
  rc::usb::Transport::HidEvent e{};
  e.epoch = u.usb_epoch;
  e.size = 12;
  e.timestamp_ms = time;
  const auto word = (buttons << 4) | 8;
  for (unsigned i = 0; i != 4; ++i) e.data[i] = std::uint8_t(word >> (8*i));
  e.data[4] = std::uint8_t(raw);
  e.data[5] = std::uint8_t(raw >> 8);
  std::copy(kRest.begin(), kRest.end(), e.data.begin()+6);
  u.hid_batch.push_back(e);
  u.last_report_bytes.assign(e.data.begin(), e.data.begin()+e.size);
  return u;
}

std::optional<Command> diagnostic_command(const Frame& f, const UsbRuntimeSnapshot& u, const StationApp& app) {
  if (!f.wheel.valid || !f.stop_verified || f.transport_fault || !linked(f) ||
      !imu_ok(f) || !rc::safety::fresh(f.ui, f.now, 1000, true) || f.lost || f.calibration)
    return {};
  auto w = f.wheel;
  if (rc::safety::neutral(w) && !f.batch_neutral) {
    // sample already validated the entire lot; resample single reports, latest first.
    for (auto i = u.hid_batch.rbegin(); i != u.hid_batch.rend(); ++i) {
      auto single = u;
      single.hid_batch.clear();
      single.last_report_bytes.assign(i->data.begin(), i->data.begin()+i->size);
      single.last_report_ms = i->timestamp_ms;
      Frame candidate{};
      candidate.now = f.now;
      sample(candidate, single, app);
      if (candidate.wheel.valid && !rc::safety::neutral(candidate.wheel)) { w = candidate.wheel; break; }
    }
    if (rc::safety::neutral(w)) return {};
  }
  const auto& t = *f.link.telemetry;
  const int cap = f.configured && (t.validity & 64) ? std::min<int>(f.panel.accel_limit_pct, t.local_accel_cap_pct) : 0;
  const int a = w.accelerator_permille * cap / 100;
  if (w.accelerator_permille && !a) return {};
  return Command{w.steering_permille, std::uint16_t(a), w.brake_permille, 0};
}
}

struct Station::Impl {
  host::Transport tx{2000};
  rc::radio::Session session{rc::radio::Role::Station, tx};
  StationApp app = station_app();
  Panel panel{kBoot};
  Control control;
  Ffb ffb; // Only the read-only stop/transport predicates are used.
  Cyd cyd;
  Datagram incoming;
  unsigned rx_ms{}, sequence{}, previous_ms{};
  bool started{}, nc_veto{};
};
Station::Station() : p_(std::make_unique<Impl>()) {}
Station::~Station() = default;
void Station::rx(Datagram d, unsigned ms) {
  assert(p_->incoming.empty());
  p_->incoming = std::move(d);
  p_->rx_ms = ms;
}
Datagram Station::transmit() { return p_->tx.take(); }

StationAudit Station::cycle(unsigned now, unsigned raw, unsigned buttons) {
  auto& s = *p_;
  assert(now && (!s.sequence || now > s.previous_ms));
  const auto u = hid_report(now, raw, buttons, ++s.sequence);
  s.session.input_epoch_changed(u.usb_epoch);
  s.session.tick(now);
  if (!s.incoming.empty()) {
    s.session.receive_at(bytes(s.incoming), s.rx_ms, now);
    s.incoming.clear();
  }
  Frame f{};
  f.now = sim::ms = now;
  const auto observation = s.session.observation(now);
  f.link = observation;
  if (linked(f)) s.nc_veto = (observation.remote_fault & bit(Fault::StopNc)) != 0;
  if (s.nc_veto) f.link.remote_fault |= bit(Fault::StopNc);
  f.lost = s.session.take_stop() || (s.previous_ms && now-s.previous_ms >= 100);
  s.previous_ms = now;
  uart = &s.cyd;
  if (s.panel.read(s.app, now)) f.lost = true;
  f.ui = s.panel.display.health;
  s.app.lock_controls(driving(s.control.state()) || (linked(f) && driving(f.link.remote_state)));
  s.app.vehicle_visible(linked(f));
  f.configured = !s.app.params().is_dirty() && s.app.params().calibration().valid();
  f.stop_verified = s.ffb.ready(u);
  f.transport_fault = s.ffb.fault(u);
  sample(f, u, s.app);
  s.app.step(now, u);
  const auto& q = s.app.qualification();
  f.wheel.valid = f.wheel.valid && q.report_fresh && q.pedals_qualified && q.buttons_qualified &&
      q.usb_native_ready && q.steering_qualified;
  f.controls_qualified = f.wheel.valid && f.configured && f.stop_verified;
  f.held = s.app.held_this_step();
  f.observed |= s.app.observed_this_step();
  f.pressed = s.app.pressed_this_step();
  f.released = s.app.released_this_step();
  const bool ambiguous = (f.released & f.held & options) != 0;
  if (ambiguous) f.released &= ~options; // level stays high, but no admissible front
  f.button_block = ambiguous || !s.app.last_decoded().valid || s.app.last_decoded().dpad_nibble != 8;
  f.panel = s.app.build_snapshot(now);
  f.calibration = s.app.imu_visible() || s.app.waiting_stop() || s.app.ui_mode() == 2;
  const auto out = s.control.step(f);
  assert(!out.authorized && !out.safety.ffb_allowed && !out.model.allowed);
  assert(out.safety.operating_mode == OperatingMode::Normal);
  std::printf("S HID ms=%u epoch=%u report=%u raw=%u buttons=%x qualified=%d neutral=%d admissible=%d state=%u reason=%u proof=%u\n",
      now, u.usb_epoch, u.report_seq, raw, buttons, f.wheel.valid, rc::safety::neutral(f.wheel) && f.batch_neutral,
      out.admissible, unsigned(out.safety.state), unsigned(out.safety.reason), unsigned(observation.arm_confirmation.ack_kind));
  if (out.invalidate) {
    // A fresh revocation wins over provisional egress, not over bytes already committed.
    s.tx.abort();
    if (f.link.session.valid && (out.command.flags == kCommandStop || out.command.flags == kCommandDisarm) &&
        s.session.send_command(out.command, now, u.usb_epoch)) {
      if (!s.tx.commit()) s.tx.abort();
    }
    s.session.invalidate();
  } else if (s.tx.reserved()) assert(s.tx.commit()); // CONFIRM, from receive_at
  else if (!s.started && f.controls_qualified && rc::safety::fresh(f.ui, now, 1000, true)) {
    assert(s.session.begin(now));
    s.session.tick(now);
    assert(s.tx.commit());
    s.started = true;
  } else if (f.link.session.valid) {
    std::optional<Command> command;
    if (out.command.flags) command = out.command;
    else if ((out.safety.state == State::Disarmed && f.link.remote_state == State::Disarmed) ||
             out.safety.state == State::ArmPending) command = diagnostic_command(f, u, s.app);
    if (command) {
      assert(s.session.send_command(*command, now, u.usb_epoch));
      assert(s.tx.commit());
    }
  }
  s.panel.send(s.app, project(f, out, {}, std::nullopt), now);
  uart = nullptr;
  return {f.wheel.valid, out.admissible, out.safety.state, observation.arm_confirmation.ack_kind};
}
}
