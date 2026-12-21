#pragma once
#include "proto_ffb.hpp"
#include "proto_control.hpp"
#include <limits>

// Included by the existing USB bench so that enumeration, EP0, DMA and
// interrupt callbacks are the same ones used for the V5.3 regression tests.
namespace {
struct Drive {
  Fixture f;
  rc::prototype::Ffb station;
  UsbRuntimeSnapshot snapshot;
  rc::contracts::FfbInput input{};
  rc::contracts::SessionIdentity session{true,123,456};
  int center=32672;

  Drive() {
    snapshot.device={0x046d,0xc24f,0x6401,true,0x81,1,16,64};
    snapshot.state=UsbHostState::NativeReady;
    snapshot.interface_claimed=true;
    snapshot.last_report_valid=true;
    snapshot.stop_epoch=f.host.stop_epoch();
    snapshot.stop_sequence=f.host.stop_sequence();
    snapshot.usb_epoch=f.transport.epoch();
    input.wheel.input_epoch=snapshot.usb_epoch;
    input.wheel.valid=input.allowed=input.rx_valid=input.imu_age_valid=input.imu.valid=true;
    input.settings={100,100,100,100,100,100};
    input.imu_age_ms=1;
    input.cap_permille=50;
    assert(tick(false,center).stop_requested);
    assert(station.ready(snapshot) && !station.fault(snapshot));
  }

  rc::contracts::FfbOutput tick(bool armed,int position,bool calibrated=false) {
    // Controls from the preceding cycle. Throttle is deliberately nonzero.
    if (ctrl) finish_control();
    f.t+=10;
    finish_input(position,150);
    f.advance(0);
    snapshot.ffb_state=f.host.ffb_state();
    snapshot.ffb_errors=f.host.ffb_errors();
    snapshot.proto_generation=proto::generation.load();
    snapshot.last_report_ms=input.wheel.received_ms=input.now_ms=f.t;
    const auto r=sample(position,150);
    snapshot.last_report_bytes.assign(r.begin(),r.end());
    if (!calibrated) input.wheel.steering_permille=std::int16_t((center-position)/10);
    auto result=station.step(snapshot,input,session,armed,center);
    f.advance(0);
    return result;
  }

  void start(int side=1) {
    const auto first=tick(true,center);
    assert(first.valid && !first.stop_requested && !out);
    const auto v=tick(true,center+side*3000);
    assert(v.valid && !v.stop_requested && v.command_permille*side>0 &&
           v.command_permille*side<=50 && f.host.ffb_state()==3 && out);
    assert((packets.back()==Payload{0x11,0x0b,127,127,0,170,3}));
  }
};

// Real station grants and safety policy. The incoming telemetry and ARM ACK
// are synthetic, as are the operator's button edges.
void operator_sequence() {
  using namespace rc::contracts;
  namespace app=rc::prototype;
  Drive d;
  app::Control control;
  app::Frame frame{};
  frame.configured=frame.controls_qualified=true;
  frame.ffb_qualified=proto::qualified;
  frame.panel.page=1;
  frame.panel.gain_pct=30;
  frame.panel.center_pct=25;
  frame.panel.damping_pct=20;
  frame.link.session=d.session;
  frame.link.remote_state_valid=true;
  frame.link.telemetry=Telemetry{};
  auto& tele=*frame.link.telemetry;
  tele.state=frame.link.remote_state=State::Disarmed;
  tele.validity=97; tele.imu_age_ms=4; tele.local_accel_cap_pct=5;
  const auto step=[&](unsigned held=0,int dx=0) {
    frame.now=d.f.t+10;
    frame.offset=dx;
    frame.wheel=app::axes(d.center+dx,0,d.center,65535,270,0,0);
    frame.wheel.input_epoch=d.f.transport.epoch();
    frame.wheel.received_ms=frame.now;
    frame.pressed=held&~frame.held;
    frame.released=frame.held&~held;
    frame.held=held;
    frame.link.link_health=frame.link.ack_health=frame.ui={true,true,frame.now,frame.now};
    frame.stop_verified=d.station.ready(d.snapshot);
    frame.transport_fault=d.station.fault(d.snapshot);
    auto action=control.step(frame);
    d.input=action.model;
    const auto request=d.tick(action.safety.run_allowed,d.center+dx,true);
    assert(!d.station.fault(d.snapshot));
    if (!action.safety.ffb_allowed) assert(request.stop_requested);
    return action;
  };
  step(); step(0,500);
  for (int i=0;i<60;++i) step();
  assert(step().admissible);
  for (int i=0;i<100;++i) assert(!step(app::r3).authorized && !out);
  assert(step(app::r3).authorized==proto::qualified && !out);
  step();
  for (int i=0;i<100;++i) assert(!step(app::options).safety.request_arm && !out);
  assert(step(app::options).safety.request_arm && !out);
  const auto sent=frame.now;
  const unsigned epoch=d.f.transport.epoch();
  frame.link.arm_request={true,d.session,epoch,sent,123};
  frame.link.arm_confirmation={true,d.session,epoch,123,sent,456,123,sent,sent+10,ArmAckKind::Arm};
  tele.state=frame.link.remote_state=State::Armed;
  assert(step().safety.run_allowed && !out);
  auto o=step(0,3000);
  assert(o.safety.ffb_allowed==proto::qualified && bool(out)==proto::qualified);
  if (out) { assert(packets.back()[1]==0x0b); finish_out(); }
  o=step(app::square,3000);
  assert(o.safety.run_allowed && !o.safety.ffb_allowed);
  if (proto::qualified) d.f.stop_end();
  assert(!step(0,3000).safety.ffb_allowed && !out);
}
}

void prototype_ffb_tests() {
  using namespace rc::usb;
  operator_sequence();
  // No direct bench or console activation. STOP remains available.
  {
    Fixture f;
    assert(f.host.stop_epoch()==f.transport.epoch() && f.host.boot_count()==1);
    assert(!f.host.ffb_request(kFfbBenchPrepare) && !f.host.ffb_request(5));
    assert(!f.host.ffb_request(kFfbBenchCenterPositive));
    assert(f.host.ffb_request(0));
    f.stop_end();
    assert(f.host.stop_sequence()==2);
    assert(f.host.get_report_attempts()>0);
  }
  {
    Fixture f(10,3);
    assert(!f.host.stop_epoch() && !f.host.stop_sequence() && !f.host.boot_count());
    assert(f.host.ffb_state()==4);
  }
  // An old snapshot must never open the output after USB loss, including
  // detach during an outstanding transfer. Complete all 7 boot writes again.
  {
    Drive d;
    auto& f=d.f;
    if (proto::qualified) d.start();
    const auto count=packets.size();
    event(false);
    if (out) finish_out(USB_TRANSFER_STATUS_NO_DEVICE);
    if (ctrl) finish_control(USB_TRANSFER_STATUS_NO_DEVICE);
    finish_input(31122,255,USB_TRANSFER_STATUS_NO_DEVICE);
    f.advance(1);
    assert(closed && packets.size()==count);
    event(true); f.advance(1); finish_control(); f.advance(1);
    finish_control(USB_TRANSFER_STATUS_ERROR);
    for (int cmd:{0x13,0xf5,0x23,0x43,0x83,0xf8,0x0d}) {
      f.advance(1); assert(out && packets.back()[0]==cmd); finish_out();
    }
    assert(f.host.boot_count()==2 && f.host.stop_epoch()==f.transport.epoch());
    assert(f.host.stop_epoch()!=d.snapshot.usb_epoch && f.host.stop_sequence()==1);
    assert(d.tick(true,35672).stop_requested && !out);
  }
  if (!proto::qualified) {
    Drive d;
    for (int i=0;i<20;++i) assert(d.tick(true,35672).stop_requested && !out);
    // Even directly injecting a mailbox lease cannot bypass the USB gate.
    proto::mailbox.publish({proto::generation.load(),d.f.transport.epoch(),d.f.t,
      d.f.t,d.f.t,d.center,50});
    d.f.advance(1);
    assert(!out && packets.size()==7);
    return;
  }
  for (int side:{-1,1}) {
    Drive d; d.start(side); finish_out();
    for (int i=1;i<=12;++i) {
      auto v=d.tick(true,d.center+side*(3000+i*500));
      assert(v.valid && v.command_permille*side>=0 && v.command_permille*side<=50);
      if (out) {
        const auto packet=packets.back();
        assert(packet[0]==0x1c && packet[1]==0x0b && packet[2]==packet[3] &&
               packet[4]==0 && packet[6]<=12);
        finish_out();
      }
    }
    // A crossing suppresses an old command even before the next station tick.
    d.f.report(d.center-side*1000);
    assert_packet(0x13); finish_out();
    assert(!out && !d.f.host.ffb_state());
    d.input.allowed=false;
    assert(d.tick(true,d.center).stop_requested);
    d.f.stop_end();
    d.input.allowed=true;
    assert(d.tick(true,d.center).stop_requested && !out);
    assert(d.tick(false,d.center).stop_requested);
    d.start(side); finish_out();
    d.station.stop(); d.f.stop_end();
  }
  {
    Drive d;
    // EP0 still returns fresh timestamps on loss of the 24 V rail.
    for (int i=0;i<35;++i) {
      auto v=d.tick(true,35672);
      assert(!v.command_permille && !out);
    }
    d.input.allowed=false;
    assert(d.tick(true,35672).stop_requested);
    d.f.stop_end();
  }
  {
    // Equal steering, opposing lateral accelerations. Verify that real
    // model data modulates the USB request, always toward the same centre.
    const auto run=[](float lateral) {
      Drive d;
      d.input.settings={100,100,0,100,0,0};
      d.input.imu.ay_m_s2=lateral;
      d.tick(true,d.center);
      int final=0;
      for (int i=0;i<40;++i) {
        auto v=d.tick(true,35672+16*(i%2));
        assert(v.valid && v.command_permille>=0);
        final=v.command_permille;
        if (out) finish_out();
      }
      d.station.stop(); d.f.stop_end();
      return final;
    };
    const int rest=run(0);
    assert(rest>0 && run(-3)>rest && run(3)<rest);
  }
  {
    Drive d; d.start(); finish_out();
    // Revocation racing another publication cannot revive the previous token.
    proto::Lease stale{}; proto::mailbox.read(stale);
    proto::revoke();
    stale.sent_ms=d.f.t;
    proto::mailbox.publish(stale);
    d.f.stop_end();
    assert(d.tick(true,35672).stop_requested && !out);
  }
  {
    Drive d; d.start(); finish_out();
    finish_input(35672,255,USB_TRANSFER_STATUS_COMPLETED,0x28); // Square
    d.f.stop_end();
    assert(d.tick(true,35672).stop_requested && !out);
    assert(!d.station.fault(d.snapshot));
  }
  {
    Drive d; d.start(); finish_out();
    assert(ctrl);
    finish_control(USB_TRANSFER_STATUS_COMPLETED,15);
    assert(d.f.host.get_invalid() && d.f.host.ffb_state()==4);
    d.f.stop_end(4);
  }
  {
    Drive d; d.start(); finish_out();
    d.f.advance(proto::lease_ms);
    assert_packet(0x13);
    d.f.stop_end(4);
    assert(d.tick(true,35672).stop_requested && d.station.fault(d.snapshot));
  }
  {
    Drive d; d.start(); finish_out();
    d.input.rx_age_ms=148;
    d.tick(true,35672);
    if (out) finish_out();
    d.f.advance(2);
    assert_packet(0x13);
    d.f.stop_end(4);
  }
  for (int i=0;i<7;++i) {
    Drive d; d.start(); finish_out();
    if (i==0) d.input.imu_age_ms=30;
    if (i==1) d.input.rx_age_ms=150;
    if (i==2) ++d.session.car_epoch;
    if (i==3) ++d.input.wheel.input_epoch;
    if (i==4) d.input.cap_permille=55;
    if (i==5) d.center+=100;
    if (i==6) d.input.imu.gz_rad_s=std::numeric_limits<float>::quiet_NaN();
    assert(d.tick(true,35672).stop_requested);
    assert(d.station.fault(d.snapshot));
    d.f.stop_end();
    assert(d.tick(true,35672).stop_requested && !out);
  }
  {
    Drive d; d.start();
    finish_out(USB_TRANSFER_STATUS_COMPLETED,6);
    assert(d.f.host.ffb_errors()==1 && d.f.host.ffb_state()==4);
    d.f.advance(20); assert(clears==1); d.f.stop_end(4);
  }
  for (int command=-51;command<=51;++command) {
    auto packet=proto::packet({1,1,0,0,0,32672,command},35672,false);
    if (command<=0 || command>50) assert(packet[0]==0x13);
    assert(packet[6]<=12);
  }
  const proto::Lease wrap{1,1,0xfffffff0u,0xffffffedu,0xffffffeau,32672,50};
  assert(wrap.valid(5) && !wrap.valid(24));
  for (int bit=0;bit<=24;++bit) {
    auto p=sample(); p[(bit+4)/8]|=std::uint8_t(1u<<((bit+4)%8));
    assert(proto::stop_button(p.data())==(bit==1 || bit==8 || bit==24));
  }
}
