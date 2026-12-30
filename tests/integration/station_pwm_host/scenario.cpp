#include "host.hpp"
#include "safety/safety.hpp"
#include <algorithm>
#include <cstring>
#include <deque>
#include <map>

namespace {
using namespace host;
using ServoKind = ServoEvent::Kind;

std::size_t invocations(const Journal& journal) {
  return std::count_if(journal.servo_events.begin(), journal.servo_events.end(),
      [](const ServoEvent& e) { return e.kind == ServoKind::Invocation; });
}

void check_servo_event(const ServoEvent& e, ServoKind kind, const RunEvent& run, unsigned at, unsigned width) {
  assert(e.kind == kind && e.run.tuple.valid && e.run.tuple.station_nonce == run.tuple.station_nonce &&
      e.run.tuple.car_epoch == run.tuple.car_epoch && e.run.seq == run.seq && e.run.rx_ms == run.rx_ms &&
      e.run.decision_ms == run.decision_ms && e.run.nc_generation == run.nc_generation && e.run.steering == run.steering);
  assert(e.published_ms == run.decision_ms && e.at_ms == at && e.width_us == width);
}

struct Rig {
  Journal journal;
  Station station;
  Vehicle vehicle{journal};
  std::deque<Datagram> to_station;
  rc::wire::Codec codec;
  std::map<unsigned, RadioType> s_history, v_history;
  std::vector<RadioType> opening;
  StationAudit station_result{};
  VehicleAudit vehicle_result{};
  std::optional<Command> last_station_command;
  SessionIdentity tuple{};
  unsigned arm{}, run{}, ordinary{}, telemetries{}, pwm_reports{}, sent_arm_seq{}, sensor_ms{10000};

  bool nc_at(unsigned ms, bool low, unsigned generation) {
    vehicle.nc(low, generation);
    bool closed = vehicle.poll_nc(ms);
    std::printf("V NC ms=%u low=%d generation=%u qualified=%d\n", ms, low, generation, closed);
    return closed;
  }
  void audit(const Datagram& d, bool from_station, unsigned now) {
    auto decoded = codec.decode_radio(bytes(d), from_station ? Direction::StationToCar : Direction::CarToStation);
    assert(decoded.value);
    const auto& h = decoded.value->header;
    if (opening.size() < 4) opening.push_back(h.type);
    if (h.type == RadioType::Offer) tuple = {true,h.station_nonce,h.car_epoch};
    if (h.type != RadioType::Hello)
      assert(tuple.valid && h.station_nonce == tuple.station_nonce && h.car_epoch == tuple.car_epoch);
    const char* type = h.type == RadioType::Hello ? "HELLO" : h.type == RadioType::Offer ? "OFFER" :
        h.type == RadioType::Confirm ? "CONFIRM" : h.type == RadioType::Telemetry ? "TELEMETRY" : "COMMAND";
    std::printf("%c TX ms=%u %s tuple=%llu/%llu seq=%u ack=%s%u", from_station?'S':'V', now, type,
        static_cast<unsigned long long>(h.station_nonce), static_cast<unsigned long long>(h.car_epoch),
        h.seq, h.ack_valid?"":"absent/", h.ack_seq);
    if (auto* c = std::get_if<Command>(&decoded.value->payload)) {
      last_station_command = *c;
      std::printf(" flags=%u axes=%d/%u/%u", c->flags, c->steering, c->accelerator, c->brake);
      assert(h.ack_valid && v_history.at(h.ack_seq) == RadioType::Telemetry);
      if (c->flags == kCommandArm) { ++arm; sent_arm_seq=h.seq; }
      else if (c->flags == kCommandRun) ++run;
      else { assert(c->flags == 0); ++ordinary; }
    }
    if (auto* t = std::get_if<Telemetry>(&decoded.value->payload)) {
      std::printf(" state=%u faults=%u validity=%u cap=%u pwm=%u/%u", unsigned(t->state), t->fault_mask,
          t->validity, t->local_accel_cap_pct, t->steering_pwm_us, t->esc_pwm_us);
      assert(h.ack_valid && !(t->validity & 8) && t->esc_pwm_us == 0xffff);
      if (++telemetries == 1) {
        assert(h.seq == 1 && h.ack_seq == 1 && s_history.at(1) == RadioType::Confirm);
        assert(t->state == State::Disarmed && t->validity == 0x61 && t->fault_mask == 0);
      } else assert(s_history.at(h.ack_seq) == RadioType::Command);
      if (t->validity & 4) {
        ++pwm_reports;
        assert(!journal.delivered.empty());
        const auto& applied = journal.delivered.back();
        assert(applied.run.seq == h.ack_seq && t->steering_pwm_us == applied.width_us && applied.applied_ms < now);
        assert(!journal.servo_events.empty());
        check_servo_event(journal.servo_events.back(), ServoKind::Accepted, applied.run, applied.applied_ms, applied.width_us);
      } else assert(t->steering_pwm_us == 0xffff);
    }
    (from_station ? s_history : v_history).emplace(h.seq, h.type);
    std::puts("");
  }
  void step(unsigned s_ms, unsigned raw = kHidCenter, unsigned buttons = 0, bool deliver = true) {
    const unsigned v_rx = 16000 + s_ms;
    // At adjacent millisecond probes the prior V commit and the next V RX
    // share a timestamp, in this order; an ACK never precedes its telemetry.
    const unsigned v_decision = v_rx + 1;
    // Sensor cadence is independent of packet processing and the station's HID clock.
    for (; sensor_ms <= v_decision; sensor_ms += 5) vehicle.sample_imu(sensor_ms);
    if (deliver && !to_station.empty()) {
      station.rx(std::move(to_station.front()), s_ms-1);
      to_station.pop_front();
    }
    station_result = station.cycle(s_ms, raw, buttons);
    last_station_command.reset();
    if (auto d = station.transmit(); !d.empty()) {
      audit(d, true, s_ms);
      vehicle.rx(d, v_rx);
    }
    vehicle_result = vehicle.cycle(v_decision);
    if (auto d = vehicle.transmit(); !d.empty()) {
      audit(d, false, v_decision);
      to_station.push_back(std::move(d));
    }
    vehicle.apply(v_decision+1);
  }
  void telemetry_only(unsigned now) {
    vehicle.cycle(now);
    if (auto d = vehicle.transmit(); !d.empty()) audit(d, false, now);
  }
  void verify_dialogue() const {
    const std::vector<RadioType> expected{RadioType::Hello, RadioType::Offer, RadioType::Confirm, RadioType::Telemetry};
    assert(opening == expected && telemetries > 1 && ordinary > 1);
  }
};

void boot_smoke() {
  Rig rig;
  assert(rig.journal.servo_events.empty());
  assert(!rig.nc_at(9900, false, 0));
  assert(!rig.nc_at(9901, true, 1));
  assert(!rig.nc_at(9930, true, 1));
  assert(rig.nc_at(9931, true, 1));
  // A new edge invalidates closure even if the sampled level is still low.
  assert(!rig.nc_at(9932, true, 3));
  assert(!rig.nc_at(9961, true, 3));
  assert(rig.nc_at(9962, true, 3));
  for (unsigned t=1000; t<=2400; t+=20) {
    rig.step(t, t==1100 ? 22000 : kHidCenter, kOptions);
    assert(rig.arm == 0 && rig.run == 0 && rig.journal.admitted.empty() && rig.journal.delivered.empty());
    assert(rig.journal.servo_events.empty());
  }
  rig.verify_dialogue();
  assert(rig.station_result.qualified && rig.station_result.state == State::Disarmed);
  assert(!rig.station_result.admissible && rig.vehicle_result.nc_closed);
  std::printf("P0 held Options: TELEMETRY=%u ordinary=%u ARM=%u RUN=%u servo_calls=%zu; no ESC/FFB route\n",
      rig.telemetries, rig.ordinary, rig.arm, rig.run, invocations(rig.journal));
}

// Oracle from raw coordinates, without using the actual command, curve or output.
std::pair<int, unsigned> expected_servo(unsigned raw) {
  const bool left = raw <= kHidCenter;
  const unsigned displacement = left ? kHidCenter-raw : raw-kHidCenter;
  const unsigned side = left ? kHidCenter-kHidLeft : kHidRight-kHidCenter;
  const int normalized = std::min<std::uint64_t>(1000, (displacement*900000ull)/(side*kRange));
  const std::int64_t n = normalized < 20 ? 0 : (normalized-20)*50/49;
  const auto numerator = (100-kExpo)*n*1000000 + kExpo*n*n*n;
  const int curved = int(numerator/100000000);
  const unsigned width = left ? kServoCenter-(kServoCenter-kServoLeft)*curved/1000 :
      kServoCenter+(kServoRight-kServoCenter)*curved/1000;
  return {left ? curved : -curved, width};
}

void nominal() {
  Rig rig;
  assert(!rig.nc_at(9900, false, 0));
  assert(!rig.nc_at(9901, true, 1));
  assert(rig.nc_at(9931, true, 1));
  const auto silence = [&] {
    assert(rig.run == 0 && rig.journal.admitted.empty() && rig.journal.delivered.empty());
    assert(rig.journal.servo_events.empty());
    assert(rig.pwm_reports == 0);
  };
  for (unsigned t=1000; t<=1080; t+=20) rig.step(t, kHidCenter, kOptions);
  rig.verify_dialogue();
  assert(rig.station_result.qualified);
  rig.step(1100,20250);
  assert(rig.last_station_command && !rig.last_station_command->flags && rig.last_station_command->steering == 744);
  assert(!rig.vehicle_result.neutral_rx_ms);
  rig.step(1120);
  assert(rig.last_station_command && !rig.last_station_command->flags && !rig.last_station_command->steering &&
      !rig.last_station_command->accelerator && !rig.last_station_command->brake);
  assert(rig.vehicle_result.neutral_rx_ms == 0 && !rig.station_result.admissible);
  for (unsigned t=1140; t<=1600; t+=20) rig.step(t);
  rig.step(1619);
  assert(!rig.station_result.admissible && rig.vehicle_result.neutral_rx_ms == 499 && rig.arm == 0);
  rig.step(1620);
  assert(rig.station_result.admissible && rig.vehicle_result.neutral_rx_ms == 500 && rig.arm == 0);
  std::puts("P1 neutral: HID admission 499=no/500=yes; continuous admitted V RX 499/500");
  silence();

  for (unsigned t=1640; t<=2620; t+=20) {
    rig.step(t,kHidCenter,kOptions);
    assert(rig.arm == 0);
    silence();
  }
  rig.step(2639,kHidCenter,kOptions);
  assert(rig.arm == 0 && rig.station_result.state == State::Disarmed);
  rig.step(2640,kHidCenter,kOptions);
  assert(rig.arm == 1 && rig.station_result.state == State::ArmPending);
  std::puts("P1 new Options: 999=no ARM / 1000=one ARM");
  silence();
  // Delay the real ARMED reply by one station cycle. The still-pending
  // station uses fresh HID and its last real telemetry to continue the exchange.
  rig.step(2650,kHidCenter,0,false);
  assert(rig.arm == 1 && rig.station_result.state == State::ArmPending);
  assert(rig.last_station_command && !rig.last_station_command->flags && !rig.last_station_command->steering);
  silence();

  const std::array<unsigned,4> raw{{kHidCenter,20250,kHidCenter,43100}};
  for (unsigned j=0; j<raw.size(); ++j) {
    rig.step(2660+20*j,raw[j]);
    assert(rig.station_result.state == State::Armed && rig.arm == 1 && rig.run == j+1);
    if (j==0) assert(rig.station_result.proof == ArmAckKind::Arm);
    assert(rig.journal.admitted.size() == j+1);
    const auto& admitted = rig.journal.admitted.back();
    assert(admitted.steering == expected_servo(raw[j]).first);
    assert(admitted.rx_ms < admitted.decision_ms && admitted.seq > rig.sent_arm_seq);
  }
  std::printf("P1 sink oracle after admitted RUN: admitted=%zu expected_deliveries=%zu actual_deliveries=%zu; no ESC/FFB route\n",
      rig.journal.admitted.size(), raw.size(), rig.journal.delivered.size());
  assert(rig.journal.delivered.size() == raw.size() && "RUN admitted; expected four servo deliveries");
  assert(rig.journal.servo_events.size() == 3*raw.size() && invocations(rig.journal) == raw.size());
  for (unsigned j=0; j<raw.size(); ++j) {
    const auto& actual = rig.journal.delivered[j];
    const auto& admitted = rig.journal.admitted[j];
    assert(actual.run.seq == admitted.seq && actual.run.rx_ms == admitted.rx_ms &&
        actual.run.decision_ms == admitted.decision_ms && actual.run.nc_generation == admitted.nc_generation &&
        actual.run.tuple.station_nonce == admitted.tuple.station_nonce && actual.run.tuple.car_epoch == admitted.tuple.car_epoch);
    assert(actual.published_ms >= admitted.decision_ms && actual.applied_ms > actual.published_ms);
    assert(actual.width_us == expected_servo(raw[j]).second);
    check_servo_event(rig.journal.servo_events[3*j], ServoKind::Request, admitted, actual.published_ms, actual.width_us);
    check_servo_event(rig.journal.servo_events[3*j+1], ServoKind::Invocation, admitted, actual.applied_ms, actual.width_us);
    check_servo_event(rig.journal.servo_events[3*j+2], ServoKind::Accepted, admitted, actual.applied_ms, actual.width_us);
  }
  rig.telemetry_only(rig.journal.admitted.back().decision_ms+2);
  assert(rig.pwm_reports >= 1 && rig.journal.delivered.size() == raw.size());
}

Command reach_arm_pending(Rig& rig) {
  assert(!rig.nc_at(9900, false, 0));
  assert(!rig.nc_at(9901, true, 1));
  assert(rig.nc_at(9931, true, 1));
  for (unsigned t=1000; t<=1080; t+=20) rig.step(t, kHidCenter, kOptions);
  rig.verify_dialogue();
  rig.step(1100, 20250);
  assert(rig.last_station_command && rig.last_station_command->flags == 0 && rig.last_station_command->steering == 744);
  const auto excursion = *rig.last_station_command;
  for (unsigned t=1120; t<=1620; t+=20) rig.step(t);
  for (unsigned t=1640; t<=2640; t+=20) rig.step(t, kHidCenter, kOptions);
  rig.step(2650, kHidCenter, 0, false);
  assert(rig.station_result.state == State::ArmPending && rig.arm == 1 && rig.run == 0);
  assert(rig.journal.admitted.empty() && rig.journal.delivered.empty());
  assert(rig.journal.servo_events.empty());
  return excursion;
}

struct DiagnosticPeer {
  host::Transport tx{8000};
  rc::radio::Session session{rc::radio::Role::Station, tx};
  Datagram hello(unsigned now) {
    assert(session.begin(now));
    session.tick(now);
    assert(tx.commit());
    return tx.take();
  }
  Datagram confirm(const Datagram& offer, unsigned now) {
    session.receive_at(bytes(offer), now-1, now);
    assert(tx.commit());
    return tx.take();
  }
};

RadioFrame frame(const Rig& rig, const Datagram& d, RadioType type, Direction direction) {
  const auto decoded = rig.codec.decode_radio(bytes(d), direction);
  assert(decoded.value && decoded.value->header.type == type);
  return *decoded.value;
}

bool fault(const Telemetry& t, Fault f) { return (t.fault_mask & rc::safety::bit(f)) != 0; }

void overflow_veto() {
  Rig rig;
  reach_arm_pending(rig);
  rig.step(2660);
  assert(rig.run == 1 && rig.journal.admitted.size() == 1 && rig.journal.delivered.size() == 1);

  constexpr unsigned now = 18681;
  for (; rig.sensor_ms<=now; rig.sensor_ms+=5) rig.vehicle.sample_imu(rig.sensor_ms);
  const auto previous_tx = frame(rig, rig.to_station.back(), RadioType::Telemetry, Direction::CarToStation).header;
  rig.station.rx(std::move(rig.to_station.front()), 2679);
  assert(rig.station.cycle(2680, 20250, 0).state == State::Armed);
  const auto run = rig.station.transmit();
  const auto h = frame(rig, run, RadioType::Command, Direction::StationToCar).header;
  rig.vehicle.rx(run, now-1);
  rig.vehicle.cycle(now);
  assert(rig.journal.admitted.size() == 2 && rig.journal.admitted.back().seq == h.seq);

  // Fill all six slots after commit and before apply. A valid HELLO in the
  // last slot would expose a failure to purge even after rejecting old RUNs.
  DiagnosticPeer peer;
  const auto hello = peer.hello(3000);
  for (unsigned n=0; n<5; ++n) rig.vehicle.rx(run, now+1);
  rig.vehicle.rx(hello, now+1);
  rig.vehicle.rx(run, now+1);
  rig.vehicle.apply(now+1);
  assert(rig.journal.delivered.size() == 1);

  const auto committed = frame(rig, rig.vehicle.transmit(), RadioType::Telemetry, Direction::CarToStation);
  const auto& t = std::get<Telemetry>(committed.payload);
  assert(committed.header.station_nonce == h.station_nonce && committed.header.car_epoch == h.car_epoch &&
      committed.header.seq == previous_tx.seq+1 && committed.header.ack_valid && committed.header.ack_seq == h.seq);
  assert(t.state == State::Armed && t.fault_mask == 0 && t.validity == 0x61 && t.steering_pwm_us == 0xffff &&
      t.esc_pwm_us == 0xffff);
  std::printf("R1 overflow retained committed TELEMETRY seq=%u ack=%u\n", committed.header.seq, committed.header.ack_seq);

  for (unsigned n=2; n<=8; ++n) {
    rig.vehicle.cycle(now+n);
    rig.vehicle.apply(now+n);
    assert(rig.vehicle.transmit().empty() && rig.journal.admitted.size() == 2 && rig.journal.delivered.size() == 1);
  }
  // Refresh only the real sensor so this RED is independent of diagnostic
  // access under a persistent fault. The queue is empty before the retry.
  for (; rig.sensor_ms<=now+9; rig.sensor_ms+=5) rig.vehicle.sample_imu(rig.sensor_ms);
  rig.vehicle.rx(hello, now+8);
  rig.vehicle.cycle(now+9);
  const auto offer = rig.vehicle.transmit();
  const auto fresh = frame(rig, offer, RadioType::Offer, Direction::CarToStation).header;
  assert(fresh.station_nonce != h.station_nonce && fresh.car_epoch != h.car_epoch);
  rig.vehicle.rx(peer.confirm(offer, 3002), now+10);
  rig.vehicle.cycle(now+11);
  const auto reply = frame(rig, rig.vehicle.transmit(), RadioType::Telemetry, Direction::CarToStation);
  assert(reply.header.station_nonce == fresh.station_nonce && reply.header.car_epoch == fresh.car_epoch &&
      reply.header.seq == 1 && reply.header.ack_valid && reply.header.ack_seq == 1);
  const auto& diag = std::get<Telemetry>(reply.payload);
  std::printf("R1 overflow diagnostic: failsafe=%d internal=%d session_lost=%d\n",
      diag.state == State::Failsafe, fault(diag, Fault::InternalFault), fault(diag, Fault::SessionLost));
  assert(diag.state == State::Failsafe && diag.validity == 0x61);
  assert(fault(diag, Fault::InternalFault) && "overflow must reach car_step before queue purge");
  assert(rig.journal.overflow_vetoes.size() == 1);
  const auto& veto = rig.journal.overflow_vetoes.front();
  assert(veto.run.seq == h.seq && veto.run.tuple.station_nonce == h.station_nonce &&
      veto.run.tuple.car_epoch == h.car_epoch && veto.run.rx_ms == now-1 && veto.applied_ms == now+1);
  assert(invocations(rig.journal) == 1 && rig.journal.servo_events.size() == 4);
  check_servo_event(rig.journal.servo_events.back(), ServoKind::Request, rig.journal.admitted.back(), now,
      expected_servo(20250).second);
}

void diagnostic_fault() {
  Rig rig;
  const auto excursion = reach_arm_pending(rig);
  rig.step(2660);
  assert(rig.journal.admitted.size() == 1 && rig.journal.delivered.size() == 1);
  DiagnosticPeer peer;
  unsigned s_ms = 3000, v_ms = 18676; // last real IMU sample at 18660
  const auto events_before_fault = rig.journal.servo_events.size();
  auto exchange = [&](const Datagram& d) {
    rig.vehicle.rx(d, v_ms-1);
    const auto audit = rig.vehicle.cycle(v_ms);
    rig.vehicle.apply(v_ms+1);
    assert(!audit.neutral_rx_ms && rig.journal.admitted.size() == 1 && rig.journal.delivered.size() == 1);
    assert(rig.journal.servo_events.size() == events_before_fault);
    v_ms += 3;
    s_ms += 3;
    return rig.vehicle.transmit();
  };
  // No more sample_imu calls. First detection must purge, not negotiate.
  assert(exchange(peer.hello(s_ms)).empty());
  assert(rig.vehicle.cycle(v_ms).nc_closed && rig.vehicle.transmit().empty());
  auto observe = [&](const Datagram& d, const RadioHeader& tx, unsigned seq) {
    const auto reply = frame(rig, d, RadioType::Telemetry, Direction::CarToStation);
    assert(reply.header.station_nonce == tx.station_nonce && reply.header.car_epoch == tx.car_epoch &&
        reply.header.seq == seq && reply.header.ack_valid && reply.header.ack_seq == tx.seq);
    const auto& t = std::get<Telemetry>(reply.payload);
    assert(t.state == State::Failsafe && fault(t, Fault::ImuInvalid) && t.validity == 0x40 &&
        t.imu_age_ms == 0xffff && t.steering_pwm_us == 0xffff && t.esc_pwm_us == 0xffff);
    peer.session.receive_at(bytes(d), s_ms-1, s_ms);
    const auto link = peer.session.observation(s_ms);
    assert(link.session.valid && link.remote_state_valid && link.remote_state == State::Failsafe &&
        !link.arm_confirmation.valid && link.ack_health.valid);
    return t;
  };
  auto open = [&] {
    const auto hello = peer.hello(s_ms);
    const auto h = frame(rig, hello, RadioType::Hello, Direction::StationToCar).header;
    const auto offer = exchange(hello);
    std::printf("R1 persistent IMU: HELLO nonce=%llu OFFER bytes=%zu\n",
        static_cast<unsigned long long>(h.station_nonce), offer.size());
    assert(!offer.empty() && "known IMU fault must permit a new diagnostic OFFER");
    const auto o = frame(rig, offer, RadioType::Offer, Direction::CarToStation).header;
    assert(o.station_nonce == h.station_nonce && o.station_nonce != rig.tuple.station_nonce && o.car_epoch != rig.tuple.car_epoch);
    const auto confirm = peer.confirm(offer, s_ms);
    const auto c = frame(rig, confirm, RadioType::Confirm, Direction::StationToCar).header;
    return observe(exchange(confirm), c, 1);
  };
  auto command = [&](const Command& c) {
    assert(peer.session.send_command(c, s_ms, 0) && peer.tx.commit());
    return peer.tx.take();
  };
  auto non_run = [&](const Command& c, unsigned seq) {
    const auto d = command(c);
    const auto h = frame(rig, d, RadioType::Command, Direction::StationToCar).header;
    assert(h.seq == seq && h.ack_valid && h.ack_seq == seq-1);
    const auto t = observe(exchange(d), h, seq);
    std::printf("R1 diagnostic COMMAND seq=%u flags=%u axes=%d/%u/%u fault=%u dwell=absent\n",
        seq, c.flags, c.steering, c.accelerator, c.brake, t.fault_mask);
  };
  assert(!fault(open(), Fault::StopNc));
  // Give real Session commands over 500 ms of neutral RX under the fault:
  // no dwell is credited and no recovery is attempted.
  for (unsigned seq=2; seq<=8; ++seq) {
    non_run({}, seq);
    s_ms += 87;
    v_ms += 87;
  }
  non_run(excursion, 9); // exact non-neutral sample from the real station route

  // Even with the sampled level closed, each new generation wins. Repeat
  // while StopNc is still active, so the remembered bit cannot mask a front.
  for (unsigned gen : {3u, 5u}) {
    const auto stale = command({});
    rig.vehicle.nc(true, gen);
    rig.vehicle.rx(stale, v_ms-1);
    assert(exchange(peer.hello(s_ms)).empty());
    assert(rig.vehicle.cycle(v_ms).nc_closed == false && rig.vehicle.transmit().empty());
    assert(fault(open(), Fault::StopNc));
  }

  const auto stale = command({});
  for (unsigned n=0; n<6; ++n) rig.vehicle.rx(stale, v_ms-1);
  assert(exchange(peer.hello(s_ms)).empty()); // seventh RX overflows the real queue
  rig.vehicle.cycle(v_ms);
  assert(rig.vehicle.transmit().empty());
  const auto both = open();
  assert(fault(both, Fault::StopNc) && fault(both, Fault::InternalFault));

  for (const auto flag : {kCommandRun, kCommandArm}) {
    Command refused{};
    refused.flags = flag;
    const auto d = command(refused);
    assert(exchange(d).empty() && exchange(d).empty());
    assert(fault(open(), Fault::InternalFault));
  }
}

void sink_result() {
  Rig rig;
  reach_arm_pending(rig);
  rig.journal.servo_accepts = false;
  assert(rig.journal.servo_online); // qualify the lane normally, then refuse at the actual sink
  rig.step(2660);
  assert(rig.station_result.proof == ArmAckKind::Arm && rig.run == 1 && rig.journal.admitted.size() == 1);
  assert(rig.journal.delivered.empty() && rig.pwm_reports == 0);
  rig.telemetry_only(18663);
  assert(rig.journal.delivered.empty() && rig.pwm_reports == 0);
  std::printf("R1 sink journal: admissions=%zu invocations=%zu events=%zu deliveries=%zu pwm_reports=%u\n",
      rig.journal.admitted.size(), invocations(rig.journal), rig.journal.servo_events.size(),
      rig.journal.delivered.size(), rig.pwm_reports);
  assert(invocations(rig.journal) == 1 && "actual sink invocation is missing from the journal");
  assert(rig.journal.servo_events.size() == 3);
  const auto& run = rig.journal.admitted.front();
  const auto width = expected_servo(kHidCenter).second;
  check_servo_event(rig.journal.servo_events[0], ServoKind::Request, run, 18661, width);
  check_servo_event(rig.journal.servo_events[1], ServoKind::Invocation, run, 18662, width);
  check_servo_event(rig.journal.servo_events[2], ServoKind::Refused, run, 18662, width);
}

constexpr unsigned kPs = 1u << 24;

void active_stop() {
  Rig rig;
  assert(!rig.nc_at(9901, true, 1) && rig.nc_at(9931, true, 1));
  for (unsigned t = 1000; t <= 1060; t += 20) rig.step(t);
  assert(rig.station_result.qualified && rig.station_result.state == State::Disarmed);
  assert(rig.telemetries == 2 && rig.ordinary == 1 && rig.arm == 0 && rig.run == 0);
  assert(rig.to_station.size() == 1);
  const auto latest = frame(rig, rig.to_station.front(), RadioType::Telemetry, Direction::CarToStation).header;
  assert(latest.seq == 2 && latest.ack_valid && latest.ack_seq == 2);
  rig.station.rx(std::move(rig.to_station.front()), 1079);
  const auto stopped = rig.station.cycle(1080, kHidCenter, kPs);
  assert(stopped.qualified && stopped.state == State::Failsafe);
  const auto tx = frame(rig, rig.station.transmit(), RadioType::Command, Direction::StationToCar);
  const auto stop = std::get<Command>(tx.payload);
  const auto& h = tx.header;
  assert(h.station_nonce == latest.station_nonce && h.car_epoch == latest.car_epoch &&
      h.seq == 3 && h.ack_valid && h.ack_seq == latest.seq);
  assert(stop.flags == kCommandStop && !stop.steering && !stop.accelerator && !stop.brake);
  assert(rig.station.transmit().empty());
  // Drop the actual datagram: no ACK to S. Even a fresh second PS edge before
  // the old link TTL must not have a usable tuple on which to send again.
  for (unsigned t : {1100u, 1120u, 1140u}) {
    const auto s = rig.station.cycle(t, kHidCenter, t == 1140 ? kPs : 0);
    assert(s.qualified && s.state == State::Failsafe && rig.station.transmit().empty());
  }
  assert(rig.journal.admitted.empty() && rig.journal.delivered.empty() && rig.journal.servo_events.empty());
  std::printf("R2 active tuple=%llu/%llu COMMAND STOP seq=%u ack=%u: one committed, dropped, no reply or retry before TTL; admissions=%zu invocations=%zu\n",
      static_cast<unsigned long long>(h.station_nonce), static_cast<unsigned long long>(h.car_epoch),
      h.seq, h.ack_seq, rig.journal.admitted.size(), invocations(rig.journal));
}

void confirm_stop() {
  active_stop();
  Rig rig;
  auto& s = rig.station;
  auto& v = rig.vehicle;
  v.nc(true, 1);
  assert(!v.poll_nc(9901) && v.poll_nc(9931));
  const auto sample_until = [&](unsigned now) {
    for (; rig.sensor_ms <= now; rig.sensor_ms += 5) v.sample_imu(rig.sensor_ms);
  };
  s.cycle(1000, kHidCenter, 0);
  assert(s.transmit().empty());
  sample_until(17001);
  v.cycle(17001);
  assert(v.transmit().empty());
  const auto before = s.cycle(1020, kHidCenter, 0);
  assert(before.qualified && before.state == State::Disarmed);
  const auto hello = s.transmit();
  const auto h = frame(rig, hello, RadioType::Hello, Direction::StationToCar).header;
  sample_until(17021);
  v.rx(hello, 17020);
  v.cycle(17021);
  const auto offer = v.transmit();
  const auto o = frame(rig, offer, RadioType::Offer, Direction::CarToStation).header;
  assert(o.station_nonce == h.station_nonce && o.car_epoch);

  // Same cycle: dequeue the real OFFER and sample the qualified G29 PS report.
  s.rx(offer, 1039);
  const auto stopped = s.cycle(1040, kHidCenter, kPs);
  assert(stopped.qualified && stopped.state == State::Failsafe && rig.journal.servo_events.empty());
  const auto tx = s.transmit();
  sample_until(17041);
  if (!tx.empty()) {
    const auto c = frame(rig, tx, RadioType::Confirm, Direction::StationToCar).header;
    assert(c.station_nonce == o.station_nonce && c.car_epoch == o.car_epoch && c.seq == 1);
    v.rx(tx, 17040);
  }
  v.cycle(17041);
  const auto reply = v.transmit();
  v.apply(17042);
  assert(rig.journal.admitted.empty() && rig.journal.delivered.empty() && rig.journal.servo_events.empty());
  if (!tx.empty()) {
    const auto t = frame(rig, reply, RadioType::Telemetry, Direction::CarToStation);
    assert(t.header.station_nonce == o.station_nonce && t.header.car_epoch == o.car_epoch &&
        t.header.seq == 1 && t.header.ack_valid && t.header.ack_seq == 1);
    const auto payload = std::get<Telemetry>(t.payload);
    assert(payload.state == State::Disarmed && payload.steering_pwm_us == 0xffff && payload.esc_pwm_us == 0xffff);
    std::printf("R2 veto S=1040 FAILSAFE: committed CONFIRM(1) tuple=%llu/%llu; V=17041 TELEMETRY(1,ACK=1) DISARMED; admissions=%zu invocations=%zu\n",
        static_cast<unsigned long long>(o.station_nonce), static_cast<unsigned long long>(o.car_epoch),
        rig.journal.admitted.size(), invocations(rig.journal));
  } else {
    assert(reply.empty());
    std::printf("R2 veto S=1040 FAILSAFE: S TX=%zu bytes; V=17041 TX=%zu bytes, no confirmation or opening; admissions=%zu invocations=%zu\n",
        tx.size(), reply.size(), rig.journal.admitted.size(), invocations(rig.journal));
  }
  assert(tx.empty() && "local STOP must veto all station egress in the OFFER cycle");
}
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 2) return 2;
  if (std::strcmp(argv[1], "p0") == 0) boot_smoke();
  else if (std::strcmp(argv[1], "p1") == 0) nominal();
  else if (std::strcmp(argv[1], "overflow_veto") == 0) overflow_veto();
  else if (std::strcmp(argv[1], "diagnostic_fault") == 0) diagnostic_fault();
  else if (std::strcmp(argv[1], "sink_result") == 0) sink_result();
  else if (std::strcmp(argv[1], "confirm_stop") == 0) confirm_stop();
  else return 2;
}
