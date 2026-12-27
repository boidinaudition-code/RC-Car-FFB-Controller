#include "imu_rig.hpp"
#include "proto_imu_fifo.hpp"
#include <deque>

namespace {
using Error=imu::Error;
std::uint64_t host_us;
std::uint64_t clock_us() { return host_us; }
struct MockBus final : imu::I2c {
  std::array<std::uint8_t,256> regs{};
  std::deque<std::array<std::uint8_t,7>> queue;
  std::uint32_t ticks{};
  MockBus() { regs[15]=0x6c; }
  Error read(std::uint8_t reg,std::uint8_t* out,std::size_t n,unsigned timeout) override {
    CHECK(timeout==1);
    if(reg==0x78) {
      CHECK(n==7 && !queue.empty());
      std::copy_n(queue.front().data(),n,out);
      queue.pop_front();
    } else std::copy_n(regs.data()+reg,n,out);
    return Error::None;
  }
  Error write(std::uint8_t reg,std::uint8_t value,unsigned timeout) override {
    CHECK(timeout==1);
    regs[reg]=(reg==0x12 && value==1)?0:value;
    return Error::None;
  }
  void put(unsigned i, unsigned delta=192) {
    host_us+=4800;
    ticks+=delta;
    auto tag=[i](unsigned id){return std::uint8_t((id<<3)|((i&3)<<1));};
    queue.push_back({tag(4),0,0,0,0,0,0x55});
    settings::put(queue.back().data()+1,ticks,4);
    queue.push_back({tag(1),0,0,0,0,0,0});
    queue.push_back({tag(2),0,0,0,0,0,8});
    regs[0x3a]=3;
    settings::put(regs.data()+0x40,ticks+10,4);
  }
};

void test_fifo() {
  for(unsigned test=0;test<7;++test) {
    MockBus bus;
    TimedFifo fifo(bus);
    imu::RawSample out{};
    host_us=100000;
    bus.ticks=UINT32_MAX-400;
    CHECK(fifo.configure()==Error::None);
    CHECK(fifo.start()==Error::None);
    CHECK(bus.regs[0x0a]==0x46 && bus.regs[0x19]==0x20);
    CHECK(fifo.next(clock_us,out)==Error::Stale && !out.healthy);
    for(unsigned i=0;i<34;++i) {
      bus.put(i);
      if(i<32) CHECK(fifo.next(clock_us,out)==Error::Warmup && !out.healthy);
      else {
        CHECK(fifo.next(clock_us,out)==Error::None && out.healthy);
        CHECK(out.acquired_us==host_us-297 && out.accel[2]>9.7 && out.accel[2]<9.9);
      }
    }
    bus.put(34,test==1 ? 960 : 192);
    switch(test) {
      case 0: bus.queue[1][0]^=2; break; // slot mismatch
      case 1: break; // 4 missing slots, ordinary TAG_CNT despite the gap
      case 2: bus.regs[0x3b]=0x40; break; // overrun
      case 3: bus.queue[0][6]=0x54; break; // BDR changed
      case 4: bus.queue[2][6]=0x7f; break; // rail
      case 5: settings::put(bus.regs.data()+0x40,bus.ticks+650,4); break; // too old
      case 6: settings::put(bus.regs.data()+0x40,bus.ticks-1,4); break; // future
    }
    CHECK(fifo.next(clock_us,out)!=Error::None && !out.healthy);
    CHECK(fifo.next(clock_us,out)==Error::Configuration);
  }
}

void test_transaction() {
  MockFlash flash;
  Rig first(flash);
  CHECK(first.request(1,ImuAction::Query,0,41));
  CHECK(first.status().phase==ImuPhase::RecordStatus && first.status().record_flags==0);
  first.through_review();
  CHECK(flash.commits==0);
  first.save();
  CHECK(first.status().phase==ImuPhase::Committed && first.status().request_id==10);
  CHECK(first.status().record_flags==1 && first.status().durable_revision==1);
  CHECK(first.request(10,ImuAction::Save,10));
  CHECK(!first.request(11,ImuAction::Save,10));
  CHECK(first.request(11,ImuAction::Query));
  CHECK(first.status().phase==ImuPhase::Committed && first.status().request_id==11);
  CHECK(first.request(12,ImuAction::Exit));
  CHECK(!first.request(1,ImuAction::Begin,1,44));
  CHECK(flash.commits==1);
  Rig restart(flash);
  CHECK(restart.request(1,ImuAction::Query,0,43));
  CHECK(restart.status().phase==ImuPhase::RecordStatus && restart.status().record_flags==1);
  Telemetry t{};
  t.validity=2;
  CHECK(!restart.service.frame().fill(t,restart.now));
  restart.feed(700);
  CHECK(restart.service.frame().fill(t,restart.now));
  CHECK(t.ax==0 && t.gz==0 && t.validity==35 && t.imu_age_ms==0);
  restart.feed(42,flat,imu::kPi/4);
  CHECK(restart.service.frame().fill(t,restart.now) && t.gz>400 && t.gz<500);
  CHECK(!restart.service.frame().fill(t,restart.now+14500));
  CHECK(t.validity==2 && t.imu_age_ms==0xffff && t.gz==0);
  restart.through_review();
  restart.save();
  CHECK(restart.status().phase==ImuPhase::Committed && restart.status().durable_revision==2);
  CHECK(flash.commits==2 && flash.slots.size()==2);
  Rig remounted(flash,imu_context(hw,"+Y-X+Z"));
  CHECK(remounted.request(1,ImuAction::Query));
  CHECK(remounted.status().record_flags==0 && !remounted.pipeline.calibrated());
}

void test_marker_wrap() {
  MockFlash flash;
  const auto kind=CalibrationKind::Imu;
  auto& previous=flash.slots["imu_a"];
  const auto encoded=settings::CalibrationV1{}.encode_calibration(
    {kind,UINT32_MAX,ImuCalibrationV1{hw,imu::kIdentity}},context,
    {previous.bytes.data(),previous.bytes.size()});
  CHECK(encoded.value);
  previous.size=*encoded.value;
  Rig first(flash);
  CHECK(first.pipeline.calibrated());
  const auto invalidate=first.store.request_invalidation(kind);
  CHECK(invalidate.value);
  for(unsigned i=0;i<12;++i) first.store.work();
  CHECK(first.store.poll(*invalidate.value).state==CommitState::Verified);
  Rig marked(flash);
  CHECK(!marked.pipeline.calibrated() && marked.request(1,ImuAction::Query,0,43));
  CHECK(marked.status().record_flags==2);
  marked.through_review();
  marked.save();
  CHECK(marked.status().phase==ImuPhase::Committed && marked.status().durable_revision==0);
  Rig reloaded(flash);
  CHECK(reloaded.pipeline.calibrated() && reloaded.request(1,ImuAction::Query));
  CHECK(reloaded.status().record_flags==1 && reloaded.status().durable_revision==0);
}

void test_stability() {
  // The bounding box can extend beyond the sphere without a single bad
  // sample. Such a window must fall back to the full per-sample check.
  for(double distance : {0.01,0.2,0.25,0.26}) {
    imu::WindowStats stats{};
    const imu::Vec samples[]={{distance,0,0},{-distance,0,0},{0,distance,0},{0,-distance,0}};
    for(unsigned i=0;i<4;++i) stats.add(samples[i],i==0);
    CHECK(stats.stable(samples,4,0.25)==(distance<=0.25));
  }
}

void test_failures() {
  MockFlash flash;
  Rig r(flash);
  CHECK(!imu_context({},"+X+Y+Z").identity_attested);
  CHECK(!imu_context(hw,"+X+Z+Y").identity_attested);
  CHECK(!imu_context(hw,"+X+Y+Y").identity_attested);
  CHECK(!imu_context(hw,"").identity_attested);
  CHECK(r.request(1,ImuAction::Begin,1));
  CHECK(r.status().reason==ImuReason::Sensor);
  r.service.withdraw();
  r.begin();
  CHECK(r.request(2,ImuAction::Capture,2));
  r.feed(2,{0,0,-imu::kGravity});
  CHECK(r.status().phase==ImuPhase::Retry);
  CHECK(r.request(3,ImuAction::Capture,2));
  CHECK(r.request(3,ImuAction::Cancel));
  CHECK(r.status().reason==ImuReason::InvalidRequest);
  r.service.withdraw();
  r.begin();
  r.feed(12500);
  CHECK(r.status().phase==ImuPhase::Cancelled && r.status().reason==ImuReason::Timeout);
  r.service.withdraw();
  r.through_review();
  CHECK(r.service.last_raw_us() && r.now-r.service.last_raw_us()<15000);
  r.service.tick(r.now+15000);
  CHECK(!r.service.last_raw_us());
  CHECK(r.status().reason==ImuReason::Sensor);
  CHECK(!r.request(10,ImuAction::Save,10));
  r.service.withdraw();
  r.through_review();
  CHECK(r.request(10,ImuAction::Save,10));
  r.service.withdraw();
  r.service.work(r.now);
  CHECK(flash.commits==0 && !r.service.status());
  r.through_review();
  CHECK(r.request(10,ImuAction::Save,10));
  r.service.work(r.now);
  r.service.withdraw();
  for(unsigned i=0;i<10 && r.service.writing();++i) r.service.work(r.now);
  CHECK(!r.service.writing() && !r.service.status());
  r.through_review();
  flash.bad_readback=true;
  r.save();
  CHECK(r.status().phase==ImuPhase::Error && r.status().reason==ImuReason::SaveFailed);
  CHECK(!r.pipeline.calibrated() && r.status().record_flags==0);
}
} // namespace

int main() {
  test_fifo();
  test_stability();
  test_transaction();
  test_marker_wrap();
  test_failures();
  std::cout << "Prototype IMU FIFO, calibration, persistence and telemetry PASS (synthetic)\n";
}
