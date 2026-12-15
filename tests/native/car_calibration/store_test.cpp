#include "car_calibration_store.hpp"
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using namespace rc::contracts;
using namespace rc::car;
struct MemoryIo : rc::settings::BlobIo {
  std::map<std::string,std::vector<std::uint8_t>> data;
  bool fail{}; unsigned calls{};
  rc::settings::IoRead read(const char* key,MutableBytes b) override {
    ++calls; if(fail) return {rc::settings::IoStatus::Error,0};
    const auto i=data.find(key); if(i==data.end()) return {rc::settings::IoStatus::Absent,0};
    if(i->second.size()>b.size) return {rc::settings::IoStatus::Error,i->second.size()};
    std::copy(i->second.begin(),i->second.end(),b.data); return {rc::settings::IoStatus::Ok,i->second.size()};
  }
  bool write(const char* key,Bytes b) override { ++calls; data[key]={b.data,b.data+b.size}; return !fail; }
  bool commit() override { ++calls; return !fail; }
};
CalibrationContext context() {
  CalibrationContext c{}; c.identity_attested=true; c.current_identity.bytes.fill(1);
  c.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1}; return c;
}
rc::settings::Blob record(std::uint32_t rev) {
  ImuCalibrationV1 p{}; p.hardware=context().current_identity; p.transform=*context().attested_transform;
  rc::settings::Blob b{}; rc::settings::CalibrationV1 codec;
  const auto r=codec.encode_calibration({CalibrationKind::Imu,rev,p},context(),{b.bytes.data(),b.bytes.size()});
  assert(r.value); b.size=*r.value; return b;
}
void finish(CarCalibrationStore& s,CommitHandle h) {
  for(int n=0;n<12 && s.poll(h).state==CommitState::Pending;++n) s.work();
  assert(s.poll(h).state==CommitState::Verified);
}
int main() {
  MemoryIo io; CarCalibrationStore s(io); s.load(context(),context());
  assert(s.config_check(CalibrationKind::Vehicle).validity==RecordValidity::Absent);
  assert(s.config_check(CalibrationKind::Imu).validity==RecordValidity::Absent);
  auto b=record(1); const auto calls=io.calls;
  auto h=s.request_commit(CalibrationKind::Imu,b.view()); assert(h.value);
  assert(io.calls==calls); // request/poll/config never perform I/O
  assert(s.poll(*h.value).state==CommitState::Pending && io.calls==calls);
  finish(s,*h.value); assert(s.config_check(CalibrationKind::Imu).revision==1);
  auto inv=s.request_invalidation(CalibrationKind::Imu); assert(inv.value); finish(s,*inv.value);
  assert(s.config_check(CalibrationKind::Imu).marker_present);
  // Coupure à chacune des six frontières remplacement/clôture, puis corruption.
  const auto invalidated_image=io.data;
  for(int cut=0;cut<=6;++cut) {
    MemoryIo power; power.data=invalidated_image; CarCalibrationStore pending(power); pending.load(context(),context());
    const auto next=pending.request_commit(CalibrationKind::Imu,record(2).view()); assert(next.value);
    for(int phase=0;phase<cut;++phase) pending.work();
    assert(pending.poll(*next.value).state==(cut==6?CommitState::Verified:CommitState::Pending));
    CarCalibrationStore restart(power); restart.load(context(),context());
    auto c=restart.config_check(CalibrationKind::Imu);
    assert(c.validity!=RecordValidity::Valid || c.revision==2);
    for(const char* key:{"imu_a","imu_b"}) {
      auto found=power.data.find(key); if(found==power.data.end()) continue;
      rc::settings::CalibrationV1 codec;
      const auto decoded=codec.decode_calibration({found->second.data(),found->second.size()},CalibrationKind::Imu,context());
      if(decoded.value && decoded.value->revision==2) found->second[15]^=1;
    }
    CarCalibrationStore damaged(power); damaged.load(context(),context());
    assert(damaged.config_check(CalibrationKind::Imu).validity!=RecordValidity::Valid);
  }
  b=record(2); auto replacement=s.request_commit(CalibrationKind::Imu,b.view()); assert(replacement.value);
  for(int n=0;n<3;++n) s.work(); // blob write/commit/read only: not COMMITTED
  assert(s.poll(*replacement.value).state==CommitState::Pending);
  assert(s.config_check(CalibrationKind::Imu).marker_present);
  finish(s,*replacement.value);
  auto done=s.poll(*replacement.value); assert(done.verified_revision==2);
  assert(!s.config_check(CalibrationKind::Imu).marker_present);
  // Reboot and corruption of replacement must never resurrect invalidated rev1.
  CarCalibrationStore boot(io); boot.load(context(),context());
  assert(boot.config_check(CalibrationKind::Imu).revision==2);
  io.data["imu_b"][15]^=1;
  CarCalibrationStore corrupt(io); corrupt.load(context(),context());
  assert(corrupt.config_check(CalibrationKind::Imu).validity!=RecordValidity::Valid);
  assert(s.poll({999}).state==CommitState::Failed);
  assert(!s.request_commit(CalibrationKind::Wheel,b.view()).value);
  // Invalid kind never reaches the NVS adapter, including native error paths.
  CarBlobIo nvs; assert(!nvs.open()); assert(!nvs.write("ordinary_v2_a",b.view()));
  assert(CarBlobIo::allowed_key("imu_invalid") && !CarBlobIo::allowed_key("ffb_cap_a"));
  MemoryIo car_io; CarCalibrationStore car(car_io); car.load(context(),context());
  VehicleCalibrationV1 vehicle{}; vehicle.hardware=context().current_identity;
  vehicle.servo_left_us=1200; vehicle.servo_center_us=1500; vehicle.servo_right_us=1700;
  vehicle.esc_neutral_us=1470; vehicle.esc_forward_limit_us=1970; vehicle.local_cap_pct=10; vehicle.pwm_hz=50;
  rc::settings::CalibrationV1 common; std::array<std::uint8_t,80> vehicle_bytes{};
  auto encoded=common.encode_calibration({CalibrationKind::Vehicle,1,vehicle},context(),{vehicle_bytes.data(),vehicle_bytes.size()});
  assert(encoded.value);
  auto vehicle_handle=car.request_commit(CalibrationKind::Vehicle,{vehicle_bytes.data(),*encoded.value}); assert(vehicle_handle.value);
  finish(car,*vehicle_handle.value);
  assert(car.config_check(CalibrationKind::Vehicle).validity==RecordValidity::Valid && car.config_check(CalibrationKind::Vehicle).revision==1);
  assert(car.config_check(CalibrationKind::Imu).validity==RecordValidity::Absent);
  MemoryIo broken; CarCalibrationStore uncertain(broken); uncertain.load(context(),context());
  auto bad=uncertain.request_commit(CalibrationKind::Imu,record(1).view()); assert(bad.value);
  broken.fail=true; uncertain.work();
  assert(uncertain.poll(*bad.value).state==CommitState::Uncertain);
}
