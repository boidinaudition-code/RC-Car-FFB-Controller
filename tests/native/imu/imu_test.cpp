#include "imu/calibration.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <deque>
using namespace rc::imu;
#include "fixtures.hpp"
namespace c=rc::contracts;
#define CHECK(x) do {if(!(x)){std::cerr<<__LINE__<<": " #x "\n";std::exit(1);}}while(false)
RawSample raw(std::uint32_t n, Vec a={0,0,kGravity}, Vec w={}) {return {a,w,1000000+static_cast<std::uint64_t>(n)*1000000/208,n,true,true,true};}
struct Bus: I2c {
  std::array<std::uint8_t,256> regs{};std::deque<std::array<std::uint8_t,7>> fifo{};
  Error error{Error::None};bool stuck{},mismatch{};
  Bus(){regs[15]=0x6c;}
  Error read(std::uint8_t reg,std::uint8_t* out,std::size_t n,unsigned timeout) override {
    CHECK(timeout==1);if(error!=Error::None)return error;
    if(reg==0x78){CHECK(n==7&&!fifo.empty());auto word=fifo.front();fifo.pop_front();std::copy(word.begin(),word.end(),out);}
    else for(std::size_t i=0;i<n;++i)out[i]=regs[reg+i];
    if(reg==0x10&&mismatch)out[0]=0;
    return Error::None;
  }
  Error write(std::uint8_t reg,std::uint8_t v,unsigned timeout) override {
    CHECK(timeout==1);if(error!=Error::None)return error;regs[reg]=(reg==0x12&&v==1&&!stuck)?0:v;return Error::None;
  }
  void pair(unsigned ctr=0, int z=2049) {
    regs[0x3a]=2;fifo.push_back({static_cast<std::uint8_t>((1<<3)|(ctr<<1)),0,0,0,0,0,0});
    fifo.push_back({static_cast<std::uint8_t>((2<<3)|(ctr<<1)),0,0,0,0,static_cast<std::uint8_t>(z&255),static_cast<std::uint8_t>((z>>8)&255)});
  }
};
void driver_tests() {
  Bus bus;Lsm6dsox d(bus);RawSample out;
  CHECK(d.read_pair(raw(0),out)==Error::Configuration);CHECK(d.configure()==Error::None);
  CHECK(bus.regs[0x10]==0x54&&bus.regs[0x11]==0x5c&&bus.regs[9]==0x55);
  bus.pair();CHECK(d.read_pair(raw(0),out)==Error::None);CHECK(std::abs(out.accel[2]-2049*0.000488*kGravity)<1e-10);
  bus.pair(2);CHECK(d.read_pair(raw(1),out)==Error::Fifo);CHECK(!out.healthy);
  CHECK(d.configure()==Error::None);bus.regs[0x3b]=0x40;CHECK(d.read_pair(raw(2),out)==Error::Fifo);CHECK(d.overruns()==1);bus.regs[0x3b]=0;
  CHECK(d.configure()==Error::None);bus.pair(0,32767);CHECK(d.read_pair(raw(0),out)==Error::Saturation);
  Bus wrong;wrong.regs[15]=0;Lsm6dsox wrong_d(wrong);CHECK(wrong_d.configure()==Error::Identity);
  Bus timeout;timeout.stuck=true;Lsm6dsox timeout_d(timeout);CHECK(timeout_d.configure()==Error::Timeout);
  for(auto error:{Error::Io,Error::Timeout}) {Bus b;b.error=error;Lsm6dsox x(b);CHECK(x.configure()==error);}
  Bus mismatch;mismatch.mismatch=true;Lsm6dsox mismatch_d(mismatch);CHECK(mismatch_d.configure()==Error::Configuration);
  Bus b;Lsm6dsox x(b);CHECK(x.configure()==Error::None);b.error=Error::Timeout;CHECK(x.read_pair(raw(0),out)==Error::Timeout);CHECK(!out.healthy);
}
void gravity_oracles() {
  unsigned checks=0;
  for(unsigned axis=0;axis<3;++axis) for(int sign:{-1,1}) {
    Vec n{},f{};n[axis]=sign;f[axis]=sign*kGravity;const auto o=gravity_step(n,f,{},1.0/208);CHECK(o&&std::abs(norm(o->acceleration)-kOracleStationaryResidual[checks])<1e-10);++checks;
    std::cout<<"stationary_axis_"<<axis<<"_"<<sign<<" PASS\n";
  }
  auto o=gravity_step({0,0,1},{2,0,kGravity},{},1.0/208);CHECK(o&&!o->corrected&&norm(Vec{o->acceleration[0]-kOracleLongitudinal[0],o->acceleration[1]-kOracleLongitudinal[1],o->acceleration[2]-kOracleLongitudinal[2]})<1e-10);++checks;
  o=gravity_step({0,0,1},{0,2,kGravity},{},1.0/208);CHECK(o&&!o->corrected&&norm(Vec{o->acceleration[0]-kOracleLateral[0],o->acceleration[1]-kOracleLateral[1],o->acceleration[2]-kOracleLateral[2]})<1e-10);++checks;
  Vec n{0,0,1};double max_error=0;
  for(unsigned k=1;k<=416;++k){const double th=0.6*k/208;o=gravity_step(n,{0,kGravity*std::sin(th),kGravity*std::cos(th)},{0.6,0,0},1.0/208);CHECK(o);n=o->up;max_error=std::max(max_error,norm(o->acceleration));}
  CHECK(std::abs(max_error-kOracleRollResidual)<1e-10);++checks;
  CHECK(!gravity_step({0,0,1},{std::numeric_limits<double>::quiet_NaN(),0,kGravity},{},1.0/208));++checks;
  CHECK(!gravity_step({0,0,1},{0,0,kGravity},{},0.015));++checks;
  CHECK(checks==kOracleChecks);std::cout<<"11 gravity oracles PASS, roll residual="<<max_error<<"\n";
}
void filter_tests() {
  const double frequencies[]{8,12,25,40,60},expected[]{-0.158,-3.010,-26.835,-46.076,-67.434};
  for(unsigned f=0;f<5;++f) {
    AntiAlias filter;double in=0,out=0;
    for(unsigned n=0;n<208*20;++n){const double x=std::sin(2*kPi*frequencies[f]*n/208);auto a=filter.accel({x,0,0});auto w=filter.gyro({0,x,0});CHECK(a[1]==0&&a[2]==0&&w[0]==0&&w[2]==0);CHECK(std::abs(a[0]-w[1])<1e-14);if(n>=208*10){in+=x*x;out+=a[0]*a[0];}}
    const auto db=10*std::log10(out/in);CHECK(std::abs(db-expected[f])<0.002);
  }
}
void pipeline_tests() {
  Pipeline p;c::ImuCalibrationV1 rec{};rec.transform=kIdentity;c::CalibrationContext ctx{};ctx.identity_attested=true;ctx.attested_transform=kIdentity;
  CHECK(!p.reading(0).sample.valid);CHECK(p.calibration(rec,ctx));
  for(unsigned i=0;i<624;++i)CHECK(!p.initialize_flat(raw(i)));
  CHECK(p.initialize_flat(raw(624)));
  for(unsigned i=625;i<666;++i) CHECK(!p.process(raw(i)));
  CHECK(p.process(raw(666)));CHECK(p.reading(raw(666).acquired_us+14999).sample.valid);
  auto d=diagnostic(p,raw(666).acquired_us,3);CHECK(d.wire_values&&d.fifo_overruns==3);
  Capture capture;CHECK(!capture.begin(0,11,true));CHECK(!capture.begin(0,1,false));CHECK(capture.begin(raw(666).acquired_us,1,true));
  CHECK(capture.take(p,raw(666).acquired_us,0,true));CHECK(!capture.take(p,raw(666).acquired_us+1,0,true));
  CHECK(!p.reading(raw(666).acquired_us+15000).sample.valid);CHECK(!p.process(raw(668)));
  ctx.invalidation_marker=true;CHECK(!p.calibration(rec,ctx));ctx.invalidation_marker=false;
  rec.transform={-1,0,0,0,1,0,0,0,1};CHECK(!p.calibration(rec,ctx));
  auto s=raw(0);s.accel[0]=0.98*16*kGravity;CHECK(sample_error(s)==Error::Saturation);s=raw(0);s.cadence_qualified=false;CHECK(sample_error(s)==Error::Configuration);
}
static Calibration cal;
unsigned seq=0;
MeasurementStatus feed(const RawSample& s) { return cal.feed(s,s.acquired_us); }
bool capture(unsigned step) { return cal.capture(step,raw(seq).acquired_us); }
c::ImuPhase block(Vec a, Vec w={},unsigned count=626) {
  c::ImuPhase phase{};for(unsigned i=0;i<count;++i)phase=feed(raw(seq++,a,w)).phase;return phase;
}
void six_faces() {
  seq=0;CHECK(cal.start(kIdentity,{},true));CHECK(!capture(3));
  for(unsigned step=2;step<=7;++step){CHECK(capture(step));CHECK(!capture(step));CHECK(block(directions[step-2])==c::ImuPhase::Wait);}
  CHECK(cal.status().step==8&&cal.status().accepted_faces==63);CHECK(!cal.candidate());
}
void calibration_tests() {
  CHECK(!proper_rotation({-1,0,0,0,1,0,0,0,1}));CHECK(!cal.start(kIdentity,{},false));
  CHECK(cal.start(kIdentity,{},true));CHECK(capture(2));CHECK(block(directions[1],{},1)==c::ImuPhase::Retry);CHECK(cal.status().progress_pct==0);
  six_faces();CHECK(capture(8));CHECK(block(directions[0])==c::ImuPhase::Capturing);CHECK(!cal.candidate());CHECK(block(directions[0])==c::ImuPhase::Wait);
  CHECK(capture(9));CHECK(block(directions[0])==c::ImuPhase::Capturing);
  CHECK(block(directions[0],{0,0,45*kPi/180},208)==c::ImuPhase::Capturing);
  CHECK(block(directions[0])==c::ImuPhase::Review);auto record=cal.candidate();CHECK(record&&record->transform==kIdentity);
  for(auto b:record->accel_bias_um_s2)CHECK(b==0);
  cal.cancel();CHECK(!cal.candidate());
  six_faces();CHECK(capture(8));block(directions[0]);CHECK(block(directions[0],{1.1*kPi/180,0,0},1)==c::ImuPhase::Retry);
  CHECK(capture(8));block(directions[0]);block(directions[0]);CHECK(capture(9));block(directions[0]);CHECK(block(directions[0],{0,0,2*kPi/180},106)==c::ImuPhase::Retry);
  // Missing sample even with dt <15ms must fail.
  seq=0;CHECK(cal.start(kIdentity,{},true));CHECK(capture(2));feed(raw(0));CHECK(feed(raw(2)).phase==c::ImuPhase::Retry);
  StaticWindow window;for(unsigned i=0;i<624;++i)CHECK(window.append(raw(i),kIdentity,{0,0,1})==c::ImuReason::None);
  CHECK(!window.complete());CHECK(window.append(raw(624),kIdentity,{0,0,1})==c::ImuReason::None);CHECK(window.complete());
}
void robustness_tests() {
  // Every proper signed mounting, with raw-frame bias, must survive the full
  // six-face + disjoint gyro + positive manual yaw path.
  unsigned mountings=0;std::array<int,3> perm{0,1,2};
  do {for(unsigned signs=0;signs<8;++signs) {
    Transform r{};for(unsigned i=0;i<3;++i)r[3*i+perm[i]]=(signs&(1u<<i))?-1:1;
    if(!proper_rotation(r))continue;
    Transform inverse{};for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)inverse[3*i+j]=r[3*j+i];
    const Vec bias{0.1,-0.08,0.04},gyro_bias{0.001,-0.002,0.003};
    seq=0;CHECK(cal.start(r,{},true));
    auto samples=[&](Vec f,Vec w,unsigned count) {
      f=transform_vector(inverse,f);w=transform_vector(inverse,w);
      for(unsigned i=0;i<3;++i){f[i]+=bias[i];w[i]+=gyro_bias[i];}
      c::ImuPhase phase{};for(unsigned n=0;n<count;++n)phase=feed(raw(seq++,f,w)).phase;return phase;
    };
    for(unsigned step=2;step<=7;++step){CHECK(capture(step));CHECK(samples(directions[step-2],{},625)==c::ImuPhase::Wait);}
    CHECK(capture(8));samples(directions[0],{},625);CHECK(samples(directions[0],{},625)==c::ImuPhase::Wait);
    CHECK(capture(9));samples(directions[0],{},625);samples(directions[0],{0,0,45*kPi/180},208);
    // Residual in the final 3s block is permitted and must not extend the
    // movement/reverse integral beyond its first sample t1.
    CHECK(samples(directions[0],{0,0,-0.5*kPi/180},625)==c::ImuPhase::Review);
    const auto record=cal.candidate();CHECK(record&&record->transform==r);
    CHECK(record->accel_bias_um_s2[0]==100000&&record->accel_bias_um_s2[1]==-80000&&record->accel_bias_um_s2[2]==40000);
    CHECK(record->gyro_bias_urad_s[0]==1000&&record->gyro_bias_urad_s[1]==-2000&&record->gyro_bias_urad_s[2]==3000);++mountings;
  }}while(std::next_permutation(perm.begin(),perm.end()));
  CHECK(mountings==24);
  AcquisitionClock clock;CHECK(clock.extend(0xfffffff0u)==0xfffffff0ull);CHECK(clock.extend(0x10u)==0x100000010ull);CHECK(!clock.extend(0x10u));
  AcquisitionClock backwards;CHECK(backwards.extend(100));CHECK(!backwards.extend(99));
  seq=0;CHECK(cal.start(kIdentity,{},true));CHECK(capture(2));CHECK(cal.tick(raw(0).acquired_us+15000,true).phase==c::ImuPhase::Retry);
  CHECK(capture(2));auto old=raw(0);CHECK(cal.feed(old,old.acquired_us+15000).phase==c::ImuPhase::Retry);
  CHECK(capture(2));CHECK(cal.tick(raw(0).acquired_us,false).phase==c::ImuPhase::Cancelled);CHECK(!cal.candidate());
  // Maximum vector deviation, not independent per-axis tolerances or RMS.
  StaticWindow window;
  for(unsigned i=0;i<624;++i)CHECK(window.append(raw(i),kIdentity,{0,0,1})==c::ImuReason::None);
  CHECK(window.append(raw(624,{0.2,0.2,kGravity}),kIdentity,{0,0,1})==c::ImuReason::Moving);
  // Strict independent residual: equality at 1 degree/s is a rejection.
  window.reset();CHECK(window.append(raw(0,{0,0,kGravity},{kPi/180,0,0}),kIdentity,{0,0,1},{},Vec{})==c::ImuReason::Moving);
  // Reversal and transverse motion cannot cancel each other through integration.
  six_faces();CHECK(capture(8));block(directions[0]);block(directions[0]);CHECK(capture(9));block(directions[0]);block(directions[0],{0,0,45*kPi/180},100);
  CHECK(block(directions[0],{0,0,-kPi/180},1)==c::ImuPhase::Retry);
  six_faces();CHECK(capture(8));block(directions[0]);block(directions[0]);CHECK(capture(9));block(directions[0]);
  block(directions[0],{0.3,0,45*kPi/180},104);block(directions[0],{-0.3,0,45*kPi/180},104);
  CHECK(block(directions[0])==c::ImuPhase::Retry);
  std::cout<<"24 signed mountings, raw biases, residual/boundary/negative tests PASS\n";
}
int main(){driver_tests();gravity_oracles();filter_tests();pipeline_tests();calibration_tests();robustness_tests();std::cout<<"IMU driver/filter/pipeline/calibration PASS (synthetic only)\n";}
