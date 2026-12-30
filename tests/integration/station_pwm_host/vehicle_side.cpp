#include "host.hpp"
#include "d1_link.hpp"
#include "proto_car.hpp"
#include "proto_imu_session.hpp"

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

struct ServoRequest {
  RunEvent run;
  unsigned published_ms{}, width_us{};
};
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
  d1::StopLatch stop_latch;
  bool low{}, initialized{};
  unsigned edges{}, previous_edges{}, imu_seq{};
  std::uint64_t acquired_us{};
  const CalibrationContext context = car::imu_context(kHardware, "+Y-X+Z");
  const VehicleCalibrationV1 calibration = read_fixture(CalibrationKind::Vehicle,
      VehicleCalibrationV1{kHardware,kServoLeft,kServoCenter,kServoRight,1507,1799,0xffff,
                           BrakeMode::NeutralOnly,kVehicleCap,50}, context);
  const bool valid_vehicle = car::valid_vehicle(calibration);
  imu::Pipeline pipeline;
  safety::CarState state{};
  safety::CarOutput result{};
  Dwell dwell{};
  std::optional<ServoRequest> request;
  std::optional<ServoCall> feedback;
  bool feedback_pending{};

  car::ImuFrame imu_frame(unsigned now) {
    return {imu::diagnostic(pipeline, std::uint64_t(now)*1000, 0).wire_values, acquired_us};
  }
  bool imu_healthy(unsigned now) {
    Telemetry scratch{};
    return imu_frame(now).fill(scratch, std::uint64_t(now)*1000);
  }
  bool lane_healthy() const { return valid_vehicle && calibration.pwm_hz == 50 && journal.servo_online; }
  bool servo_guard(const RunEvent& run, unsigned published_ms, unsigned now) {
    const auto l = session.observation(now);
    return initialized && lane_healthy() && result.command.run_allowed && !result.invalidate_session &&
        low && edges == run.nc_generation && stop_latch.poll(low, edges, now) && !queue.failed() &&
        safety::same_session(run.tuple, l.session) && l.command_health.valid &&
        l.command_health.last_valid_ms == run.rx_ms && session.status(now).rx_seq == run.seq &&
        now-run.rx_ms < radio::kCommandTimeoutMs && now-published_ms < 15 && imu_healthy(now);
  }
  safety::CarInput facts(unsigned now, const radio::Observation& l) {
    safety::CarInput i{};
    i.now_ms = now;
    i.initialized = initialized;
    i.nc_clear = stop_latch.poll(low, edges, now);
    i.pwm_healthy = lane_healthy();
    i.imu_healthy = imu_healthy(now);
    i.config_valid = valid_vehicle;
    i.local_cap_pct = calibration.local_cap_pct;
    if (queue.failed()) i.local_fault |= safety::bit(Fault::InternalFault);
    if (edges != previous_edges) i.local_fault |= safety::bit(Fault::StopNc);
    // CONFIRM's initial window is owned by Session, not a COMMAND health sample.
    if (l.command_health.valid) {
      i.session = l.session;
      i.command_health = l.command_health;
    }
    return i;
  }
  void revoke(unsigned now) {
    session.invalidate();
    session.take_stop();
    tx.abort();
    dwell = {};
    request.reset();
    feedback.reset();
    feedback_pending = false;
    state.core.neutral_tracking = false;
    // Let car_step see the real queue failure before purge resets its latch.
    result = safety::car_step(state, facts(now, session.observation(now)));
    previous_edges = edges;
    queue.clear();
  }
  bool preflight(unsigned now) {
    session.tick(now);
    const bool lost = session.take_stop();
    const bool overflow = queue.failed(), nc_edge = edges != previous_edges;
    const auto i = facts(now, session.observation(now));
    state.core.neutral_tracking = false; // no credit from cached last_command
    result = safety::car_step(state, i);
    // car_step revokes on first detection. A persistent local fault still
    // goes to car_step, but permits diagnostics in FAILSAFE. Queue failure
    // and NC generation changes are events, even if the fault bit is known.
    if (lost || result.invalidate_session || overflow || nc_edge) {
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
    if (valid_vehicle) { t.validity |= 64; t.local_accel_cap_pct = calibration.local_cap_pct; }
    imu_frame(now).fill(t, std::uint64_t(now)*1000);
    if (feedback && servo_guard(feedback->run, feedback->published_ms, now)) {
      t.validity |= 4;
      t.steering_pwm_us = feedback->width_us;
    }
    session.set_local_telemetry(t);
    session.set_outputs_safe(t.state == State::Disarmed || t.state == State::Failsafe);
  }
};

Vehicle::Vehicle(Journal& journal) : p_(std::make_unique<Impl>(journal)) {}
Vehicle::~Vehicle() = default;
void Vehicle::nc(bool low, unsigned generation) { p_->low = low; p_->edges = generation; }
bool Vehicle::poll_nc(unsigned now) { return p_->stop_latch.poll(p_->low, p_->edges, now); }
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
  p_->queue.push(kPeer, kPeer.data(), d.data(), d.size(), rx_ms);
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
  std::optional<RunEvent> admitted;
  bool respond = false;
  // Exactly one RX per cycle; other packets retain their original queue times.
  if (v.queue.pop(p)) {
    if (!v.preflight(now)) return audit();
    const auto previous = v.session.observation(now);
    v.session.receive_at({p.bytes.data(), p.size}, p.ms, now);
    const auto cmd = v.session.take_command();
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
      RunEvent e{l.session, status.rx_seq, p.ms, now, v.edges, cmd->steering};
      const bool exact = safety::token_session_valid(i.session) && i.command_health.valid &&
          i.command_health.last_valid_ms == p.ms && now-p.ms < radio::kCommandTimeoutMs;
      if (!exact) { v.revoke(now); return audit(); }
      i.command = *cmd;
      i.received_ms = p.ms;
      i.command_received = i.command_accepted = true;
      const auto before = v.state.core.state;
      const bool neutral = car::is_zero(*cmd);
      const bool arm = cmd->flags == kCommandArm, run = cmd->flags == kCommandRun;
      const bool healthy = i.nc_clear && i.pwm_healthy && i.imu_healthy && i.config_valid && !i.local_fault;
      const bool prefix = healthy && v.dwell.continues(e);
      const bool complete = prefix && ((arm && before == State::Disarmed && v.dwell.last-v.dwell.first >= 500) ||
          (neutral && before == State::Failsafe && e.rx_ms-v.dwell.first >= 500));
      v.state.core.neutral_tracking = complete;
      if (complete) v.state.core.neutral_since_ms = v.dwell.first;
      v.result = safety::car_step(v.state, i);
      const bool arm_ok = before == State::Disarmed && v.result.safety.state == State::Armed && v.result.awaiting_run;
      const bool run_ok = run && v.result.command.run_allowed && !v.result.invalidate_session;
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
        e.steering = v.result.command.steering_permille; // verdict of the call for this exact RUN
        admitted = e;
        v.request.reset();
        v.feedback.reset();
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
    v.journal.admitted.push_back(*admitted);
    // Nothing crosses the application boundary until this cycle has committed.
    if (!v.servo_guard(*admitted, now, now)) { v.revoke(now); return audit(); }
    const int x = admitted->steering;
    const auto& c = v.calibration;
    const unsigned width = car::interpolate(c.servo_center_us,
        x < 0 ? c.servo_right_us : c.servo_left_us, x < 0 ? -x : x);
    v.request = ServoRequest{*admitted, now, width};
    v.journal.record_servo({ServoEvent::Kind::Request, *admitted, now, now, width});
  }
  return audit();
}

void Vehicle::apply(unsigned now) {
  auto& v = *p_;
  const auto pending = std::exchange(v.request, std::nullopt);
  if (!pending) return;
  const auto& q = *pending;
  const auto low = std::min(v.calibration.servo_left_us, v.calibration.servo_right_us);
  const auto high = std::max(v.calibration.servo_left_us, v.calibration.servo_right_us);
  if (q.width_us < low || q.width_us > high || !v.servo_guard(q.run, q.published_ms, now)) {
    const bool overflow = v.queue.failed();
    if (overflow) v.journal.overflow_vetoes.push_back({q.run, now});
    std::printf("V servo inhibited seq=%u apply=%u overflow=%d\n", q.run.seq, now, overflow);
    v.revoke(now);
    return;
  }
  // The simulator serializes all NC, queue and IMU updates with this check
  // and delivery. The journal only records calls; it grants no permission.
  v.feedback = v.journal.write_servo({q.run, q.published_ms, now, q.width_us});
  v.journal.record_servo({v.feedback ? ServoEvent::Kind::Accepted : ServoEvent::Kind::Refused,
      q.run, q.published_ms, now, q.width_us});
  if (!v.feedback) { v.revoke(now); return; }
  v.feedback_pending = true;
}
}
