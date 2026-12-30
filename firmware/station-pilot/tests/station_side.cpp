#include "host.hpp"
#include "settings/codecs.hpp"
#include "proto_station.cpp" // canonical sample, Panel, Ffb predicates; no app_main or writer call
#include "../../../firmware/station-pilot/include/intent_gate.hpp"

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
  // Synthetic record through ordinary validators, exclusively in this Linux TU.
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
  app.prototype_steering(true);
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
}

struct Station::Impl {
  host::Transport tx{2000};
  rc::radio::Session session{rc::radio::Role::Station, tx};
  StationApp app = station_app();
  Panel panel{kBoot};
  Control control;
  Ffb ffb; // Only the read-only stop/transport predicates are used.
  rc::pilot::HidCursor hid_cursor;
  rc::pilot::IntentGate intents{rc::pilot::Egress::Simulated};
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
  const auto hid = s.hid_cursor.inspect(u, now, true);
  s.session.tick(now); // expire previous truth before reading the new RX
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
  f.lost = s.session.take_stop() || (s.previous_ms && now-s.previous_ms >= rc::pilot::kHidMaxAgeMs);
  s.previous_ms = now;
  uart = &s.cyd;
  const auto previous_render = s.panel.display.health;
  if (s.panel.read(s.app, now) || (previous_render.valid && !rc::safety::fresh(previous_render, now, 1000, true)))
    f.lost = true;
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
  f.button_block = !s.app.last_decoded().valid || s.app.last_decoded().dpad_nibble != 8;
  f.panel = s.app.build_snapshot(now);
  f.calibration = s.app.imu_visible() || s.app.waiting_stop() || s.app.ui_mode() == 2;
  s.intents.restrict_input(f, u, hid, [&](const auto& e) {
    // Run the same canonical sample/calibration, and only on a validated lot.
    UsbRuntimeSnapshot single{};
    single.state = u.state;
    single.interface_claimed = single.last_report_valid = single.hid_batch_valid = true;
    single.usb_epoch = e.epoch;
    single.last_report_ms = e.timestamp_ms;
    single.last_report_bytes.assign(e.data.begin(), e.data.begin()+e.size);
    Frame candidate{};
    candidate.now = now;
    sample(candidate, single, s.app);
    return candidate.wheel;
  });
  const auto before = s.control.state();
  const auto out = s.intents.step_control(s.control, f);
  assert(!out.authorized && !out.safety.ffb_allowed && !out.model.allowed);
  assert(out.safety.operating_mode == OperatingMode::Normal);
  const auto d = s.intents.decide(f, out, before, s.tx.reserved(), !s.started);
  const bool admissible = out.admissible && s.intents.neutral_ready();
  std::printf("S HID ms=%u epoch=%u report=%u raw=%u buttons=%x qualified=%d neutral=%d admissible=%d state=%u reason=%u proof=%u egress=%u\n",
      now, u.usb_epoch, u.report_seq, raw, buttons, f.wheel.valid, f.batch_neutral, admissible,
      unsigned(out.safety.state), unsigned(out.safety.reason), unsigned(observation.arm_confirmation.ack_kind), unsigned(d.action));
  const auto revoke = [&] {
    s.tx.abort();
    s.session.invalidate(); // discard provisional history as well as bytes
    s.intents.revoked();
  };
  switch (d.action) {
    case rc::pilot::Action::Revoke:
      s.tx.abort();
      if (d.command && s.session.send_command(*d.command, now, u.usb_epoch)) (void)s.tx.commit();
      revoke();
      break;
    case rc::pilot::Action::PublishReservation:
      if (!s.tx.reserved() && !s.started) {
        s.started = true; // one diagnostic opening attempt; no automatic recovery here
        if (!s.session.begin(now)) { revoke(); break; }
        s.session.tick(now);
      }
      if (!s.tx.commit()) revoke();
      break;
    case rc::pilot::Action::Send:
      assert(d.command);
      if (!s.session.send_command(*d.command, now, u.usb_epoch) || !s.tx.commit()) revoke();
      else s.intents.committed(*d.command);
      break;
    case rc::pilot::Action::Silent:
      // A silent decision never leaves a provisional datagram to another cycle.
      if (s.tx.reserved()) revoke();
      break;
  }
  s.panel.send(s.app, project(f, out, {}, std::nullopt), now);
  uart = nullptr;
  return {f.wheel.valid, admissible, out.safety.state, observation.arm_confirmation.ack_kind};
}
}
