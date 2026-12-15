#include "settings/codecs.hpp"
#include <cstdlib>
#include <iostream>
using namespace rc::settings;
namespace {
void check(bool ok, const char* label) {
  if(!ok) {std::cerr << label << '\n'; std::exit(1);}
}
using Buffer=std::array<std::uint8_t,81>;
const std::array<std::int8_t,9> identity{1,0,0,0,1,0,0,0,1};
void refresh_crc(Buffer& b, std::size_t n) {put(b.data()+n-2,crc16({b.data(),n-2}),2);}
void rejected(const CalibrationRecord& r, const Buffer& b, std::size_t n,
              const CalibrationContext& c, Reject expected, const char* label) {
  CalibrationV1 codec;
  const auto decoded=codec.decode_calibration({b.data(),n},r.kind,c);
  check(decoded.error==expected && !decoded.value,label);
  Buffer out{}; out.fill(0xa5); const auto before=out;
  const auto encoded=codec.encode_calibration(r,c,{out.data(),out.size()});
  check(encoded.error==expected && !encoded.value && out==before,label);
}
void wire_tests(const CalibrationRecord& r, const CalibrationContext& c) {
  CalibrationV1 codec; Buffer b{};
  const auto encoded=codec.encode_calibration(r,c,{b.data(),b.size()});
  check(encoded.error==Reject::None && encoded.value.has_value(),"positive encode");
  const auto n=*encoded.value;
  const auto decoded=codec.decode_calibration({b.data(),n},r.kind,c);
  check(decoded.error==Reject::None && decoded.value && decoded.value->revision==r.revision,
        "positive decode");
  Buffer roundtrip{};
  const auto again=codec.encode_calibration(*decoded.value,c,{roundtrip.data(),roundtrip.size()});
  check(again.value==encoded.value && roundtrip==b,"positive exact roundtrip");
  auto bad=c; bad.identity_attested=false;
  rejected(r,b,n,bad,Reject::Identity,"identity attestation");
  bad=c; bad.current_identity.bytes[31]^=1;
  rejected(r,b,n,bad,Reject::Identity,"identity mismatch");
  bad=c; bad.invalidation_marker=true;
  rejected(r,b,n,bad,Reject::Validity,"invalidation marker");
  rejected(r,b,n,CalibrationContext{},Reject::Identity,"absent context");
  const auto reject_wire=[&](const Buffer& bytes,std::size_t size,Reject expected,const char* label) {
    const auto result=codec.decode_calibration({bytes.data(),size},r.kind,c);
    check(result.error==expected && !result.value,label);
  };
  for(std::size_t size=0;size<n;++size) reject_wire(b,size,Reject::Length,"truncated wire");
  reject_wire(b,n+1,Reject::Length,"oversized wire");
  auto result=codec.decode_calibration({nullptr,n},r.kind,c);
  check(result.error==Reject::Length && !result.value,"null input");
  for(std::size_t size=0;size<n;++size) {
    Buffer out{};out.fill(0xa5); const auto before=out;
    const auto e=codec.encode_calibration(r,c,{out.data(),size});
    check(e.error==Reject::Length && !e.value && out==before,"short output untouched");
  }
  const auto null_out=codec.encode_calibration(r,c,{nullptr,n});
  check(null_out.error==Reject::Length && !null_out.value,"null output");
  // Recompute CRC for malformed fields: isolate format guards from CRC rejection.
  auto changed=b; changed[0]^=1; refresh_crc(changed,n);
  reject_wire(changed,n,Reject::Magic,"magic");
  changed=b; changed[2]=2; refresh_crc(changed,n);
  reject_wire(changed,n,Reject::Version,"schema");
  changed=b; changed[3]=0; refresh_crc(changed,n);
  reject_wire(changed,n,Reject::Type,"wire kind");
  changed=b; changed[8]^=1; refresh_crc(changed,n);
  reject_wire(changed,n,Reject::Length,"payload size field");
  for(unsigned offset:{10u,11u}) {
    changed=b; changed[offset]=1; refresh_crc(changed,n);
    reject_wire(changed,n,Reject::Reserved,"header reserved");
  }
  changed=b; changed[n-1]^=1;
  reject_wire(changed,n,Reject::Crc,"CRC corruption");
  changed=b; changed[12]^=1;
  reject_wire(changed,n,Reject::Crc,"payload corruption before identity");
  for(unsigned kind:{0u,6u,255u}) {
    result=codec.decode_calibration({b.data(),n},static_cast<CalibrationKind>(kind),c);
    check(result.error==Reject::Type && !result.value,"invalid requested kind");
    auto invalid=r; invalid.kind=static_cast<CalibrationKind>(kind);
    check(validate(invalid,c)==Reject::Type,"invalid record kind");
  }
  auto mismatch=r;
  mismatch.payload=r.kind==CalibrationKind::Pedals?CalibrationPayload{WheelCalibrationV1{}}:
                                                    CalibrationPayload{PedalCalibrationV1{}};
  check(validate(mismatch,c)==Reject::Type,"variant kind mismatch");
  if(r.kind==CalibrationKind::Pedals || r.kind==CalibrationKind::Imu) {
    changed=b; changed[12+(r.kind==CalibrationKind::Pedals?49:65)]=1;
    refresh_crc(changed,n); reject_wire(changed,n,Reject::Reserved,"payload reserved");
  }
  if(r.kind==CalibrationKind::Imu) {
    bad=c;bad.attested_transform.reset();
    rejected(r,b,n,bad,Reject::Identity,"IMU transform unattested");
    bad=c;bad.attested_transform=(*c.attested_transform==identity)?
      std::array<std::int8_t,9>{0,-1,0,1,0,0,0,0,1}:identity;
    rejected(r,b,n,bad,Reject::Identity,"IMU transform mismatch");
    changed=b;
    for(unsigned i=44;i<47;++i) {
      if(changed[i]) {changed[i]=static_cast<std::uint8_t>(0-changed[i]);break;}
    }
    refresh_crc(changed,n);
    reject_wire(changed,n,Reject::Value,"IMU left handed transform");
  }
  if(r.kind==CalibrationKind::Vehicle || r.kind==CalibrationKind::FfbCap) {
    bad=c;bad.evidence_approved=false;
    rejected(r,b,n,bad,Reject::Evidence,"external evidence absent");
  }
}
} // namespace
int main() {
  CalibrationContext c{}; c.identity_attested=true; c.confirmed_range_deg=360;
  c.attested_transform=identity; c.evidence_approved=true;
  for(unsigned i=0;i<32;++i) c.current_identity.bytes[i]=i+1;
  const auto fp=c.current_identity;
  wire_tests({CalibrationKind::Wheel,1,WheelCalibrationV1{fp,360,-1000,0,1000,false,2}},c);
  wire_tests({CalibrationKind::Pedals,2,PedalCalibrationV1{fp,0,1000,1000,0,2}},c);
  wire_tests({CalibrationKind::Vehicle,3,VehicleCalibrationV1{fp,1000,1500,2000,1500,2000,1000,
             BrakeMode::QualifiedNoReverse,20,50}},c);
  ImuCalibrationV1 imu{}; imu.hardware=fp;imu.transform=identity;
  imu.accel_bias_um_s2={INT32_MIN,0,INT32_MAX};imu.gyro_bias_urad_s={INT32_MAX,-1,INT32_MIN};
  wire_tests({CalibrationKind::Imu,4,imu},c);
  // Un repère différent mais droit, explicitement attesté, reste admissible.
  imu.transform={0,-1,0,1,0,0,0,0,1}; c.attested_transform=imu.transform;
  wire_tests({CalibrationKind::Imu,0,imu},c); // révision zéro parsable != permission de conduite
  c.attested_transform=identity;
  FfbCapCalibrationV1 cap{fp,55,{}};cap.evidence_digest.bytes[31]=1;
  wire_tests({CalibrationKind::FfbCap,5,cap},c);
  std::cout << "five kinds: context, format, CRC, reserved, sizes and exact roundtrip PASS\n";
}
