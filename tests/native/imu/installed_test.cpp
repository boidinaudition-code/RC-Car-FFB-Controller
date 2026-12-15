#include "imu/imu.hpp"
#include <cassert>
#include <cmath>
#include <type_traits>

using namespace rc::imu;
namespace c=rc::contracts;
namespace {
constexpr Transform mount{0,-1,0,1,0,0,0,0,1};
static_assert(!std::is_copy_constructible_v<Pipeline> && !std::is_move_constructible_v<Pipeline>);

void exact(const Pipeline::InstalledV1& copy,const c::ImuCalibrationV1& expected,
           const c::CalibrationContext& ctx,std::uint32_t rev) {
  assert(copy.kind==c::CalibrationKind::Imu && copy.revision==rev);
  assert(copy.payload.hardware.bytes==expected.hardware.bytes && copy.payload.transform==expected.transform);
  assert(copy.payload.accel_bias_um_s2==expected.accel_bias_um_s2);
  assert(copy.payload.gyro_bias_urad_s==expected.gyro_bias_urad_s);
  assert(copy.context.current_identity.bytes==ctx.current_identity.bytes && copy.context.identity_attested);
  assert(copy.context.attested_transform==ctx.attested_transform && !copy.context.invalidation_marker);
}

// Generate raw sensor data by hand from a known vehicle-frame motion, not
// with Pipeline getters, transform_vector, gravity_step or filter helpers.
void motion(Pipeline& p,const c::ImuCalibrationV1& expected) {
  for(unsigned i=0;i<=900;++i) {
    const bool moving=i>600;
    Vec f{moving?-2.25:0,moving?1.5:0,kGravity+(moving?0.75:0)};
    Vec w{0,0,moving?0.64:0};
    if(expected.transform==mount) f={f[1],-f[0],f[2]};
    for(unsigned j=0;j<3;++j) {
      f[j]+=expected.accel_bias_um_s2[j]*1e-6;
      w[j]+=expected.gyro_bias_urad_s[j]*1e-6;
    }
    RawSample s{f,w,i*5000ull,i,true,true,true};
    if(!moving) {assert(p.initialize_flat(s)==(i==600));continue;}
    assert(p.process(s)==(i>=640));
    if(i!=900) continue;
    const auto out=p.reading(s.acquired_us+14999).sample;
    assert(out.valid && std::abs(out.ax_m_s2+2.25)<1e-5 && std::abs(out.ay_m_s2-1.5)<1e-5);
    assert(std::abs(out.az_m_s2-0.75)<1e-5 && std::abs(out.gz_rad_s-0.64)<1e-5);
    assert(std::abs(out.gx_rad_s)<1e-5 && std::abs(out.gy_rad_s)<1e-5);
    assert(p.reading(s.acquired_us+15000).error==Error::Stale && p.calibrated());
  }
}
}
int main() {
  std::optional<Pipeline> owner(std::in_place);
  auto& p=*owner;
  c::ImuCalibrationV1 a{{},mount,{130000,-96000,70000},{1200,-2300,3600}};
  for(unsigned i=0;i<a.hardware.bytes.size();++i) a.hardware.bytes[i]=static_cast<std::uint8_t>(31-i);
  c::CalibrationContext ctx{};
  ctx.identity_attested=true; ctx.current_identity=a.hardware; ctx.attested_transform=mount;
  auto b=a; b.accel_bias_um_s2={-50000,77000,-21000}; b.gyro_bias_urad_s={3100,-6700,1900};
  assert(!p.installed());
  c::CalibrationRecord input{c::CalibrationKind::Imu,0,a};
  assert(p.install(input,ctx));
#ifdef DEV10_TEST_LAST_SERIAL
  assert(p.installed());
  const auto last=p.installed()->ticket;
  for(unsigned i=0;i<3;++i) {
    assert(p.install(input,ctx) && !p.installed() && !p.current(last));
    motion(p,a);
  }
  auto& reconstructed=owner.emplace();
  assert(reconstructed.install(input,ctx) && !reconstructed.installed() && !reconstructed.current(last));
  return 0;
#endif
  input.payload=b; // available but not installed, same revision
  motion(p,a);
  assert(p.installed());
  const auto first=*p.installed(); exact(first,a,ctx,0);
  assert(Pipeline::check(nullptr,first.ticket)==Pipeline::Check::Unavailable);
  assert(Pipeline::check(&p,first.ticket)==Pipeline::Check::Current);
  assert(p.install(input,ctx));
  assert(!p.current(first.ticket));
  assert(Pipeline::check(&p,first.ticket)==Pipeline::Check::Withdrawn);
  exact(*p.installed(),b,ctx,0); motion(p,b);
  auto previous=p.installed()->ticket;
  input.revision=41;
  assert(p.install(input,ctx) && !p.current(previous)); exact(*p.installed(),b,ctx,41);
  previous=p.installed()->ticket;
  assert(p.install(input,ctx) && !p.current(previous));
  input.payload=a; input.revision=0;
  assert(p.install(input,ctx) && !p.current(first.ticket));
  const auto restored=p.installed()->ticket;
  p.context_lost(); assert(!p.installed() && !p.current(restored) && p.calibrated());
  for(unsigned bad=0;bad<7;++bad) {
    assert(p.install(input,ctx)); const auto before=p.installed()->ticket;
    auto trial=input; auto context=ctx;
    switch(bad) {
      case 0: context.invalidation_marker=true; break;
      case 1: ++context.current_identity.bytes.back(); break;
      case 2: context.attested_transform.reset(); break;
      case 3: context.attested_transform=kIdentity; break;
      case 4: trial.kind=c::CalibrationKind::Vehicle; break;
      case 5: trial.payload=c::VehicleCalibrationV1{}; break;
      default: auto improper=mount; improper.back()=-1;
        context.attested_transform=improper; std::get<c::ImuCalibrationV1>(trial.payload).transform=improper;
    }
    assert(!p.install(trial,context) && !p.calibrated() && !p.installed() && !p.current(before));
  }
  assert(p.install(input,ctx)); previous=p.installed()->ticket;
  assert(p.calibration(a,ctx) && !p.installed() && !p.current(previous));
  assert(p.install(input,ctx)); previous=p.installed()->ticket;
  Pipeline other; assert(other.install(input,ctx) && !other.current(previous));
  auto& fresh=owner.emplace(); assert(!fresh.installed());
  assert(fresh.install(input,ctx) && !fresh.current(previous));
  exact(first,a,ctx,0);
  // Vary each identity dimension separately, including the final fingerprint byte.
  for(unsigned dimension=0;dimension<4;++dimension) {
    switch(dimension) {
      case 0: ++a.hardware.bytes.back(); break;
      case 1: a.transform=kIdentity; break;
      case 2: a.accel_bias_um_s2=b.accel_bias_um_s2; break;
      default: a.gyro_bias_urad_s=b.gyro_bias_urad_s;
    }
    ctx.current_identity=a.hardware; ctx.attested_transform=a.transform; input.payload=a;
    assert(fresh.install(input,ctx)); exact(*fresh.installed(),a,ctx,0); motion(fresh,a);
  }
  const auto ticket=fresh.installed()->ticket;
  auto accepted=ctx; ctx={}; input={};
  exact(*fresh.installed(),a,accepted,0); motion(fresh,a); assert(fresh.current(ticket));
}
