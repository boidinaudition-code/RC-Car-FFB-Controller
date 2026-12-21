// Deterministic two-board test. Real packet codecs, sessions, safety state
// machines and PWM guard. No ESP-IDF, radio hardware or real actuators.
#include "proto_control.hpp"
#include "proto_pwm.hpp"
#include <cassert>
#include <vector>

namespace {
using namespace rc;
using namespace rc::contracts;

struct Link final : radio::Backend {
  std::uint64_t next{12};
  std::vector<std::uint8_t> bytes;
  bool encrypted_peer_ready() const override { return true; }
  bool fresh_nonce(std::uint64_t& n) override { n=++next; return true; }
  bool try_send(Bytes b) override {
    assert(bytes.empty());
    bytes.assign(b.data,b.data+b.size);
    return true;
  }
  void deliver(radio::Session& peer, unsigned now) {
    assert(!bytes.empty());
    peer.receive({bytes.data(),bytes.size()},now);
    bytes.clear();
  }
};

struct Rig {
  const VehicleCalibrationV1 config{Fingerprint{{1}},1900,1500,1100,1500,2000,
                                     0xffff,BrakeMode::NeutralOnly,20,50};
  Link down,up;
  radio::Session s{radio::Role::Station,down}, v{radio::Role::Car,up};
  prototype::Control station;
  car::Control vehicle{config};
  car::PulseGuard guard{config};
  prototype::Frame pad{};
  car::Frame car_input{};
  prototype::Output so{};
  car::Output vo{};
  car::Pulses pulses{};
  unsigned now{}, last_tx{}, last_rx{}, divider{};
  bool connected{true};

  explicit Rig(unsigned start=0,bool calibrated=true):now(start),last_tx(now-20),last_rx(now-20) {
    pad.stop_verified=pad.controls_qualified=pad.configured=true;
    pad.panel.page=1;
    pad.panel.accel_limit_pct=10;
    pad.wheel.valid=true;
    pad.wheel.input_epoch=7;
    car_input.initialized=car_input.nc_clear=car_input.pwm_healthy=true;
    car_input.imu_healthy=calibrated;
    update_car();
    pair();
  }
  void pair() {
    connected=true;
    assert(!vo.pwm && !vo.run && !pulses.emit);
    assert(s.begin(now));
    s.tick(now);
    down.deliver(v,++now);
    up.deliver(s,++now);
    down.deliver(v,++now);
    up.deliver(s,++now);
    assert(safety::same_session(s.observation(now).session,v.observation(now).session));
    last_tx=last_rx=now-20;
  }
  void update_car() {
    auto& in=car_input;
    in.now_ms=now;
    in.link=v.observation(now);
    in.command=v.take_command();
    in.stop=v.take_received_stop();
    in.disarm=v.take_disarm();
    (void)v.take_stop();
    vo=vehicle.step(in);
    if (vo.invalidate) v.invalidate();
    auto t=vo.telemetry;
    if (in.imu_healthy) { t.imu_age_ms=4; t.validity|=0x21; }
    v.set_local_telemetry(t);
    v.set_outputs_safe(!vo.pwm && !pulses.emit);
  }
  void tick(unsigned buttons=0) {
    now+=10;
    s.tick(now); v.tick(now);
    pad.link=s.observation(now);
    pad.now=pad.wheel.received_ms=now;
    pad.ui={true,true,now,now};
    pad.pressed=buttons&~pad.held;
    pad.released=pad.held&~buttons;
    pad.held=buttons;
    pad.lost=s.take_stop();
    so=station.step(pad);
    const auto flags=so.command.flags;
    const bool urgent=flags==kCommandStop || flags==kCommandDisarm || flags==kCommandArm;
    if (pad.link.session.valid && (urgent || now-last_tx>=20)) {
      assert(s.send_command(so.command,now,pad.wheel.input_epoch));
      last_tx=now;
      if (connected) down.deliver(v,now);
      else down.bytes.clear();
    }
    if (so.invalidate) s.invalidate();
    update_car();
    if (connected && v.observation(now).session.valid && now-last_rx>=20) {
      assert(v.send_telemetry(now));
      up.deliver(s,now);
      last_rx=now;
    }
    if (++divider%2==0) emit();
  }
  void emit() {
    pulses=guard.apply({now,car_input.link.command_health.last_valid_ms,0,
                        vo.steer_us,vo.esc_us,vo.pwm,vo.center_allowed},now,car_input.nc_clear);
    if (!vo.run && pulses.emit) assert(pulses.esc_us==config.esc_neutral_us);
  }
  void move() {
    pad.offset=600;
    pad.wheel.steering_permille=-30;
    tick();
    pad.offset=0;
    pad.wheel.steering_permille=0;
  }
  void idle(unsigned n,unsigned held=0) {
    for (unsigned i=0;i<n;++i) {
      tick(held);
      assert(!vo.pwm && !vo.run && !so.safety.request_arm && !so.safety.ffb_allowed);
    }
  }
  void arm_and_drive() {
    idle(2);
    move();
    idle(60);
    idle(100,prototype::options);
    tick(prototype::options);
    assert(so.command.flags==kCommandArm && so.safety.state==State::ArmPending);
    assert(vo.pwm && !vo.run && vo.esc_us==config.esc_neutral_us);
    for (int i=0;i<5;++i) tick();
    assert(so.safety.state==State::Armed && vo.run);
    pad.wheel.accelerator_permille=600;
    for (int i=0;i<5;++i) tick();
    emit();
    assert(so.command.flags==kCommandRun && so.command.accelerator==60);
    assert(vo.run && pulses.emit && pulses.esc_us==1530);
  }
};

void loss_and_recovery() {
  Rig r(0xfffff900u);
  r.arm_and_drive();
  const auto old=r.s.observation(r.now).session;
  const unsigned received=r.car_input.link.command_health.last_valid_ms;
  r.connected=false;
  while (r.now-received<110) r.tick();
  assert(r.vo.run && r.now-received==110);
  r.tick();
  r.emit();
  assert(!r.vo.pwm && !r.vo.run && r.vo.telemetry.state==State::Failsafe);
  r.pad.wheel.accelerator_permille=0;
  r.idle(10);
  assert(r.station.state()==State::Failsafe);
  r.pair();
  assert(!safety::same_session(old,r.s.observation(r.now).session));
  r.idle(160,prototype::options);
  r.idle(60);
  assert(r.station.state()==State::Disarmed && r.vo.telemetry.state==State::Disarmed);
  r.arm_and_drive();
}

void service(bool calibrated) {
  Rig r(0,calibrated);
  r.idle(60);
  assert(r.vo.can_begin && prototype::can_service(r.pad));
  r.pad.calibration=true;
  r.s.inhibit_driving(true);
  assert(r.s.send_service(ImuCalRequest{19,1,ImuAction::Begin,1},r.now));
  r.down.deliver(r.v,r.now);
  const auto received=r.v.take_service();
  assert(received && std::get<ImuCalRequest>(received->frame.payload).transaction_id==19);
  r.v.inhibit_driving(true);
  r.car_input.service=true;
  r.car_input.imu_healthy=false;
  const auto session=r.v.observation(r.now).session;
  for (int i=0;i<100;++i) {
    r.idle(1);
    assert(car::is_zero(r.so.command) && !r.pulses.emit && r.vo.service_allowed);
    assert(safety::same_session(session,r.v.observation(r.now).session));
    if (i%10==0) {
      const ImuCalStatus status{19,1,2,ImuPhase::Wait,ImuReason::None,0,0,0,0};
      assert(r.v.send_service(status,r.now));
      r.up.deliver(r.s,r.now);
      const auto response=r.s.take_service();
      assert(response && std::get<ImuCalStatus>(response->frame.payload).step==2);
    }
  }
  assert(!r.s.send_command({0,0,0,kCommandArm},r.now,7));
  assert(!r.s.send_command({0,100,0,kCommandRun},r.now,7));
}
} // namespace

int main() {
  for (int side : {-1,1}) {
    Rig frozen;
    frozen.pad.offset=side*500;
    frozen.pad.wheel=prototype::axes(32672+frozen.pad.offset,0,32672,65535,900,0,0);
    frozen.pad.wheel.input_epoch=7;
    assert(!frozen.pad.wheel.steering_permille);
    frozen.idle(65);
    frozen.idle(110,prototype::options);
    frozen.idle(2);
    assert(!frozen.so.admissible);
    // A real excursion past the dead zone, followed by a new neutral report.
    frozen.pad.offset=side*1100;
    frozen.pad.wheel.steering_permille=-side*14;
    frozen.tick();
    frozen.pad.offset=side*500;
    frozen.pad.wheel.steering_permille=0;
    frozen.idle(60);
    assert(frozen.so.admissible);
    frozen.idle(3001);
    assert(!frozen.so.admissible);
    frozen.idle(110,prototype::options);
  }
  Rig neutral;
  neutral.idle(3);
  neutral.move();
  // A press before the 500 ms neutral dwell cannot arm even if held.
  neutral.idle(160,prototype::options);
  neutral.idle(2);
  neutral.pad.wheel.accelerator_permille=600;
  neutral.idle(60);
  neutral.idle(20,prototype::options);
  neutral.pad.wheel.accelerator_permille=0;
  neutral.idle(160,prototype::options); // release and press again required

  Rig nc;
  nc.arm_and_drive();
  nc.car_input.nc_clear=false;
  nc.emit(); // independent guard reacts before next station or car control tick
  assert(nc.pulses.expired && (!nc.pulses.emit || nc.pulses.esc_us==nc.config.esc_neutral_us));
  nc.tick();
  assert(!nc.vo.run && !nc.vo.pwm && nc.vo.telemetry.state==State::Failsafe);
  assert(nc.vo.telemetry.fault_mask&safety::bit(Fault::StopNc));
  nc.car_input.nc_clear=true;
  nc.idle(20);

  for (const auto button : {prototype::share,prototype::ps}) {
    Rig r;
    r.arm_and_drive();
    r.tick(button);
    r.emit();
    assert(!r.vo.run && !r.vo.pwm && !r.s.observation(r.now).session.valid);
    assert(!r.v.observation(r.now).session.valid);
    if (button==prototype::share) {
      assert(r.so.command.flags==kCommandDisarm && r.vo.telemetry.state==State::Disarmed);
    } else {
      assert(r.so.command.flags==kCommandStop && r.vo.telemetry.state==State::Failsafe);
      assert(r.vo.telemetry.fault_mask&safety::bit(Fault::StopGt));
    }
  }
  loss_and_recovery();
  service(false);
  service(true);
}
