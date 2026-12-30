#include "intent_gate.hpp"

#include <cassert>
#include <cstdio>
#include <string_view>

namespace {
using namespace rc;
using namespace rc::pilot;
using prototype::Frame;
using prototype::Output;
using usb::Transport;
using usb::UsbRuntimeSnapshot;

Transport::HidEvent event(unsigned ms, unsigned epoch, unsigned buttons = 0, unsigned pedal = 0) {
  Transport::HidEvent e{};
  e.size = 12;
  e.timestamp_ms = ms;
  e.epoch = epoch;
  const auto word = (buttons << 4) | 8;
  for (unsigned i = 0; i != 4; ++i) e.data[i] = std::uint8_t(word >> (8*i));
  e.data[6] = std::uint8_t(pedal);
  return e;
}
UsbRuntimeSnapshot snapshot(unsigned ms, unsigned seq, unsigned epoch = 7, unsigned buttons = 0) {
  UsbRuntimeSnapshot u{};
  u.state = usb::UsbHostState::NativeReady;
  u.device = {0x046d, 0xc24f, 0x6401, true, 0x81, 1, 16, 64};
  u.interface_claimed = u.last_report_valid = u.hid_batch_valid = true;
  u.usb_epoch = epoch;
  u.report_seq = seq;
  u.last_report_ms = ms;
  u.hid_batch = {event(ms, epoch, buttons)};
  const auto& e = u.hid_batch.back();
  u.last_report_bytes.assign(e.data.begin(), e.data.begin()+e.size);
  return u;
}
WheelInput wheel(const Transport::HidEvent& e) {
  WheelInput w{};
  w.valid = true;
  w.input_epoch = e.epoch;
  w.received_ms = e.timestamp_ms;
  w.accelerator_permille = e.data[6]; // explicit mock of a calibrated axis for pure gate tests
  return w;
}
Frame frame(const UsbRuntimeSnapshot& u, unsigned now) {
  Frame f{};
  f.now = now;
  f.wheel = wheel(event(u.last_report_ms, u.usb_epoch, 0, u.last_report_bytes[6]));
  f.configured = f.controls_qualified = f.stop_verified = true;
  f.ui = {true, true, now, now};
  f.link.session = {true, 31, 71};
  f.link.link_health = f.link.ack_health = {true, true, now, now};
  f.link.remote_state_valid = true;
  f.link.remote_state = State::Disarmed;
  f.link.telemetry = Telemetry{};
  f.link.telemetry->validity = 0x61;
  f.link.telemetry->imu_age_ms = 0;
  f.link.telemetry->local_accel_cap_pct = 13;
  f.panel.accel_limit_pct = 15;
  return f;
}
Output output(State state = State::Disarmed, unsigned flag = 0) {
  Output o{};
  o.safety.state = state;
  o.command.flags = static_cast<std::uint16_t>(flag);
  return o;
}

void cap() {
  auto w = wheel(event(100, 7, 0, 1));
  w.brake_permille = 200;
  assert(!diagnostic_axes(w, 20) && "nonzero accelerator cannot silently quantize to zero even with brake");
  w.accelerator_permille = 600;
  assert(!diagnostic_axes(w, 0));
  assert(!diagnostic_axes(w, 21));
  const auto both = diagnostic_axes(w, 13);
  assert(both && both->accelerator == 78 && both->brake == 200 && !both->flags);
  w.accelerator_permille = 0;
  const auto brake_only = diagnostic_axes(w, 0);
  assert(brake_only && !brake_only->accelerator && brake_only->brake == 200);
  w.brake_permille = 0;
  assert(diagnostic_axes(w, 0) && !diagnostic_axes(w, 0)->accelerator);
}

void hid_loss() {
  HidCursor c;
  auto u = snapshot(100, 1);
  assert(c.inspect(u, 100, true).distinct);
  u.hid_batch.clear();
  assert(c.inspect(u, 199, true).status == HidStatus::Observed);
  assert(c.inspect(u, 200, true).status == HidStatus::Stale);
  u = snapshot(201, 2);
  assert(c.inspect(u, 201, true).status == HidStatus::Observed);
  u = snapshot(301, 3);
  assert(c.inspect(u, 301, true).status == HidStatus::Gap); // late replacement cannot hide the gap
  u = snapshot(302, 4, 8);
  assert(c.inspect(u, 302, true).status == HidStatus::Epoch);
  u = snapshot(303, 5, 8);
  assert(c.inspect(u, 303, true).status == HidStatus::Observed);
  u = snapshot(304, 7, 8);
  assert(c.inspect(u, 304, true).status == HidStatus::Gap);
  u = snapshot(410, 9, 8);
  u.hid_batch.insert(u.hid_batch.begin(), event(310, 8));
  assert(c.inspect(u, 410, true).status == HidStatus::Stale); // newest fresh, oldest exactly 100
  u = snapshot(411, 10, 8);
  u.hid_dropped = 1;
  assert(c.inspect(u, 411, true).status == HidStatus::Overflow);
  u = snapshot(412, 11, 8);
  u.hid_batch[0].size = 11;
  assert(c.inspect(u, 412, true).status == HidStatus::Malformed);
  u = snapshot(413, 12, 8);
  u.last_report_bytes[6] = 100;
  assert(c.inspect(u, 413, true).status == HidStatus::Malformed);
  HidCursor wrap;
  assert(wrap.inspect(snapshot(0xfffffff0u, 0xffffffffu), 0xfffffff0u, true).status == HidStatus::Observed);
  assert(wrap.inspect(snapshot(0, 0), 0, true).status == HidStatus::Observed);
  HidCursor uncounted;
  assert(uncounted.inspect(snapshot(0, 0), 0, false).status == HidStatus::Observed);
  assert(uncounted.inspect(snapshot(10, 42), 10, false).status == HidStatus::Observed);
}

void veto() {
  IntentGate gate(Egress::Simulated);
  HidCursor c;
  auto u = snapshot(100, 1);
  // PS press and release in the lot; Share stays high. The gate must prioritize
  // the actually observed PS even if Control's offered intent were DISARM.
  u = snapshot(100, 2, 7, prototype::share);
  u.hid_batch.insert(u.hid_batch.begin(), event(99, 7, prototype::ps | prototype::share));
  auto f = frame(u, 100);
  gate.restrict_input(f, u, c.inspect(u, 100, true), wheel);
  const auto disarm = output(State::Disarmed, kCommandDisarm);
  auto d = gate.decide(f, disarm, State::Disarmed, false, false);
  assert(d.action == Action::Revoke && d.command && d.command->flags == kCommandStop);
  // Consume the attempt whether the backend commits, refuses, or loses it.
  d = gate.decide(f, disarm, State::Disarmed, false, false);
  assert(d.action == Action::Revoke && !d.command);
  f.link.session = {};
  d = gate.decide(f, disarm, State::Disarmed, true, false);
  assert(d.action == Action::Revoke && !d.command && "veto must abandon provisional CONFIRM");
  IntentGate other(Egress::Simulated);
  f = frame(u, 100);
  f.held = prototype::share;
  d = other.decide(f, disarm, State::Disarmed, false, false);
  assert(d.action == Action::Revoke && d.command && d.command->flags == kCommandStop); // no HID evidence
  auto only_share = snapshot(120, 3, 7, prototype::share);
  f = frame(only_share, 120);
  other.restrict_input(f, only_share, c.inspect(only_share, 120, true), wheel);
  f.link.session.car_epoch++;
  d = other.decide(f, disarm, State::Disarmed, false, false);
  assert(d.action == Action::Revoke && d.command && d.command->flags == kCommandDisarm);
  IntentGate local(Egress::LocalOnly);
  local.restrict_input(f, only_share, {HidStatus::Observed, g29::decode_native_report(
      only_share.last_report_bytes.data(), only_share.last_report_bytes.size()), true}, wheel);
  d = local.decide(f, disarm, State::Disarmed, true, true);
  assert(d.action == Action::Revoke && !d.command);
}

void lot() {
  IntentGate gate(Egress::Simulated);
  HidCursor cursor;
  // A contradictory lot keeps the latest qualified *non-neutral* whole sample.
  auto u = snapshot(100, 3);
  u.hid_batch.insert(u.hid_batch.begin(), event(98, 7, 0, 90));
  u.hid_batch.insert(u.hid_batch.begin()+1, event(99, 7, 0, 50));
  auto f = frame(u, 100);
  gate.restrict_input(f, u, cursor.inspect(u, 100, true), wheel);
  assert(!f.batch_neutral);
  auto d = gate.decide(f, output(), State::Disarmed, false, false);
  assert(d.action == Action::Send && d.command && d.command->accelerator == 6);
  // IMU still looks good; an unrepresentable physical pedal after a real
  // neutral cancels the stream rather than silently extending V's dwell.
  u = snapshot(120, 4);
  f = frame(u, 120);
  gate.restrict_input(f, u, cursor.inspect(u, 120, true), wheel);
  d = gate.decide(f, output(), State::Disarmed, false, false);
  assert(d.command && !d.command->accelerator && !d.command->flags);
  gate.committed(*d.command);
  u = snapshot(140, 6);
  u.hid_batch.insert(u.hid_batch.begin(), event(139, 7, 0, 1));
  f = frame(u, 140);
  gate.restrict_input(f, u, cursor.inspect(u, 140, true), wheel);
  d = gate.decide(f, output(), State::Disarmed, false, false);
  assert(!f.batch_neutral && d.action == Action::Revoke && d.command && d.command->flags == kCommandStop);
  IntentGate pending(Egress::Simulated);
  pending.restrict_input(f, u, {HidStatus::Observed, g29::decode_native_report(
      u.last_report_bytes.data(), u.last_report_bytes.size()), true}, wheel);
  d = pending.decide(f, output(State::Armed, kCommandRun), State::ArmPending, false, false);
  assert(d.action == Action::Revoke && d.command && d.command->flags == kCommandStop);
}

void hold_and_credit() {
  IntentGate gate(Egress::Simulated);
  HidCursor cursor;
  const auto step = [&](UsbRuntimeSnapshot u, unsigned now, unsigned pressed = 0, unsigned released = 0) {
    auto f = frame(u, now);
    f.pressed = pressed;
    f.released = released;
    gate.restrict_input(f, u, cursor.inspect(u, now, true), wheel);
    return f;
  };
  auto f = step(snapshot(100, 1, 7, prototype::options), 100, prototype::options);
  assert(f.button_block && !(f.pressed & prototype::options) && (f.held & prototype::options));
  step(snapshot(120, 2), 120);
  auto contradictory = snapshot(140, 4, 7, prototype::options);
  contradictory.hid_batch.insert(contradictory.hid_batch.begin(), event(139, 7));
  f = step(contradictory, 140, prototype::options, prototype::options);
  assert(f.button_block && !f.batch_neutral && (f.held & prototype::options) &&
      !(f.released & prototype::options) && !(f.pressed & prototype::options));
  auto seq = 5u;
  for (unsigned ms = 150; ms < 649; ms += 20) step(snapshot(ms, seq++), ms);
  auto last = snapshot(649, seq++);
  step(last, 649);
  assert(!gate.neutral_ready());
  last.hid_batch.clear();
  step(last, 650);
  assert(!gate.neutral_ready() && "cached tick cannot credit 500 ms");
  step(snapshot(650, seq++), 650);
  assert(gate.neutral_ready());
  f = step(snapshot(750, seq++), 750);
  assert(!f.wheel.valid && !gate.neutral_ready());
  f = step(snapshot(751, seq++, 7, prototype::options), 751, prototype::options);
  assert(f.button_block && !(f.pressed & prototype::options));
}

enum class AfterHold { Exact, Later, DelayedReport, Expiration, Release, Veto, Motion };

void hold_cache_case(AfterHold next) {
  HidCursor cursor;
  IntentGate gate(Egress::Simulated);
  prototype::Control control;
  unsigned seq = 0;
  const auto step = [&](const UsbRuntimeSnapshot& u, unsigned now, unsigned pressed = 0,
                        bool excursion = false, HidStatus expected = HidStatus::Observed) {
    auto f = frame(u, now);
    f.panel.page = 1;
    f.pressed = pressed;
    if (excursion) { f.wheel.steering_permille = 200; f.offset = 600; }
    const auto hid = cursor.inspect(u, now, true);
    assert(hid.status == expected);
    gate.restrict_input(f, u, hid, wheel);
    const auto before = control.state();
    const auto out = gate.step_control(control, f);
    const auto d = gate.decide(f, out, before, false, false);
    if (d.action == Action::Send) {
      assert(d.command);
      gate.committed(*d.command);
    }
    return std::pair{out, d};
  };
  constexpr auto options = prototype::options;
  assert(step(snapshot(100, ++seq), 100).first.safety.state == State::Disarmed);
  step(snapshot(120, ++seq), 120, 0, true);
  for (unsigned ms = 140; ms < 700; ms += 20) step(snapshot(ms, ++seq), ms);
  assert(gate.neutral_ready());
  assert(step(snapshot(700, ++seq, 7, options), 700, options).first.admissible);
  for (unsigned ms = 720; ms < 1699; ms += 20) {
    const auto r = step(snapshot(ms, ++seq, 7, options), ms);
    assert(r.first.safety.state == State::Disarmed && !r.first.command.flags);
  }
  auto cached = snapshot(1699, ++seq, 7, options);
  const auto assert_neutral = [&](const auto& r) {
    assert(r.first.safety.state == State::Disarmed && control.state() == State::Disarmed &&
           !r.first.safety.request_arm && !r.first.command.flags && !r.first.invalidate &&
           "S-01: no ARM or change of Control state before a distinct timely report");
    assert(r.second.action == Action::Send && r.second.command && !r.second.command->flags &&
           !r.second.command->steering && !r.second.command->accelerator && !r.second.command->brake);
  };
  const auto assert_arm = [&](const auto& r) {
    assert(r.first.safety.state == State::ArmPending && control.state() == State::ArmPending &&
           r.first.safety.request_arm && r.first.command.flags == kCommandArm && !r.first.invalidate);
    assert(r.second.action == Action::Send && r.second.command && r.second.command->flags == kCommandArm);
  };
  assert_neutral(step(cached, 1699)); // actual report at +999 ms
  if (next == AfterHold::Exact) {
    assert_arm(step(snapshot(1700, ++seq, 7, options), 1700));
    return;
  }
  cached.hid_batch.clear();
  assert_neutral(step(cached, 1700)); // fresh cache at +1000 ms: no ARM and no revocation

  if (next == AfterHold::Later || next == AfterHold::DelayedReport) {
    if (next == AfterHold::DelayedReport)
      assert_neutral(step(snapshot(1699, ++seq, 7, options), 1701)); // distinct, but still pre-threshold
    assert_arm(step(snapshot(1702, ++seq, 7, options), 1702));
    const auto pending = step(snapshot(1703, ++seq, 7, options), 1703);
    assert(pending.first.safety.state == State::ArmPending && !pending.first.command.flags &&
           pending.second.action == Action::Send && pending.second.command && !pending.second.command->flags);
  } else if (next == AfterHold::Expiration) {
    assert_neutral(step(cached, 1798)); // age 99 ms, still only a cache
    const auto stale = step(cached, 1799, 0, false, HidStatus::Stale);
    assert(!stale.first.safety.request_arm && stale.second.action == Action::Revoke &&
           stale.second.command && stale.second.command->flags == kCommandStop);
    const auto back = step(snapshot(1800, ++seq, 7, options), 1800);
    assert(!back.first.command.flags && back.second.action == Action::Silent);
  } else if (next == AfterHold::Release) {
    assert_neutral(step(snapshot(1701, ++seq), 1701));
    assert_neutral(step(snapshot(1702, ++seq, 7, options), 1702, options)); // newly timed press
  } else if (next == AfterHold::Veto) {
    const auto vetoed = step(snapshot(1701, ++seq, 7, options | prototype::ps | prototype::share), 1701);
    assert(vetoed.first.safety.state == State::Failsafe && vetoed.first.invalidate &&
           !vetoed.first.safety.request_arm && vetoed.second.action == Action::Revoke &&
           vetoed.second.command && vetoed.second.command->flags == kCommandStop);
  } else {
    const auto moved = step(snapshot(1701, ++seq, 7, options), 1701, 0, true);
    assert(moved.first.safety.state == State::Disarmed && !moved.first.command.flags &&
           moved.second.action == Action::Send && moved.second.command &&
           !moved.second.command->flags && moved.second.command->steering == 200);
    assert_neutral(step(snapshot(1702, ++seq, 7, options), 1702)); // no restart while held
  }
}

void hold_cache() {
  for (auto next : {AfterHold::Exact, AfterHold::Later, AfterHold::DelayedReport, AfterHold::Expiration,
                    AfterHold::Release, AfterHold::Veto, AfterHold::Motion}) hold_cache_case(next);
}

void hold_health(std::string_view mode) {
  HidCursor cursor;
  IntentGate gate(Egress::Simulated);
  prototype::Control control;
  unsigned seq = 0;
  const bool loss = mode == "hold_health_loss";
  const bool frozen_ack = mode == "hold_health_ack";
  const bool stagger = mode == "hold_health_stagger" || mode == "hold_health_cache";
  const auto step = [&](const UsbRuntimeSnapshot& u, unsigned now, unsigned link_ms, unsigned ack_ms,
                        bool press = false, bool excursion = false) {
    auto f = frame(u, now);
    f.panel.page = 1;
    if (press) f.pressed = prototype::options;
    if (excursion) { f.wheel.steering_permille = 200; f.offset = 600; }
    f.link.link_health = {true, true, link_ms, link_ms};
    f.link.ack_health = {true, true, link_ms, ack_ms};
    // Keep the tuple visible even at expiration: exercise Control's genuine
    // historic timeout independently of the Session timer and gate's lost flag.
    assert(prototype::linked(f) == (now - link_ms < 150 && now - ack_ms < 150));
    const auto hid = cursor.inspect(u, now, true);
    assert(hid.status == HidStatus::Observed);
    gate.restrict_input(f, u, hid, wheel);
    const auto before = control.state();
    const auto out = gate.step_control(control, f);
    const auto d = gate.decide(f, out, before, false, false);
    if (d.action == Action::Send) {
      assert(d.command);
      gate.committed(*d.command);
    }
    if (now >= 2639) {
      std::printf("%.*s t=%u HID=%u distinct=%u link=%u ack=%u linked=%u arm=%u invalidate=%u action=%u flags=%d\n",
          int(mode.size()), mode.data(), now, u.last_report_ms, unsigned(hid.distinct), link_ms, ack_ms,
          unsigned(prototype::linked(f)), unsigned(out.safety.request_arm), unsigned(out.invalidate),
          unsigned(d.action), d.command ? int(d.command->flags) : -1);
      std::fflush(stdout);
    }
    return std::pair{out, d};
  };
  const auto assert_neutral = [&](const auto& r) {
    assert(r.first.safety.state == State::Disarmed && control.state() == State::Disarmed &&
           !r.first.safety.request_arm && !r.first.command.flags && !r.first.invalidate &&
           "fresh HID cache must preserve the healthy neutral dialogue");
    assert(r.second.action == Action::Send && r.second.command && !r.second.command->flags &&
           !r.second.command->steering && !r.second.command->accelerator && !r.second.command->brake);
  };
  constexpr auto options = prototype::options;
  assert(step(snapshot(1100, ++seq), 1100, 1099, 1099).first.safety.state == State::Disarmed);
  step(snapshot(1120, ++seq), 1120, 1119, 1119, false, true);
  for (unsigned now = 1140; now < 1640; now += 20) step(snapshot(now, ++seq), now, now-1, now-1);
  assert(step(snapshot(1640, ++seq, 7, options), 1640, 1639, 1639, true).first.admissible);
  for (unsigned now = 1660; now <= 2620; now += 20) {
    const auto link_ms = (stagger || loss) && now > 2580 ? 2579 : now-1;
    const auto ack_ms = frozen_ack && now > 2580 ? 2579 : link_ms;
    assert_neutral(step(snapshot(now, ++seq, 7, options), now, link_ms, ack_ms));
  }
  auto cached = snapshot(2639, ++seq, 7, options);
  const auto link999 = stagger || loss ? 2579u : 2638u;
  assert_neutral(step(cached, 2639, link999, frozen_ack ? 2579u : link999));
  cached.hid_batch.clear();
  for (unsigned now : {2640u, 2660u, 2680u, 2700u, 2720u, 2728u}) {
    const auto link_ms = loss ? 2579u : now-1;
    const auto ack_ms = frozen_ack || loss ? 2579u : now-2; // independent ACK progress
    assert_neutral(step(cached, now, link_ms, ack_ms));
  }
  if (loss || frozen_ack) {
    const auto r = step(cached, 2729, loss ? 2579u : 2728u, 2579);
    assert(!r.first.safety.request_arm && r.first.invalidate && r.second.action == Action::Revoke && !r.second.command);
  } else if (mode == "hold_health_cache") {
    assert_neutral(step(cached, 2730, 2729, 2728));
  } else {
    const auto r = step(snapshot(2730, ++seq, 7, options), 2730, 2729, 2728);
    assert(r.first.safety.request_arm && !r.first.invalidate && control.state() == State::ArmPending &&
           r.second.action == Action::Send && r.second.command && r.second.command->flags == kCommandArm &&
           "distinct HID must complete hold with continuous real Control health");
  }
}

void recovery() {
  IntentGate gate(Egress::Simulated);
  HidCursor cursor;
  unsigned seq = 0;
  auto neutral = [&](unsigned now) {
    auto u = snapshot(now, ++seq);
    auto f = frame(u, now);
    f.link.remote_state = State::Failsafe;
    gate.restrict_input(f, u, cursor.inspect(u, now, true), wheel);
    return f;
  };
  const auto failed = output(State::Failsafe);
  for (unsigned ms = 100; ms < 599; ms += 20) {
    const auto f = neutral(ms);
    assert(gate.decide(f, failed, State::Failsafe, false, false).action == Action::Silent);
  }
  assert(gate.decide(neutral(599), failed, State::Failsafe, false, false).action == Action::Silent);
  auto d = gate.decide(neutral(600), failed, State::Failsafe, false, false);
  assert(d.action == Action::Send && d.command && !d.command->flags && !d.command->accelerator);
  // Still in recovery: even a proposed ARM with a valid-looking remote state
  // cannot use the recovery dwell as its new gesture.
  auto f = neutral(620);
  f.link.remote_state = State::Disarmed;
  d = gate.decide(f, output(State::ArmPending, kCommandArm), State::Disarmed, false, false);
  assert(d.action == Action::Revoke && d.command && d.command->flags == kCommandStop);
  // New tuple and a complete raw press/release/repress, no SDK edges supplied.
  auto u = snapshot(640, seq+3, 7, prototype::options);
  u.hid_batch.insert(u.hid_batch.begin(), event(638, 7, prototype::options));
  u.hid_batch.insert(u.hid_batch.begin()+1, event(639, 7));
  f = frame(u, 640);
  f.link.session.car_epoch++;
  f.pressed = prototype::options;
  gate.restrict_input(f, u, cursor.inspect(u, 640, true), wheel);
  assert(f.button_block && (f.held & prototype::options) && !(f.pressed & prototype::options));
  assert(!gate.neutral_ready());
}
}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string_view test(argv[1]);
  if (test == "cap") cap();
  else if (test == "hid_loss") hid_loss();
  else if (test == "veto") veto();
  else if (test == "lot") lot();
  else if (test == "hold_and_credit") hold_and_credit();
  else if (test == "recovery") recovery();
  else if (test == "hold_cache") hold_cache();
  else if (test == "hold_health_witness" || test == "hold_health_stagger" || test == "hold_health_cache" ||
           test == "hold_health_loss" || test == "hold_health_ack") hold_health(test);
  else return 2;
  std::printf("PASS %s\n", argv[1]);
}
