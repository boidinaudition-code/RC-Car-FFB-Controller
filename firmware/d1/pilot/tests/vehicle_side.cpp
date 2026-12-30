#include "host.hpp"
#include "d1_link.hpp"
#include "proto_car.hpp"
#include "proto_imu_session.hpp"
#include "../../../firmware/d1/pilot/include/steering.hpp"

namespace host {
namespace {
using namespace rc;
constexpr d1::Mac kPeer{2, 0, 0, 0, 0, 9}; // queue filter fixture, not a radio address in use
constexpr Fingerprint kHardware{{0xc3, 0x7d, 0x42}};

template <class Record>
Record read_fixture(CalibrationKind kind, Record fixture, const CalibrationContext& context) {
  // Model the record boundary as bytes, not a validity or qualification bit.
  const settings::CalibrationV1 codec;
  std::array<std::uint8_t, 128> record{};
  const auto n = codec.encode_calibration({kind, 1, fixture}, context, {record.data(), record.size()});
  assert(n.value);
  const auto read = codec.decode_calibration({record.data(), *n.value}, kind, context);
  assert(read.value && read.value->revision == 1);
  return std::get<Record>(read.value->payload);
}

struct Dwell {
  SessionIdentity tuple{};
  unsigned seq{}, first{}, last{};
  bool continues(const RunEvent& p) const {
    return safety::same_session(tuple, p.tuple) && p.seq == seq+1 && p.rx_ms-last < radio::kCommandTimeoutMs;
  }
  void admit(const RunEvent& p) {
    if (!continues(p)) first = p.rx_ms;
    tuple = p.tuple;
    seq = p.seq;
    last = p.rx_ms;
  }
};

struct Kind3Fixture {
  std::array<std::uint8_t, 128> record{};
  std::size_t size{};
  VehicleCalibrationV1 calibration{};

  explicit Kind3Fixture(const CalibrationContext& context) {
    const VehicleCalibrationV1 fixture{kHardware,kServoLeft,kServoCenter,kServoRight,1507,1799,0xffff,
                                       BrakeMode::NeutralOnly,kVehicleCap,50};
    const settings::CalibrationV1 codec;
    const auto n = codec.encode_calibration({CalibrationKind::Vehicle, 1, fixture}, context, {record.data(), record.size()});
    assert(n.value);
    size = *n.value;
    const auto decoded = codec.decode_calibration(bytes(), CalibrationKind::Vehicle, context);
    assert(decoded.value && decoded.value->revision == 1);
    calibration = std::get<VehicleCalibrationV1>(decoded.value->payload);
  }
  Bytes bytes() const { return {record.data(), size}; }
};

RunEvent event(const pilot::Run& r) {
  return {r.tuple, r.seq, r.rx_ms, r.decision_ms, r.nc_generation, r.steering};
}
}

struct Vehicle::Impl {
  explicit Impl(Journal& output) : journal(output) {
    assert(valid_vehicle);
    const ImuCalibrationV1 fixture{kHardware, *context.attested_transform};
    assert(pipeline.calibration(read_fixture(CalibrationKind::Imu, fixture, context), context));
  }
  Journal& journal;
  Transport tx{4100};
  radio::Session session{radio::Role::Car, tx};
  d1::RxQueue queue;
  // Harnais mono-propriétaire : métadonnées des entrées effectivement gardées
  // par RxQueue, abandonnées avec sa purge (y compris overflow).
  std::array<unsigned, d1::RxQueue::capacity> rx_generation{};
  unsigned rx_head{}, rx_tail{};
  d1::StopLatch stop_latch;
  bool low{}, initialized{}, nc_edge_pending{};
  unsigned edges{}, previous_edges{}, imu_seq{};
  std::uint64_t acquired_us{};
  const CalibrationContext context = car::imu_context(kHardware, "+Y-X+Z");
  const Kind3Fixture kind3{context};
  // Attestation distincte réservée au dispositif Linux, jamais compilée sur cible.
  const Kind3Fixture approved_kind3{context};
  pilot::Authority steering{kind3.bytes(), context, {approved_kind3.bytes(), true}};
  const bool valid_vehicle = steering.calibrated();
  imu::Pipeline pipeline;
  safety::CarState state{};
  safety::CarOutput result{};
  Dwell dwell{};
  bool feedback_pending{};

  car::ImuFrame imu_frame(unsigned now) {
    return {imu::diagnostic(pipeline, std::uint64_t(now)*1000, 0).wire_values, acquired_us};
  }
  bool imu_healthy(unsigned now) {
    Telemetry scratch{};
    return imu_frame(now).fill(scratch, std::uint64_t(now)*1000);
  }
  bool lane_healthy() const { return valid_vehicle && journal.servo_online; }
  bool nc_closed(unsigned now) { return stop_latch.poll(low && !nc_edge_pending, edges, now); }
  pilot::Inputs steering_inputs(unsigned now) {
    return {now, edges, low, nc_closed(now), nc_edge_pending || edges != previous_edges, queue.failed(),
            initialized, imu_healthy(now), lane_healthy(), valid_vehicle};
  }
  safety::CarInput facts(unsigned now, const radio::Observation& l) {
    safety::CarInput i{};
    i.now_ms = now;
    i.initialized = initialized;
    i.nc_clear = nc_closed(now);
    i.pwm_healthy = lane_healthy();
    i.imu_healthy = imu_healthy(now);
    i.config_valid = valid_vehicle;
    i.local_cap_pct = kind3.calibration.local_cap_pct;
    if (queue.failed()) i.local_fault |= safety::bit(Fault::InternalFault);
    if (nc_edge_pending || edges != previous_edges) i.local_fault |= safety::bit(Fault::StopNc);
    // CONFIRM's initial window is owned by Session, not a COMMAND health sample.
    if (l.command_health.valid) {
      i.session = l.session;
      i.command_health = l.command_health;
    }
    return i;
  }
  void revoke(unsigned now) {
    steering.revoke(session.observation(now).session);
    session.invalidate();
    session.take_stop();
    tx.abort();
    dwell = {};
    feedback_pending = false;
    state.core.neutral_tracking = false;
    // Let car_step see the real queue failure before purge resets its latch.
    result = safety::car_step(state, facts(now, session.observation(now)));
    previous_edges = edges;
    nc_edge_pending = false;
    queue.clear();
    rx_head = rx_tail = 0;
  }
  bool preflight(unsigned now) {
    session.tick(now);
    const bool lost = session.take_stop();
    const bool overflow = queue.failed(), nc_edge = nc_edge_pending || edges != previous_edges;
    const auto i = facts(now, session.observation(now));
    state.core.neutral_tracking = false; // no credit from cached last_command
    result = safety::car_step(state, i);
    // car_step revokes on first detection. A persistent local fault still
    // goes to car_step, but permits diagnostics in FAILSAFE. Queue failure
    // and NC generation changes are events, even if the fault bit is known.
    const bool servo_ok = steering.monitor(session, result, steering_inputs(now));
    if (lost || result.invalidate_session || overflow || nc_edge || !servo_ok) {
      std::printf("V abort ms=%u fault=%u lost=%d overflow=%d nc_edge=%d\n",
          now, result.safety.fault_mask, lost, overflow, nc_edge);
      revoke(now);
      return false;
    }
    return true;
  }
  void telemetry(unsigned now) {
    Telemetry t{};
    t.state = result.safety.state;
    t.fault_mask = result.safety.fault_mask;
    t.firmware_version = 0x00010000u;
    if (valid_vehicle) { t.validity |= 64; t.local_accel_cap_pct = kind3.calibration.local_cap_pct; }
    imu_frame(now).fill(t, std::uint64_t(now)*1000);
    if (const auto feedback = steering.feedback(session, result, steering_inputs(now))) {
      t.validity |= 4;
      t.steering_pwm_us = feedback->width_us;
    }
    session.set_local_telemetry(t);
    session.set_outputs_safe(t.state == State::Disarmed || t.state == State::Failsafe);
  }
};

Vehicle::Vehicle(Journal& journal) : p_(std::make_unique<Impl>(journal)) {}
Vehicle::~Vehicle() = default;
void Vehicle::nc(bool low, unsigned generation) {
  auto& v = *p_;
  if (v.initialized && (v.low != low || v.edges != generation)) v.nc_edge_pending = true;
  v.low = low;
  v.edges = generation;
}
bool Vehicle::poll_nc(unsigned now) { return p_->nc_closed(now); }
void Vehicle::sample_imu(unsigned now) {
  auto& v = *p_;
  const auto tm = std::uint64_t(now)*1000;
  assert(tm > v.acquired_us);
  const imu::RawSample raw{{0,0,imu::kGravity},{0,0,0},tm,++v.imu_seq,true,true,true};
  if (!v.pipeline.attitude_initialized()) v.pipeline.initialize_flat(raw);
  else v.pipeline.process(raw);
  v.acquired_us = tm;
}
void Vehicle::rx(const Datagram& d, unsigned rx_ms) {
  auto& v = *p_;
  if (d.empty() || d.size() > d1::Buffer{}.size()) return;
  v.queue.push(kPeer, kPeer.data(), d.data(), d.size(), rx_ms);
  if (!v.queue.failed()) {
    v.rx_generation[v.rx_head] = v.edges;
    v.rx_head = (v.rx_head + 1) % d1::RxQueue::capacity;
  }
}
Datagram Vehicle::transmit() { return p_->tx.take(); }

VehicleAudit Vehicle::cycle(unsigned now) {
  auto& v = *p_;
  const auto audit = [&]() -> VehicleAudit {
    return {v.stop_latch.closed(), v.dwell.tuple.valid ? std::optional<unsigned>(v.dwell.last-v.dwell.first) : std::nullopt};
  };
  if (!v.initialized) {
    if (!poll_nc(now) || !v.imu_healthy(now) || !v.lane_healthy()) return audit();
    v.previous_edges = v.edges;
    v.initialized = true;
    std::printf("V boot ready ms=%u sensor_seq=%u kind3=validated\n", now, v.imu_seq);
  }
  if (!v.preflight(now)) return audit();
  v.telemetry(now); // HELLO and CONFIRM may reserve a reply directly in receive_at.
  d1::Packet p;
  bool admitted = false;
  bool respond = false;
  // Exactly one RX per cycle; other packets retain their original queue times.
  if (v.queue.pop(p)) {
    if (!v.preflight(now)) return audit();
    const auto generation_at_rx = v.rx_generation[v.rx_tail];
    v.rx_tail = (v.rx_tail + 1) % d1::RxQueue::capacity;
    if (generation_at_rx != v.edges) { v.revoke(now); return audit(); }
    const auto previous = v.session.observation(now);
    const auto cmd = v.steering.receive(v.session, {p.bytes.data(), p.size}, p.ms, v.steering_inputs(now));
    const bool stop = v.session.take_received_stop(), disarm = v.session.take_disarm();
    const bool lost = v.session.take_stop();
    const auto l = v.session.observation(now);
    const auto status = v.session.status(now);
    if (stop || disarm) {
      auto i = v.facts(now, previous);
      // Session accepted a real, new STOP/DISARM in its old tuple and consumed it.
      if (stop) i.local_fault |= safety::bit(Fault::StopGt);
      i.command_received = i.command_accepted = true;
      i.received_ms = p.ms;
      i.command.flags = stop ? kCommandStop : kCommandDisarm;
      v.result = safety::car_step(v.state, i);
      v.revoke(now);
      return audit();
    }
    if (lost || (previous.session.valid && !l.session.valid)) {
      v.revoke(now);
      return audit();
    }
    if (cmd) {
      auto i = v.facts(now, l);
      const RunEvent e{l.session, status.rx_seq, p.ms, now, generation_at_rx, cmd->steering};
      const auto before = v.state.core.state;
      const bool neutral = car::is_zero(*cmd);
      const bool arm = cmd->flags == kCommandArm, run = cmd->flags == kCommandRun;
      const bool healthy = i.nc_clear && i.pwm_healthy && i.imu_healthy && i.config_valid && !i.local_fault;
      const bool prefix = healthy && v.dwell.continues(e);
      const bool complete = prefix && ((arm && before == State::Disarmed && v.dwell.last-v.dwell.first >= 500) ||
          (neutral && before == State::Failsafe && e.rx_ms-v.dwell.first >= 500));
      v.state.core.neutral_tracking = complete;
      if (complete) v.state.core.neutral_since_ms = v.dwell.first;
      v.result = v.steering.decide(v.session, v.state, i, v.steering_inputs(now));
      const bool arm_ok = before == State::Disarmed && v.result.safety.state == State::Armed && v.result.awaiting_run;
      const bool run_ok = run && v.steering.has_admission() && !v.result.invalidate_session;
      const bool refused = v.result.invalidate_session || (arm && !arm_ok) || (run && !run_ok);
      std::printf("V COMMAND tuple=%llu/%llu seq=%u rx=%u decision=%u ack=%u flags=%u nc_generation=%u disposition=%s fault=%u\n",
          static_cast<unsigned long long>(l.session.station_nonce), static_cast<unsigned long long>(l.session.car_epoch),
          e.seq, p.ms, now, status.ack_seq.value_or(0), cmd->flags, e.nc_generation,
          refused ? "refused" : run_ok ? "run-admitted" : arm_ok ? "arm-admitted" : "diagnostic", v.result.safety.fault_mask);
      if (refused) { v.revoke(now); return audit(); }
      if (neutral && healthy) {
        v.dwell.admit(e);
        std::printf("V neutral RX dwell=%u seq=%u\n", v.dwell.last-v.dwell.first, e.seq);
      } else v.dwell = {};
      if (run_ok) {
        admitted = true;
        v.feedback_pending = false;
      }
      respond = true;
    }
  }
  if (!v.preflight(now)) return audit();
  if (respond || v.feedback_pending) {
    v.telemetry(now);
    if (!v.session.send_telemetry(now)) { v.revoke(now); return audit(); }
  }
  if (v.tx.reserved()) {
    std::printf("V egress reserved ms=%u\n", now);
    // All operations and fixture injections are serialized on this host owner.
    if (!v.preflight(now)) return audit();
    if (!v.tx.commit()) { v.revoke(now); return audit(); }
    v.feedback_pending = false;
    std::printf("V egress committed ms=%u\n", now);
  }
  if (admitted) {
    // Nothing crosses the application boundary until this cycle has committed.
    const auto q = v.steering.publish(v.session, v.result, v.steering_inputs(now));
    if (!q) { v.revoke(now); return audit(); }
    const auto r = event(q->run);
    v.journal.admitted.push_back(r);
    v.journal.record_servo({ServoEvent::Kind::Request, r, q->published_ms, now, q->width_us});
  }
  return audit();
}

void Vehicle::apply(unsigned now) {
  auto& v = *p_;
  const auto pending = v.steering.pending();
  // Le harnais sérialise la prise des faits et l'invocation effective.
  const auto applied = v.steering.apply(v.session, v.result, [&] { return v.steering_inputs(now); },
      [&](const pilot::Delivery& q) {
        const auto run = event(q.run);
        const bool ok = v.journal.write_servo({run, q.published_ms, now, q.width_us}).has_value();
        v.journal.record_servo({ok ? ServoEvent::Kind::Accepted : ServoEvent::Kind::Refused,
            run, q.published_ms, now, q.width_us});
        return ok;
      });
  if (applied == pilot::Apply::Veto && pending) {
    const bool overflow = v.queue.failed();
    if (overflow) v.journal.overflow_vetoes.push_back({event(pending->run), now});
    std::printf("V servo inhibited seq=%u apply=%u overflow=%d\n", pending->run.seq, now, overflow);
  }
  if (applied == pilot::Apply::Veto || applied == pilot::Apply::Refused) v.revoke(now);
  else if (applied == pilot::Apply::Delivered) v.feedback_pending = true;
}
}
