#include "station_core/station_core.hpp"
#include "uart_link.hpp"

#include <algorithm>
#include <array>
#include <cassert>

namespace rc::usb {
// Native test of StationApp only. No USB driver or console is started.
UsbRuntimeSnapshot UsbRuntimeService::snapshot() const { return {}; }
bool UsbRuntimeService::request_set_idle(unsigned) { return false; }
bool UsbRuntimeService::request_get_report() { return false; }
bool UsbRuntimeService::hid_pop_event(Transport::HidEvent&) { return false; }
bool UsbRuntimeService::hid_queue_empty() const { return true; }
std::size_t UsbRuntimeService::hid_queue_size() const { return 0; }
}

namespace {
using namespace rc::contracts;
using namespace rc::station;
using rc::cyd_app::UartLink;
using rc::usb::Transport;
using rc::usb::UsbRuntimeSnapshot;

constexpr SessionIdentity kSession{true, 22, 33};

std::array<std::uint8_t, kMaxCobsBytes + 1> encode(const Snapshot& s, std::size_t& size,
    unsigned seq=1, unsigned boot=1) {
  std::array<std::uint8_t, kMaxCobsBytes + 1> bytes{};
  auto result = rc::wire::Codec{}.encode_uart(
      {{UartType::Snapshot,boot,2,seq}, s}, Direction::StationToCyd, {bytes.data(),bytes.size()});
  assert(result.value);
  size = *result.value;
  return bytes;
}

struct Fixture {
  ImuWizard w{};
  unsigned now{};
  SessionIdentity session{kSession};
  unsigned tx{1122};
  void advance(unsigned dt, bool allowed=true, bool neutral=true) {
    now += dt;
    w.context(now,session,allowed,neutral,tx);
    w.tick(now,true);
  }
  void start() {
    advance(0);
    advance(499);
    assert(!w.open(now));
    advance(1);
    assert(w.open(now));
    assert(!w.request(now));
    assert(project().calibration_step==1);
    w.confirm(now);  // same button press as "open"
    assert(!w.request(now));
    advance(300);
  }
  Snapshot project() {
    Snapshot s{};
    s.wheel_range_deg = 270;
    w.project(s,now);
    std::size_t size{};
    encode(s,size);
    return s;
  }
  ImuCalRequest press(ImuAction a, unsigned step) {
    w.confirm(now,a==ImuAction::Query);
    const auto r=w.request(now);
    assert(r && valid_imu_request(*r) && r->action==a && r->step==step);
    assert(r->transaction_id==tx && !w.request(now));
    assert(project().imu_cal_phase==ImuPhase::Absent);
    return *r;
  }
  void sustain(const ImuCalStatus& reply) {
    for (unsigned i=0;i<4;i++) {
      advance(100);
      assert(w.receive(reply,now));
      assert(w.active() && !w.request(now));
    }
  }
};

void complete_workflow() {
  Fixture f;
  f.now=0xfffffd00u; // wrap while the service starts
  f.start();
  auto r=f.press(ImuAction::Begin,1);
  assert(r.request_id==1);
  f.advance(99);
  assert(!f.w.request(f.now));
  f.advance(1);
  auto repeated=f.w.request(f.now);
  assert(repeated && repeated->request_id==1 && repeated->transaction_id==r.transaction_id);
  ImuCalStatus reply{f.tx,r.request_id,2,ImuPhase::Wait};
  auto bad=reply;
  bad.step=3;
  bad.accepted_faces=1;
  assert(valid_imu_status(bad) && !f.w.receive(bad,f.now));
  assert(f.w.receive(reply,f.now));
  f.w.confirm(f.now);
  assert(!f.w.request(f.now));
  f.sustain(reply);
  const auto retry=f.press(ImuAction::Capture,2);
  assert(retry.request_id==2);
  reply={f.tx,retry.request_id,2,ImuPhase::Retry,ImuReason::WrongFace};
  f.sustain(reply);
  assert(f.project().imu_cal_reason==ImuReason::WrongFace);
  for (std::uint8_t step=2;step<=9;step++) {
    r=f.press(ImuAction::Capture,step);
    assert(r.request_id==step+1);
    assert(!f.w.receive(reply,f.now)); // previous ID
    const auto faces=std::uint8_t((1u<<std::min(step-2,6))-1u);
    reply={f.tx,r.request_id,step,ImuPhase::Capturing,ImuReason::None,40,faces};
    f.sustain(reply);
    f.w.confirm(f.now);
    assert(!f.w.request(f.now));
    const auto measuring=reply;
    reply.step++;
    reply.phase=step==9?ImuPhase::Review:ImuPhase::Wait;
    reply.progress_pct=step==9?100:0;
    reply.accepted_faces=std::uint8_t((1u<<std::min(step-1,6))-1u);
    f.sustain(reply);
    assert(!f.w.receive(measuring,f.now));
    const auto s=f.project();
    assert(s.imu_cal_faces==reply.accepted_faces && s.calibration_step==step+1);
  }
  r=f.press(ImuAction::Save,10);
  reply={f.tx,r.request_id,10,ImuPhase::Saving,ImuReason::None,100,63};
  f.sustain(reply);
  reply.phase=ImuPhase::Committed;
  assert(!f.w.receive(reply,f.now));
  reply.record_flags=1;
  f.sustain(reply);
  auto committed=f.project();
  assert(committed.imu_cal_valid && committed.imu_cal_revision==0);
  reply.durable_revision=1; // changed terminal revision
  assert(!f.w.receive(reply,f.now));
  f.w.confirm(f.now);
  assert(!f.w.active() && !f.w.visible() && f.w.take_reset() && !f.w.take_reset());
  assert(!f.w.receive(reply,f.now) && !f.project().imu_cal_transaction);
  f.w.project(committed,f.now);
  assert(!committed.subpage && !committed.imu_cal_transaction && !committed.imu_cal_valid &&
         !committed.imu_cal_faces && committed.imu_cal_phase==ImuPhase::Absent);
  f.advance(1); f.advance(500);
  assert(!f.w.open(f.now));
  f.session.car_epoch++;
  f.start();
  f.w.confirm(f.now);
  assert(!f.w.request(f.now)); // must not reuse a lost transaction ID
  ++f.tx;
  f.advance(20);
  r=f.press(ImuAction::Query,0);
  reply={f.tx,r.request_id,0,ImuPhase::RecordStatus,ImuReason::None,0,0,1,66};
  f.sustain(reply);
  assert(f.project().imu_cal_revision==66 && f.project().calibration_total==0);
  assert(f.project().imu_cal_phase==ImuPhase::RecordStatus);
  f.w.confirm(f.now);
  assert(f.w.take_reset());
}

void timeouts_and_interlocks() {
  for (unsigned fault=0;fault<8;fault++) {
    Fixture f;
    f.start();
    f.press(ImuAction::Begin,1);
    const ImuCalStatus reply{f.tx,1,2,ImuPhase::Wait};
    if (fault!=0) assert(f.w.receive(reply,f.now));
    switch (fault) {
      case 0:
        f.advance(200); assert(f.w.request(f.now));
        f.advance(100); break; // retry does not extend timeout
      case 1: f.advance(1,false); break;
      case 2: f.advance(1,true,false); break;
      case 3: ++f.session.car_epoch; f.advance(1); break;
      case 4: f.w.tick(f.now,false); break;
      case 5: f.advance(299); assert(f.w.active()); f.advance(1); break;
      case 6:
        for (int i=0;i<599;i++) {
          f.advance(100);
          assert(f.w.receive(reply,f.now));
        }
        f.advance(100); break; // 60 s operator idle
      case 7:
        for (int i=0;i<6;i++) {
          const ImuCalStatus retry{f.tx,std::uint16_t(i+1),2,
              i==0?ImuPhase::Wait:ImuPhase::Retry,i==0?ImuReason::None:ImuReason::Moving};
          for (int j=0;j<(i==5?496:500);j++) {
            f.advance(100);
            assert(f.w.receive(retry,f.now));
          }
          if (i<5) f.press(ImuAction::Capture,2);
        }
        f.advance(100); break; // 300 s absolute timeout
    }
    const auto out=f.project();
    assert(f.w.visible() && !f.w.active() && !f.w.request(f.now));
    assert(!out.imu_cal_transaction && out.imu_cal_phase==ImuPhase::Absent);
    assert(!f.w.receive(reply,f.now) && f.w.take_reset());
  }
}

struct Panel {
  StationApp app{1,2};
  UsbRuntimeSnapshot usb{};
  unsigned now{200}, center{rc::usb::kG29BenchCenterRaw};
  unsigned accel{255},brake{255};
  Panel(bool prototype=true) {
    app.proto_enabled(prototype);
    if (prototype) app.prototype_steering(true);
    usb.state=rc::usb::UsbHostState::NativeReady;
    usb.device.vid=0x046d; usb.device.pid=0xc24f;
    usb.device.bcd_device=0x6401;
    usb.device.has_interface_0=usb.interface_claimed=usb.last_report_valid=true;
    usb.usb_epoch=usb.stop_epoch=usb.stop_sequence=1;
    usb.hid_batch_valid=true;
  }
  void event(unsigned bits=0,unsigned dpad=8) {
    unsigned code=(bits<<4)|dpad;
    Transport::HidEvent e{};
    auto byte=[](unsigned x) { return static_cast<std::uint8_t>(x); };
    e.data={byte(code),byte(code>>8),byte(code>>16),byte(code>>24),
            byte(center),byte(center>>8),byte(accel),byte(brake),255,128,128,16};
    e.epoch=usb.usb_epoch; e.timestamp_ms=now; e.size=12;
    usb.hid_batch.push_back(e);
    ++usb.report_seq;
    usb.last_report_bytes.assign(e.data.begin(),e.data.begin()+12);
    usb.last_report_ms=now;
  }
  void run(bool ui=true) {
    if (ui) app.on_ui_status({usb.report_seq,usb.report_seq,0,1},1,2,now);
    app.imu_context(now,kSession,true,true,2345);
    app.step(now,usb);
    std::size_t size{};
    encode(app.build_snapshot(now),size);
    usb.hid_batch.clear();
  }
  void send(unsigned bits=0,unsigned dpad=8,unsigned dt=20) {
    now += dt; event(bits,dpad); run();
  }
  void tap(unsigned bits=0,unsigned dpad=8) { send(bits,dpad); send(); }
  void system() {
    send();
    for (int i=0;i<27;++i) send();
    tap(0,6);
    assert(app.page()==5);
  }
  void imu() {
    system();
    tap(0,4); tap(0,4); tap(1);
  }
};

void controls() {
  Panel bench(false);
  bench.imu();
  assert(!bench.app.imu_visible());
  Panel locked;
  locked.app.lock_controls(true);
  locked.imu();
  assert(!locked.app.imu_visible());
  locked.tap(1u<<3);
  locked.tap(0,2); locked.tap(1);
  assert(locked.app.ui_mode()==0 && !locked.app.params().is_dirty());
  for (unsigned bit:{1,8,9,24}) {
    Panel p;
    p.imu();
    assert(p.app.imu_active() && p.app.ui_mode()==2 && !p.app.imu_request(p.now));
    p.send(1,8,320);
    auto r=p.app.imu_request(p.now);
    assert(r && r->action==ImuAction::Begin);
    p.send();
    p.now+=10;
    p.event(1); p.event(1u<<bit); p.event();
    p.run();
    assert(p.app.pressed_this_step() & (1u<<bit));
    assert(p.app.released_this_step() & (1u<<bit));
    assert(p.app.observed_this_step() & (1u<<bit));
    assert(!p.app.held_this_step());
    assert(!p.app.imu_active() && p.app.take_imu_reset() && !p.app.imu_request(p.now));
    p.tap(1u<<2);
    assert(!p.app.imu_visible());
  }
  Panel query;
  query.imu();
  query.send(0,0,320);
  const auto read=query.app.imu_request(query.now);
  assert(read && read->action==ImuAction::Query);
  query.tap(1u<<3);
  assert(query.app.page()==1 && query.app.take_imu_reset());
  Panel p;
  p.imu();
  p.now+=30;
  p.accel=10; p.event();
  p.accel=255; p.event();
  p.run();
  assert(!p.app.imu_active() && p.app.take_imu_reset());
  Panel loss;
  loss.imu();
  loss.now+=1000;
  loss.event(); loss.run(false);
  assert(!loss.app.imu_active() && loss.app.take_imu_reset());
  Panel stop;
  stop.imu();
  stop.usb.stop_epoch++;
  stop.send();
  assert(!stop.app.imu_active() && stop.app.take_imu_reset());
  Panel epoch;
  epoch.imu();
  epoch.app.set_cyd_epoch(3);
  assert(!epoch.app.imu_active() && epoch.app.take_imu_reset());
}

void calibration_evidence() {
  Panel p;
  p.send(); p.tap(0,2); p.tap(1);
  p.tap(0,0); p.tap(1);
  assert(p.app.params().is_dirty() && !p.app.calibrated_here());
  p.tap(1u<<3); p.system();
  auto launch=[&] {
    p.tap(1);
    assert(p.app.take_calibration_stop());
    ++p.usb.stop_sequence;
    p.send();
    assert(p.app.ui_mode()==2);
  };
  auto capture=[&](unsigned wheel,unsigned a=255,unsigned b=255) {
    p.center=wheel; p.accel=a; p.brake=b;
    for (int i=0;i<120;i++) p.send(0,8,5);
    p.tap(1);
  };
  launch();
  capture(32000); capture(100); capture(65400); capture(32000);
  assert(p.app.ui_mode()==3); p.tap(1);
  p.app.defer_calibration_save();
  assert(!p.app.calibrated_here() && p.app.params().is_dirty() && p.app.ui_mode()==0);
  p.tap(0,4); launch();
  capture(32000); capture(32000,10); capture(32000,255,10); capture(32000);
  assert(!p.app.calibrated_here() && p.app.ui_mode()==3);
  p.tap(1);
  assert(p.app.calibrated_here());
  p.app.saved(p.app.params().param_revision());
  assert(!p.app.params().is_dirty());
  ++p.usb.usb_epoch;
  p.send();
  assert(!p.app.calibrated_here());
}

void station_limit() {
  auto select_limit = [](Panel& p) {
    p.system();
    for (int i=0;i<3;i++) p.tap(0,4);
    assert(p.app.selection()==3);
    p.tap(1);
  };
  Panel bench(false);
  bench.app.vehicle_visible(true);
  select_limit(bench);
  assert(!bench.app.param_for_selection(5,3) && bench.app.ui_mode()==0);
  Panel p;
  select_limit(p);
  assert(!p.app.param_for_selection(5,3) && p.app.ui_mode()==0);
  p.app.vehicle_visible(true);
  assert(p.app.param_for_selection(5,3)==ParamId::AccelLimitPct);
  p.tap(1);
  p.tap(1u<<22);
  const auto pending=p.app.build_snapshot(p.now);
  assert(pending.edit_param==3 && pending.candidate==15 && pending.accel_limit_pct==20);
  p.app.vehicle_visible(false);
  assert(!p.app.params().is_dirty() && p.app.ui_mode()==0);
  p.app.vehicle_visible(true);
  p.tap(1); p.tap(0,4);
  p.app.lock_controls(true);
  p.tap(1);
  assert(!p.app.params().is_dirty() && !p.app.params().is_editing());
  p.app.lock_controls(false);
  p.tap(1);
  for (int i=0;i<6;i++) p.tap(1u<<22);
  assert(p.app.params().candidate()==0);
  for (int i=0;i<6;i++) p.tap(1u<<21);
  assert(p.app.params().candidate()==20);
  p.tap(1u<<22); p.tap(1);
  assert(p.app.params().is_dirty() && p.app.params().get(ParamId::AccelLimitPct)==15);
  assert(!p.app.calibrated_here());
  ParamStore reboot;
  assert(reboot.restore(p.app.params().record()) && reboot.get(ParamId::AccelLimitPct)==15);
}

void display_and_link() {
  using namespace rc::cyd_ui;
  Panel p;
  p.imu();
  Snapshot s=p.app.build_snapshot(p.now);
  s.validity|=1; s.flags|=2;
  s.car_state=State::Failsafe;
  s.reason=Reason::Imu;
  s.car_fault=unsigned(Fault::ImuInvalid);
  const auto header=[&]() {
    StripeBuffer stripe{};
    SnapshotView input{};
    input.snapshot=&s;
    Color first{};
    StripeSink sink{&first, [](void* ctx,int y,const Color* data,std::size_t) {
      if (!y) *static_cast<Color*>(ctx)=*data;
      return true;
    }};
    assert(render_frame(input,default_pages(),stripe,sink));
    return first;
  };
  assert(header()==kPanel);
  s.car_fault|=unsigned(Fault::StopNc);
  assert(header()==kRed);
  s.car_fault=unsigned(Fault::PowerFault);
  assert(header()==kRed);
  s.car_fault=unsigned(Fault::ConfigInvalid);
  assert(header()==kPanel);

  const auto valid=s;
  s.car_state=State::Unknown; s.car_fault=0; s.validity&=~1u; s.flags&=~2u;
  s.local_state=State::Failsafe; s.local_fault=unsigned(Fault::ConfigInvalid);
  s.reason=Reason::NotNeutral; s.subpage=2; s.calibration_step=1; s.calibration_total=5;
  assert(header()==kPanel); // first local calibration before pairing
  s=valid;
  s.page=4; s.subpage=0; s.ui_mode=0;
  assert(header()==kPanel); // passive telemetry while car awaits PWM setup
  s=valid;
  UartLink link(2);
  assert(link.should_send_hello(0) && !link.should_send_hello(99) && link.should_send_hello(100));
  auto feed=[&](unsigned seq,unsigned boot,unsigned ms) {
    std::size_t n{};
    auto data=encode(s,n,seq,boot);
    for (unsigned i=0;i<n;++i) link.feed_byte(data[i],ms);
  };
  feed(1,1,150);
  feed(2,2,180); // competing station
  assert(link.station_boot()==1 && link.snapshot_seq()==1);
  assert(link.view(449).snapshot && !link.view(450).snapshot);
  assert(link.epoch_expired(650));
  feed(3,1,650);
  assert(!link.has_fresh_snapshot(650));
  link=UartLink(3);
  assert(link.should_send_hello(660));
  assert(link.epoch_expired(1160));
  link=UartLink(2);
  assert(link.should_send_hello(1200));
  StationApp app(1,2);
  app.proto_enabled(true);
  for (unsigned n=1;n<=2;++n) {
    const auto now=1200+200*n;
    feed(20*n,1,now);
    std::array<std::uint8_t,kMaxCobsBytes + 1> buf{};
    const auto size=link.encode_ui_status(n,true,{buf.data(),buf.size()});
    assert(size && *size>1);
    const auto v=rc::wire::Codec{}.decode_uart({buf.data(),*size-1},Direction::CydToStation);
    assert(v.value && v.value->header.seq==n);
    const auto& ui=std::get<UiStatus>(v.value->payload);
    assert(ui.rendered_snapshot_seq==20*n && ui.render_counter==n);
    assert(app.on_ui_status(ui,1,2,now) && app.cyd_ok(now));
    assert(!app.on_ui_status(ui,1,2,now+1));
  }
  assert(app.on_ui_status({41,2,1,0},1,2,1700));
  assert(!app.cyd_ok(1700));
}

}  // namespace

int main() {
  complete_workflow();
  timeouts_and_interlocks();
  controls();
  calibration_evidence();
  station_limit();
  display_and_link();
}
