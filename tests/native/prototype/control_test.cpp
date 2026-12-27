#include "proto_control.hpp"
#include <cassert>
#include <limits>

using namespace rc::prototype;
namespace {
void wire_roundtrip(Snapshot s) {
  rc::wire::Codec codec;
  std::array<std::uint8_t,kMaxCobsBytes+1> data{};
  auto length=codec.encode_uart({{UartType::Snapshot,22,44,55},s},Direction::StationToCyd,
                                {data.data(),data.size()});
  assert(length.value && *length.value>1 && data[*length.value-1]==0);
  auto r=codec.decode_uart({data.data(),*length.value-1},Direction::StationToCyd);
  assert(r.value && std::get<Snapshot>(r.value->payload).flags==s.flags);
}
Snapshot panel() {
  Snapshot p{};
  p.gain_pct=30; p.center_pct=25; p.damping_pct=20; p.lateral_pct=15;
  p.yaw_pct=10; p.road_pct=30; p.accel_limit_pct=20; p.brightness_pct=80;
  p.steering_expo_pct=35; p.accel_progress_pct=50; p.wheel_range_deg=270;
  return p;
}
void response() {
  Snapshot s=panel();
  auto x=[](unsigned raw) { return axes(raw,0,32672,65535,270,0,0); };
  assert(x(32672-195).steering_permille==0 && x(32672+195).steering_permille==0);
  assert(x(32672-220).steering_permille>0 && x(32672+220).steering_permille<0);
  assert(x(32672-9802).steering_permille==1000 && x(32672+9860).steering_permille==-1000);
  assert(!axes(0,0,0,65535,270,0,0).valid && !axes(0,0,100,500,0,0,0).valid);
  assert(!x(65536).valid);
  int previous=1001;
  for (int i=0;i<65536;++i) {
    auto w=x(i);
    auto c=drive(w,s,20);
    assert(c.steering>=-1000 && c.steering<=1000 && c.steering<=previous);
    previous=c.steering;
  }
  auto w=axes(32672,0,32672,65535,270,30,30);
  assert(rc::safety::neutral(w));
  w.steering_permille=-500; w.accelerator_permille=500;
  assert(drive(w,s,20).steering==-368 && drive(w,s,20).accelerator==75);
  assert(drive(w,s,10).accelerator==37 && drive(w,s,0).accelerator==0);
  assert(!rc::safety::neutral(w));
  w.accelerator_permille=1000; w.brake_permille=1;
  assert(drive(w,s,20).accelerator==0 && drive(w,s,20).brake==1);
  w.brake_permille=0;
  assert(drive(w,s,20).accelerator==200);
}
void display() {
  Display d;
  auto t=std::numeric_limits<unsigned>::max()-200;
  UartHeader h{UartType::UiStatus,21,3,200};
  UiStatus u{2,17,0,1};
  assert(d.hello(3) && !d.hello(3));
  assert(!d.status(h,u,21,t));
  d.sent(2,t);
  assert(!d.status(h,u,22,t+1));
  assert(d.status(h,u,21,t+1) && !d.status(h,u,21,t+2));
  d.sent(3,t+189); ++h.seq; ++u.rendered_snapshot_seq;
  assert(!d.status(h,u,21,t+190));
  ++u.render_counter;
  assert(d.status(h,u,21,t+210));
  assert(!d.status(h,u,21,t+211));
  u.render_fault=1;
  assert(d.status(h,u,21,t+212) && !d.health.valid);
  assert(d.hello(4) && !d.status(h,u,21,t+213));
  h.cyd_epoch=4; u.render_fault=0;
  d.sent(3,t+215);
  assert(!d.status(h,u,21,t+715));
}
Frame frame(unsigned ms) {
  Frame f{};
  f.now=ms;
  f.panel=panel();
  f.wheel={true,ms,2};
  f.link.session={true,1,2};
  f.link.remote_state_valid=true;
  f.link.remote_state=State::Disarmed;
  f.link.telemetry=Telemetry{};
  auto& t=*f.link.telemetry;
  t.state=State::Disarmed; t.validity=127; t.imu_age_ms=7; t.local_accel_cap_pct=5;
  t.az=981; t.ay=125; t.gz=900; t.battery_mv=7350; t.rssi=-55;
  t.steering_pwm_us=1436; t.esc_pwm_us=1501;
  f.link.ack_health=f.link.link_health=f.ui={true,true,ms,ms};
  f.stop_verified=f.configured=f.controls_qualified=f.ffb_qualified=true;
  return f;
}
void grants() {
  Control ctl;
  auto f=frame(0);
  assert(!ctl.step(f).admissible);
  assert(!ctl.step(frame(510)).admissible); // no observed motion
  f=frame(550); f.offset=-500; f.wheel.steering_permille=35;
  ctl.step(f); ctl.step(frame(560));
  assert(ctl.step(frame(1060)).admissible);
  f=frame(1070); f.held=f.pressed=r3;
  assert(!ctl.step(f).authorized);
  for(unsigned ms=1080;ms<=2070;ms+=10) {
    f=frame(ms); f.held=r3;
    auto o=ctl.step(f);
    assert(o.authorized==(ms==2070));
    assert(!o.safety.ffb_allowed);
    assert(o.model.imu.valid && std::abs(o.model.imu.gz_rad_s-1.570796)<.00001);
    auto s=project(f,o,{},15);
    wire_roundtrip(s);
    assert((s.flags&7)==7 && (s.validity&4091)==4091 && s.ay_cms2==125 && s.yaw_ddeg_s==900);
  }
  f=frame(2080); f.observed=square;
  assert(!ctl.step(f).authorized);
  f=frame(2090); f.controls_qualified=false;
  assert(!ctl.step(f).admissible);
  f=frame(2100); f.link={};
  auto s=project(f,ctl.step(f),{},12);
  wire_roundtrip(s);
  assert(s.car_state==State::Unknown && s.imu_age_ms==65535 && s.rssi==-128 && s.validity==2);
  f=frame(2110);
  f.link.remote_state=f.link.telemetry->state=State::Failsafe;
  f.link.remote_fault=f.link.telemetry->fault_mask=bit(Fault::ConfigInvalid)|bit(Fault::ImuInvalid);
  f.calibration=true; f.panel.page=f.panel.subpage=5; f.panel.ui_mode=2;
  f.panel.calibration_step=1; f.panel.calibration_total=10;
  assert(can_service(f));
  s=project(f,ctl.step(f),{},12);
  assert(!(s.flags&(8|16|1024|4096)));
  wire_roundtrip(s);
  f.link.remote_fault|=bit(Fault::StopNc);
  assert(!can_service(f));
}
}
int main() { response(); display(); grants(); }
