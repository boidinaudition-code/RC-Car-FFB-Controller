#include "imu_notice.hpp"
#include "display/render.hpp"
#include "memory_nvs.hpp"
#include "safety/safety.hpp"
#include <cassert>
#include <cstdio>

using namespace rc;
using namespace contracts;
namespace d=display;
namespace {
// Only the register bus, NVS medium, clocks and RGB565 panel are synthetic.
struct Bus final : imu::I2c {
  std::array<uint8_t,256> regs{}; unsigned words{}; bool timeout{};
  Bus(){regs[15]=0x6c;}
  imu::Error write(uint8_t r,uint8_t v,unsigned) override {regs[r]=r==0x12&&v==1?0:v;return imu::Error::None;}
  imu::Error read(uint8_t r,uint8_t* b,size_t n,unsigned) override {
    if(timeout)return imu::Error::Timeout;
    if(r==0x78){assert(n==7); std::fill_n(b,n,0);const bool accel=words%2;
      b[0]=(accel?16:8)|(((words/2)%4)<<1);if(accel)b[6]=8;++words;}
    else std::copy_n(regs.begin()+r,n,b);
    return imu::Error::None;
  }
};
struct Pixels {
  std::array<d::Color,d::kWidth*d::kHeight> px{};
  std::optional<uint64_t> expiry; uint64_t now{};
  void erase_notice(){
    for(int y=160;y<178;++y)std::fill_n(px.begin()+320*y+10,300,d::kBackground);
  }
  void advance(uint64_t t){now=t; if(expiry && t>=*expiry)erase_notice();}
  static bool lease(void* u,std::optional<uint64_t> t){
    auto& p=*static_cast<Pixels*>(u);
    if(p.expiry && p.expiry!=t)p.erase_notice();
    if(t && p.now>=*t){p.erase_notice();p.expiry.reset();return false;}
    p.expiry=t;
    return true;
  }
  static bool write(void* u,int y,const d::Color* b,size_t n){auto& p=*static_cast<Pixels*>(u);
    std::copy_n(b,n,p.px.begin()+320*y);p.advance(p.now);return true;}
  d::StripeSink sink(){return {this,write,nullptr,lease};}
};
std::string_view expected;
void oracle(d::Canvas& c,const d::View&){c.text({10,160,300,18},expected,d::kAmber);}
void stop_oracle(d::Canvas& c,const d::View&){c.fill({0,40,320,29},d::kRed);c.text({8,45,304,18},"STOP",d::kBackground,2);}
void check_region(const Pixels& actual,std::string_view text){
  Pixels ref; d::StripeBuffer stripe; Snapshot base; d::Pages pages{oracle}; expected=text;
  assert(d::render_frame({&base},pages,stripe,ref.sink()));
  for(int y=160;y<178;++y)for(int x=10;x<310;++x)if(actual.px[y*320+x]!=ref.px[y*320+x]){
    std::fprintf(stderr,"R: attendu '%.*s', pixel %d,%d\n",int(text.size()),text.data(),x,y);std::abort();}
}
using Buffer=std::array<uint8_t,kMaxCobsBytes+1>;
// Reprise de probe_pixels.cpp : le refus vient du panneau, pas du renderer.
void partial_pixels(){
  Snapshot stop; stop.reason=Reason::Stop;stop.flags=2;stop.validity=1;
  d::StripeBuffer stripe;
  const d::SnapshotView fault{&stop,nullptr,wire::DatedNotice{ImuNotice::SensorFault,160000}};
  Pixels panel; panel.advance(159999);
  auto sink=panel.sink();
  sink.write=[](void* u,int y,const d::Color* b,size_t n){
    return y<d::kHeight-d::kStripeRows && Pixels::write(u,y,b,n);
  };
  assert(!d::render_frame(fault,{},stripe,sink));
  check_region(panel,"Défaut capteur");
  panel.advance(160000); // ni trame ni rendu de secours
  check_region(panel,"");

  for(int mode=0;mode<3;++mode){
    Pixels old; old.advance(159999);
    assert(d::render_frame(fault,{},stripe,old.sink()));
    check_region(old,"Défaut capteur");
    auto early=old.sink();
    early.write=[](void*,int,const d::Color*,size_t){return false;};
    d::SnapshotView next{nullptr}; // station indisponible
    if(mode==1)next={&stop,nullptr,wire::DatedNotice{ImuNotice::CalibrationRequired,200000}};
    if(mode==2)early.write=nullptr;
    assert(!d::render_frame(next,{},stripe,early));
    old.advance(160000);
    check_region(old,""); // une nouvelle échéance ne peut prolonger les anciens pixels
  }
  Pixels refusing; refusing.advance(159999); sink=refusing.sink();
  sink.notice_deadline=[](void*,std::optional<uint64_t>){return false;};
  assert(d::render_frame(fault,{},stripe,sink));
  check_region(refusing,"État inconnu");
}
wire::RadioObservation radio(wire::RadioObservation f,Direction dir){Buffer b;auto n=wire::encode(f,dir,{b.data(),b.size()}).value.value();
  assert(wire::Codec{}.decode_radio({b.data(),n},dir).error==Reject::Type);
  auto result=wire::radio_observation({b.data(),n},dir).value.value(); b[8]^=1;
  assert(wire::radio_observation({b.data(),n},dir).error==Reject::Crc);return result;}
wire::UartObservation uart(wire::UartObservation f,Direction dir){Buffer b;auto n=wire::encode(f,dir,{b.data(),b.size()}).value.value();
  assert(b[n-1]==0);assert(wire::Codec{}.decode_uart({b.data(),n-1},dir).error==Reject::Type);
  return wire::uart_observation({b.data(),n-1},dir).value.value();}
UartFrame roundtrip(Snapshot snap){
  UartFrame f{{UartType::Snapshot,1,3,42},snap};Buffer b;wire::Codec codec;
  auto n=codec.encode_uart(f,Direction::StationToCyd,{b.data(),b.size()}).value.value();
  return codec.decode_uart({b.data(),n-1},Direction::StationToCyd).value.value();}
UartFrame snapshot(const safety::CarOutput& out){Snapshot snap; snap.flags=2;snap.validity=1;snap.car_state=out.safety.state;
  snap.reason=out.safety.reason;snap.car_fault=out.safety.fault_mask;snap.wheel_range_deg=270;
  return roundtrip(snap);}

// Oracle RGB565 adapté de pixel_review.cpp : Canvas dessine la référence dans le corps libre.
void check_text(const Pixels& panel,d::Rect r,std::string_view text,unsigned scale=1,bool chrome=false){
  static d::Rect ref_rect; static unsigned ref_scale; static bool on_panel;
  ref_rect={r.x,48,r.w,r.h};ref_scale=scale;on_panel=chrome;expected=text;
  d::Pages pages{[](d::Canvas& c,const d::View&){
    if(on_panel)c.fill(ref_rect,d::kPanel);
    c.text(ref_rect,expected,d::kWhite,ref_scale);
  }};
  Pixels ref; Snapshot base; d::StripeBuffer stripe;
  assert(d::render_frame({&base},pages,stripe,ref.sink()));
  for(int i=0;i<r.h;++i){auto row=panel.px.begin()+320*(r.y+i)+r.x;
    assert(std::equal(row,row+r.w,ref.px.begin()+320*(ref_rect.y+i)+r.x));}
}
void review_pixels(bool reason){
  Pixels panel; d::StripeBuffer stripe;
  for(bool stop:{false,true})for(bool valid:{true,false})for(bool sensor:{true,false}){
    Snapshot s; s.wheel_range_deg=270;s.validity=valid;s.car_state=valid?State::Armed:State::Unknown;
    s.ui_mode=unsigned(d::UiMode::Fault);s.reason=Reason::Imu;
    if(stop)s.local_fault=unsigned(Fault::StopGt);
    for(bool radio_ok:{true,false}){ // transition sur le même panneau ; seul RADIO_OK change
      s.flags=radio_ok?2:0;
      auto frame=roundtrip(s);const auto& snap=std::get<Snapshot>(frame.payload);
      const auto notice=wire::DatedNotice{sensor?ImuNotice::SensorFault:ImuNotice::Unknown,160000};
      assert(d::render_frame({&snap,nullptr,notice},{},stripe,panel.sink()));
      if(reason) check_text(panel,{10,48,300,18},stop?"Arrêt demandé":"Défaut IMU",2);
      else {
        check_text(panel,{100,76,138,9},!radio_ok?"État inconnu":valid?"ARMÉ":"--");
        check_region(panel,radio_ok && valid && sensor?"Défaut capteur":"État inconnu");
      }
    }
  }
  if(!reason)for(bool degraded:{false,true})for(bool radio_ok:{true,false}){
    Snapshot s;s.wheel_range_deg=270;s.validity=1;s.car_state=State::Armed;s.flags=radio_ok?2:0;
    if(degraded){s.operating_mode=OperatingMode::DegradedCyd;s.live_adjustment_flags=8;}
    auto frame=roundtrip(s);
    assert(d::render_frame({&std::get<Snapshot>(frame.payload)},{},stripe,panel.sink()));
    if(degraded)check_text(panel,{100,76,138,9},radio_ok?"ARMÉ":"État inconnu");
    else check_text(panel,{128,9,54,9},radio_ok?"ARMÉ":"--",1,true);
  }
}

enum class Case { Empty,Crc,Timeout,NoSample,BeforeProbe,Ambiguous,Nominal };
void run(Case test,std::string_view label){
  Bus bus; imu::Lsm6dsox driver(bus);imu::Pipeline pipeline;imu::Calibration measurement;imu::Service imu(driver,pipeline,measurement);
  assert(imu.configure(0)==imu::Error::None);
  settings::test::MemoryNvs io;car::CarCalibrationStore store(io);CalibrationContext ctx{};ctx.identity_attested=true;ctx.attested_transform=imu::kIdentity;
  if(test==Case::Crc || test==Case::Timeout || test==Case::Nominal){settings::Blob b;
    ImuCalibrationV1 rec{ctx.current_identity,imu::kIdentity,{},{}};
    auto n=settings::CalibrationV1{}.encode_calibration({CalibrationKind::Imu,7,rec},ctx,{b.bytes.data(),80}).value.value();
    if(test!=Case::Nominal)b.bytes[n-1]^=1;
    io.durable["imu_a"]={b.bytes.begin(),b.bytes.begin()+n};
    if(test==Case::Nominal)assert(pipeline.install({CalibrationKind::Imu,7,rec},ctx));}
  if(test==Case::Ambiguous)ctx.identity_attested=false;
  store.load({},ctx);
  wire::NoticeSession session{1,2,3};wire::NoticeRelay relay(session);wire::NoticeWindow screen(session);car::NoticeSource source(2);
  auto p=uart(screen.begin(10000,1).value(),Direction::CydToStation);
  auto q=radio(relay.request(p).value(),Direction::StationToCar);
  // Independent vehicle clock. Nominal starts with a real settled pipeline.
  bus.regs[0x3a]=2;
  if(test==Case::Nominal)for(unsigned i=1;i<=800;++i){
    imu::RawSample t{{},{},5000ull*i,i,true,true,true};assert(imu.acquire(t,t.acquired_us,false)==imu::Error::None);}
  constexpr uint64_t received=4004000, now=4006000;
  bus.timeout=test==Case::Timeout;bus.regs[0x3a]=test==Case::NoSample?0:2;
  imu::RawSample timing{{},{},test==Case::BeforeProbe?received-1:received+1000,801,true,true,true};
  imu.acquire(timing,now,false);
  safety::CarState car; safety::CarInput input{};input.nc_clear=input.initialized=input.pwm_healthy=true;
  input.config_valid=store.config_check(CalibrationKind::Imu).validity==RecordValidity::Valid;
  input.imu_healthy=imu.imu_ready(now,false); assert(input.imu_healthy==(test==Case::Nominal));
  input.now_ms=14;input.session={true,1,2};input.command_health={true,true,14,14};
  if(test==Case::Timeout){input.command_received=input.command_accepted=true;input.received_ms=14;input.command.flags=kCommandStop|kCommandRun;}
  auto out=safety::car_step(car,input);assert(!out.command.run_allowed && !out.command.accelerator_permille);
  if(test==Case::Timeout)assert(out.safety.reason==Reason::Stop && out.safety.state==State::Failsafe);
  auto frame=snapshot(out);const auto& snap=std::get<Snapshot>(frame.payload);
  auto response=radio(source.observe(q,received,now,imu,store).value(),Direction::CarToStation);
  auto delivered=uart(relay.relay(response,42,19).value(),Direction::StationToCyd);
  assert(!relay.relay(response,42,20));assert(screen.accept(delivered,98000));
  Pixels panel;panel.advance(159999);d::StripeBuffer stripe;
  auto draw=[&](){assert(d::render_frame({&snap,nullptr,screen.view(frame,panel.now)},{},stripe,panel.sink()));};
  draw();check_region(panel,label);
  if(test==Case::Empty){
    Pixels unsupported;auto sink=unsupported.sink();sink.notice_deadline=nullptr;
    assert(d::render_frame({&snap,nullptr,screen.view(frame,panel.now)},{},stripe,sink));check_region(unsupported,"État inconnu");
    auto lost=screen;auto stale=frame;std::get<Snapshot>(stale.payload).local_fault|=unsigned(Fault::SessionLost);
    assert(!lost.view(stale,panel.now) && !lost.view(frame,panel.now));
    auto& link=std::get<Snapshot>(stale.payload);
    link.reason=Reason::Link; link.car_state=State::Armed;
    for(bool stop : {false,true}) {
      if(stop)link.local_fault|=unsigned(Fault::StopGt);
      assert(d::render_frame({&link,nullptr,screen.view(frame,panel.now)},{},stripe,panel.sink()));
      check_region(panel,"État inconnu");
      Pixels ref; Snapshot base; d::Pages pages{[](d::Canvas& c,const d::View& v){
        stop_oracle(c,v); c.text({100,76,138,9},"État inconnu",d::kWhite);
      }};
      assert(d::render_frame({&base},pages,stripe,ref.sink()));
      for(int y=76;y<85;++y)assert(std::equal(panel.px.begin()+320*y+100,panel.px.begin()+320*y+238,ref.px.begin()+320*y+100));
      if(stop)assert(std::equal(panel.px.begin(),panel.px.begin()+320*29,ref.px.begin()+320*40));
    }
    draw();
    auto replaced=screen; stale=frame;++stale.header.seq;
    assert(!replaced.view(stale,panel.now) && !replaced.accept(delivered,panel.now));
  }
  if(test==Case::Timeout){Pixels ref;Snapshot base;d::Pages pages{stop_oracle};
    assert(d::render_frame({&base},pages,stripe,ref.sink()));
    assert(std::equal(panel.px.begin(),panel.px.begin()+320*29,ref.px.begin()+320*40));
    input.imu_healthy=input.config_valid=true;input.command.flags=kCommandRun;
    for(unsigned t=15;t<=615;++t){input.now_ms=input.received_ms=t;input.command_health={true,true,t,t};auto stopped=safety::car_step(car,input);
      assert(stopped.safety.state!=State::Armed && !stopped.command.run_allowed && !stopped.command.accelerator_permille);}}
  assert(!screen.accept(delivered,159999));panel.advance(160000); // no RX, render or safety tick
  if(test==Case::Timeout || test==Case::Empty || test==Case::Crc)check_region(panel,"");
  assert(!screen.accept(delivered,160000));draw();check_region(panel,test==Case::Nominal?"":"État inconnu");
}
}
int main(int argc,char** argv){if(argc==2){review_pixels(std::string_view(argv[1])=="reason");return 0;}
  partial_pixels();run(Case::Empty,"Calibration obligatoire");run(Case::Crc,"Calibration obligatoire");
  run(Case::Timeout,"Défaut capteur");run(Case::NoSample,"État inconnu");run(Case::BeforeProbe,"État inconnu");
  run(Case::Ambiguous,"État inconnu");run(Case::Nominal,"");}
