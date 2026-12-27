// Exercise the wizard with real v5 frames travelling in both directions,
// neutral COMMAND/TELEMETRY traffic, car interlocks and the calibration engine.
#include "imu_rig.hpp"
#include "proto_car.hpp"
#include "station_core/imu_wizard.hpp"
#include <vector>

namespace {
struct Wire final : radio::Backend {
  std::vector<std::uint8_t> bytes;
  bool encrypted_peer_ready() const override { return true; }
  bool fresh_nonce(std::uint64_t& n) override { n=981; return true; }
  bool try_send(Bytes b) override {
    CHECK(bytes.empty());
    bytes.assign(b.data,b.data+b.size);
    return true;
  }
  void deliver(radio::Session& peer,unsigned now) {
    CHECK(!bytes.empty());
    peer.receive({bytes.data(),bytes.size()},now);
    bytes.clear();
  }
};

struct Flow {
  MockFlash flash;
  Rig sensor{flash};
  Wire down,up;
  radio::Session s{radio::Role::Station,down},v{radio::Role::Car,up};
  station::ImuWizard wizard;
  Control control; // No PWM authorization. Only the passive service is allowed.
  Output out{};
  std::uint32_t now{999},next_tx{1001},next_report{};
  bool entered{};

  Flow() {
    Frame boot{};
    boot.initialized=boot.nc_clear=boot.pwm_healthy=true;
    out=control.step(boot);
    CHECK(out.telemetry.state==State::Failsafe && !out.pwm);
    v.set_local_telemetry(out.telemetry);
    v.set_outputs_safe(true);
    CHECK(s.begin(now));
    s.tick(now);
    down.deliver(v,now);
    up.deliver(s,now);
    down.deliver(v,now);
    up.deliver(s,now);
    CHECK(safety::same_session(v.observation(now).session,s.observation(now).session));
  }

  void tick(imu::Vec accel=flat,double yaw=0) {
    sensor.feed(1,accel,yaw);
    now=sensor.now/1000;
    s.tick(now);
    v.tick(now);
    const auto obs=s.observation(now);
    CHECK(obs.session.valid && obs.link_health.valid);
    wizard.context(now,obs.session,obs.ack_health.progressing,true,1943);
    wizard.tick(now,true);
    const bool due=now>=next_tx;
    if(due) {
      next_tx+=20;
      CHECK(s.send_command({},now));
      down.deliver(v,now);
    } else if(auto r=wizard.request(now)) {
      CHECK(s.send_service(*r,now));
      down.deliver(v,now);
    }
    Frame in{};
    in.initialized=in.nc_clear=in.pwm_healthy=true;
    in.now_ms=now;
    in.service=entered;
    in.command=v.take_command();
    in.link=v.observation(now);
    Telemetry t{};
    in.imu_healthy=sensor.service.frame().fill(t,sensor.now);
    out=control.step(in);
    CHECK(!out.pwm && !out.run && !out.invalidate);
    if(entered) CHECK(out.service_allowed);
    if(auto envelope=v.take_service()) {
      const auto request=std::get<ImuCalRequest>(envelope->frame.payload);
      CHECK(out.service_allowed);
      if(request.action==ImuAction::Begin) { CHECK(out.can_begin); entered=true; }
      CHECK(sensor.service.request(request,sensor.now));
      v.inhibit_driving(entered);
      next_report=now;
    }
    v.set_local_telemetry(out.telemetry);
    if(due) {
      CHECK(v.send_telemetry(now));
      up.deliver(s,now);
    } else if(sensor.service.status() && now>=next_report) {
      CHECK(v.send_service(sensor.status(),now));
      up.deliver(s,now);
      const auto envelope=s.take_service();
      CHECK(envelope);
      CHECK(wizard.receive(std::get<ImuCalStatus>(envelope->frame.payload),now));
      next_report=now+100;
    }
    sensor.service.work(sensor.now);
  }
  void advance(unsigned count,imu::Vec accel=flat,double yaw=0) {
    for(unsigned i=0;i<count;++i) tick(accel,yaw);
  }
  void confirm() {
    wizard.confirm(now);
    advance(4);
  }
  Snapshot screen() {
    Snapshot snap{};
    wizard.project(snap,now);
    return snap;
  }
};
} // namespace

int main() {
  Flow f;
  f.advance(150);
  CHECK(f.wizard.open(f.now));
  f.s.inhibit_driving(true);
  f.advance(75);
  f.confirm();
  const double g=imu::kGravity;
  const imu::Vec faces[]{flat,{0,0,-g},{g,0,0},{-g,0,0},{0,g,0},{0,-g,0}};
  for(unsigned step=2;step<=9;++step) {
    f.advance(100);
    CHECK(f.screen().calibration_step==step && f.screen().imu_cal_phase==ImuPhase::Wait);
    const auto pose=step<=7?faces[step-2]:flat;
    f.wizard.confirm(f.now);
    f.advance(670,pose);
    if(step==8) f.advance(640);
    if(step==9) {
      CHECK(f.screen().imu_cal_progress_pct==50);
      f.advance(208,flat,imu::kPi/4);
      f.advance(660);
    }
  }
  f.advance(100);
  CHECK(f.screen().imu_cal_phase==ImuPhase::Review && !f.flash.commits);
  f.confirm();
  f.advance(100);
  CHECK(f.screen().imu_cal_phase==ImuPhase::Committed && f.screen().imu_cal_revision==1);
  CHECK(f.flash.commits==1);
  CHECK(!f.s.send_command({0,0,0,kCommandArm},f.now));
  f.wizard.confirm(f.now);
  CHECK(f.wizard.take_reset());
  CHECK(f.s.send_command({0,0,0,kCommandDisarm},f.now));
  f.down.deliver(f.v,f.now);
  CHECK(f.v.take_disarm() && !f.v.observation(f.now).session.valid);
  std::cout << "Prototype IMU wizard, v5 transport, vehicle interlock and commit PASS (synthetic)\n";
}
