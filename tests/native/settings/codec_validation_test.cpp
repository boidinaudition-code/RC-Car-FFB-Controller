#include "settings/codecs.hpp"
#include <cassert>
using namespace rc::settings;
int main() {
  CalibrationV1 codec; CalibrationContext c{}; c.identity_attested=true; c.confirmed_range_deg=270;
  c.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1};
  std::array<std::uint8_t,80> b{};
  WheelCalibrationV1 w{{},270,INT32_MIN,0,INT32_MAX,false,2};
  CalibrationRecord r{CalibrationKind::Wheel,0xffffffffu,w};
  auto n=codec.encode_calibration(r,c,{b.data(),b.size()}); assert(n.value);
  assert(codec.decode_calibration({b.data(),*n.value},CalibrationKind::Wheel,c).value);
  auto bad=c; bad.identity_attested=false; assert(!codec.decode_calibration({b.data(),*n.value},CalibrationKind::Wheel,bad).value);
  bad=c; bad.confirmed_range_deg=360; assert(!codec.decode_calibration({b.data(),*n.value},CalibrationKind::Wheel,bad).value);
  bad=c; bad.invalidation_marker=true; assert(!codec.decode_calibration({b.data(),*n.value},CalibrationKind::Wheel,bad).value);
  for(std::size_t len=0;len<*n.value;++len) assert(!codec.decode_calibration({b.data(),len},CalibrationKind::Wheel,c).value);
  w.center=INT32_MIN; r.payload=w; assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  r.kind=CalibrationKind::Pedals; r.payload=PedalCalibrationV1{{},INT32_MIN,INT32_MAX,INT32_MAX,INT32_MIN,3};
  assert(codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  r.payload=PedalCalibrationV1{}; assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  r.kind=CalibrationKind::Vehicle;
  r.payload=VehicleCalibrationV1{{},1800,1500,1300,1500,2000,1000,BrakeMode::QualifiedNoReverse,20,50};
  assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  c.evidence_approved=true; assert(codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  auto v=std::get<VehicleCalibrationV1>(r.payload); v.local_cap_pct=21; r.payload=v;
  assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  r.kind=CalibrationKind::Imu; ImuCalibrationV1 imu{}; imu.transform=*c.attested_transform; r.payload=imu;
  assert(codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  imu.transform[0]=-1; r.payload=imu; assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  imu.transform={0,-1,0,1,0,0,0,0,1}; r.payload=imu; assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  c.attested_transform=imu.transform; assert(codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  r.kind=CalibrationKind::FfbCap; FfbCapCalibrationV1 cap{}; cap.cap_permille=55; r.payload=cap;
  assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value); // approval bool sans digest ne suffit pas
  cap.evidence_digest.bytes[0]=1; r.payload=cap; assert(codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  c.evidence_approved=false; assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  cap.cap_permille=155; r.payload=cap; assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  cap.cap_permille=50; r.payload=cap; assert(codec.encode_calibration(r,c,{b.data(),b.size()}).value);
  r.kind=static_cast<CalibrationKind>(0); assert(!codec.encode_calibration(r,c,{b.data(),b.size()}).value);
}
