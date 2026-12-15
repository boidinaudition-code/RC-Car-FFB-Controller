#pragma once
#include "contracts/ports.hpp"
#include "contracts/parameters.hpp"
#include <algorithm>
#include <limits>

namespace rc::settings {
using namespace contracts;
inline std::uint16_t crc16(Bytes bytes) {
  std::uint16_t crc=0xffff;
  for(std::size_t i=0;i<bytes.size;++i) {
    crc^=static_cast<std::uint16_t>(bytes.data[i])<<8;
    for(int bit=0;bit<8;++bit) crc=(crc&0x8000)?(crc<<1)^0x1021:crc<<1;
  }
  return crc;
}
inline std::uint32_t get(const std::uint8_t* p, unsigned n) {
  std::uint32_t v=0; for(unsigned i=0;i<n;++i) v|=std::uint32_t(p[i])<<(8*i); return v;
}
inline void put(std::uint8_t* p, std::uint32_t v, unsigned n) {
  for(unsigned i=0;i<n;++i) p[i]=v>>(8*i);
}
inline std::int32_t signed32(const std::uint8_t* p) {
  const auto u=get(p,4);
  return u<=0x7fffffffu?static_cast<std::int32_t>(u):static_cast<std::int32_t>(std::int64_t(u)-0x100000000ll);
}
inline bool valid_transform(const std::array<std::int8_t,9>& t) {
  for(int r=0;r<3;++r) {
    int row=0,col=0;
    for(int c=0;c<3;++c) {
      if(t[r*3+c]<-1 || t[r*3+c]>1) return false;
      row+=t[r*3+c]*t[r*3+c]; col+=t[c*3+r]*t[c*3+r];
    }
    if(row!=1 || col!=1) return false;
  }
  return t[0]*(t[4]*t[8]-t[5]*t[7])-t[1]*(t[3]*t[8]-t[5]*t[6])+t[2]*(t[3]*t[7]-t[4]*t[6])==1;
}
inline bool kind_valid(CalibrationKind kind) {return unsigned(kind)>=1 && unsigned(kind)<=5;}
inline Reject validate(const CalibrationRecord& r, const CalibrationContext& c) {
  if(!kind_valid(r.kind) || r.payload.index()!=unsigned(r.kind)-1) return Reject::Type;
  if(c.invalidation_marker) return Reject::Validity;
  if(!c.identity_attested) return Reject::Identity;
  Fingerprint identity=std::visit([](const auto& p)->Fingerprint {
    using T=std::decay_t<decltype(p)>;
    if constexpr(std::is_same_v<T,WheelCalibrationV1> || std::is_same_v<T,PedalCalibrationV1> || std::is_same_v<T,FfbCapCalibrationV1>) return p.hid;
    else return p.hardware;
  },r.payload);
  if(identity.bytes!=c.current_identity.bytes) return Reject::Identity;
  switch(r.kind) {
  case CalibrationKind::Wheel: {
    const auto& p=std::get<WheelCalibrationV1>(r.payload);
    if(!valid_parameter_value(10,p.range_deg) || p.deadzone_pct>5 || !(p.raw_min<p.center && p.center<p.raw_max)) return Reject::Value;
    const auto a=std::int64_t(p.center)-p.raw_min,b=std::int64_t(p.raw_max)-p.center;
    if(2*std::max(a,b)>3*std::min(a,b)) return Reject::Value;
    if(!c.confirmed_range_deg || *c.confirmed_range_deg!=p.range_deg) return Reject::Identity;
    break;
  }
  case CalibrationKind::Pedals: {
    const auto& p=std::get<PedalCalibrationV1>(r.payload);
    if(p.accel_released==p.accel_pressed || p.brake_released==p.brake_pressed || p.deadzone_pct>5) return Reject::Value;
    break;
  }
  case CalibrationKind::Vehicle: {
    const auto& p=std::get<VehicleCalibrationV1>(r.payload);
    auto pulse=[](unsigned x){return x>0 && x<20000;};
    if(!pulse(p.servo_left_us) || !pulse(p.servo_center_us) || !pulse(p.servo_right_us) ||
       !(std::min(p.servo_left_us,p.servo_right_us)<p.servo_center_us && p.servo_center_us<std::max(p.servo_left_us,p.servo_right_us)) ||
       !pulse(p.esc_neutral_us) || !pulse(p.esc_forward_limit_us) || p.esc_neutral_us==p.esc_forward_limit_us || p.local_cap_pct>20 || p.pwm_hz!=50) return Reject::Value;
    if(p.brake_mode==BrakeMode::NeutralOnly) {if(p.esc_brake_limit_us!=0xffff) return Reject::Value;}
    else if(p.brake_mode==BrakeMode::QualifiedNoReverse) {
      if(!c.evidence_approved) return Reject::Evidence;
      if(!pulse(p.esc_brake_limit_us) || (std::int64_t(p.esc_brake_limit_us)-p.esc_neutral_us)*(std::int64_t(p.esc_forward_limit_us)-p.esc_neutral_us)>=0) return Reject::Value;
    } else return Reject::Value;
    break;
  }
  case CalibrationKind::Imu: {
    const auto& p=std::get<ImuCalibrationV1>(r.payload);
    if(!valid_transform(p.transform)) return Reject::Value;
    if(!c.attested_transform || *c.attested_transform!=p.transform) return Reject::Identity;
    // Biais bruts soustraits AVANT permutation. Aucun gain ni attitude persistés.
    break;
  }
  case CalibrationKind::FfbCap: {
    const auto& p=std::get<FfbCapCalibrationV1>(r.payload);
    if(!valid_parameter_value(12,p.cap_permille)) return Reject::Value;
    const bool digest=std::any_of(p.evidence_digest.bytes.begin(),p.evidence_digest.bytes.end(),[](auto b){return b!=0;});
    if(p.cap_permille>50 && (!c.evidence_approved || !digest)) return Reject::Evidence;
    break;
  }
  }
  return Reject::None;
}
class CalibrationV1 final : public CalibrationCodec {
public:
  Result<CalibrationRecord> decode_calibration(Bytes b, CalibrationKind kind, const CalibrationContext& context) const override {
    auto fail=[](Reject e)->Result<CalibrationRecord>{return {e,{}};};
    if(!kind_valid(kind)) return fail(Reject::Type);
    const auto len=kCalibrationPayloadBytes[unsigned(kind)-1];
    if(!b.data || b.size!=len+14u) return fail(Reject::Length);
    if(get(b.data,2)!=kCalibrationMagic) return fail(Reject::Magic);
    if(b.data[2]!=1) return fail(Reject::Version);
    if(b.data[3]!=unsigned(kind)) return fail(Reject::Type);
    if(get(b.data+8,2)!=len) return fail(Reject::Length);
    if(get(b.data+10,2)!=0) return fail(Reject::Reserved);
    if(crc16({b.data,b.size-2})!=get(b.data+b.size-2,2)) return fail(Reject::Crc);
    const auto* p=b.data+12;
    Fingerprint fp{}; std::copy_n(p,32,fp.bytes.begin());
    CalibrationRecord r{kind,get(b.data+4,4),WheelCalibrationV1{}};
    switch(kind) {
    case CalibrationKind::Wheel: {
      if(p[46]>1) return fail(Reject::Value);
      auto& v=r.payload.emplace<WheelCalibrationV1>();
      v.hid=fp; v.range_deg=static_cast<std::uint16_t>(get(p+32,2));
      v.raw_min=signed32(p+34); v.center=signed32(p+38); v.raw_max=signed32(p+42);
      v.invert=p[46]!=0; v.deadzone_pct=p[47]; break;
    }
    case CalibrationKind::Pedals: {
      if(p[49]) return fail(Reject::Reserved);
      auto& v=r.payload.emplace<PedalCalibrationV1>();
      v.hid=fp; v.accel_released=signed32(p+32); v.accel_pressed=signed32(p+36);
      v.brake_released=signed32(p+40); v.brake_pressed=signed32(p+44); v.deadzone_pct=p[48]; break;
    }
    case CalibrationKind::Vehicle:
      r.payload=VehicleCalibrationV1{fp,static_cast<std::uint16_t>(get(p+32,2)),static_cast<std::uint16_t>(get(p+34,2)),static_cast<std::uint16_t>(get(p+36,2)),static_cast<std::uint16_t>(get(p+38,2)),static_cast<std::uint16_t>(get(p+40,2)),static_cast<std::uint16_t>(get(p+42,2)),static_cast<BrakeMode>(p[44]),p[45],static_cast<std::uint16_t>(get(p+46,2))}; break;
    case CalibrationKind::Imu: {
      if(p[65]) return fail(Reject::Reserved);
      ImuCalibrationV1 v{}; v.hardware=fp;
      for(unsigned i=0;i<9;++i) v.transform[i]=p[32+i]<128?static_cast<std::int8_t>(p[32+i]):static_cast<std::int8_t>(int(p[32+i])-256);
      for(unsigned i=0;i<3;++i) {v.accel_bias_um_s2[i]=signed32(p+41+4*i); v.gyro_bias_urad_s[i]=signed32(p+53+4*i);}
      r.payload=v; break;
    }
    case CalibrationKind::FfbCap: {
      FfbCapCalibrationV1 v{fp,static_cast<std::uint16_t>(get(p+32,2)),{}};
      std::copy_n(p+34,32,v.evidence_digest.bytes.begin()); r.payload=v; break;
    }
    }
    const auto error=validate(r,context); if(error!=Reject::None) return fail(error);
    return {Reject::None,r};
  }
  Result<std::size_t> encode_calibration(const CalibrationRecord& r, const CalibrationContext& context, MutableBytes out) const override {
    const auto e=validate(r,context); if(e!=Reject::None) return {e,{}};
    const auto size=kCalibrationPayloadBytes[unsigned(r.kind)-1]+14u;
    if(!out.data || out.size<size) return {Reject::Length,{}};
    // Construire au complet avant toute sortie (out peut aliaser la source).
    std::array<std::uint8_t,80> b{};
    put(b.data(),kCalibrationMagic,2); b[2]=1; b[3]=unsigned(r.kind);
    put(b.data()+4,r.revision,4); put(b.data()+8,size-14,2);
    auto* p=b.data()+12;
    std::visit([&](const auto& v){
      using T=std::decay_t<decltype(v)>;
      if constexpr(std::is_same_v<T,WheelCalibrationV1> || std::is_same_v<T,PedalCalibrationV1> || std::is_same_v<T,FfbCapCalibrationV1>) std::copy(v.hid.bytes.begin(),v.hid.bytes.end(),p);
      else std::copy(v.hardware.bytes.begin(),v.hardware.bytes.end(),p);
      if constexpr(std::is_same_v<T,WheelCalibrationV1>) {
        put(p+32,v.range_deg,2); put(p+34,v.raw_min,4); put(p+38,v.center,4); put(p+42,v.raw_max,4); p[46]=v.invert; p[47]=v.deadzone_pct;
      } else if constexpr(std::is_same_v<T,PedalCalibrationV1>) {
        put(p+32,v.accel_released,4); put(p+36,v.accel_pressed,4); put(p+40,v.brake_released,4); put(p+44,v.brake_pressed,4); p[48]=v.deadzone_pct;
      } else if constexpr(std::is_same_v<T,VehicleCalibrationV1>) {
        put(p+32,v.servo_left_us,2); put(p+34,v.servo_center_us,2); put(p+36,v.servo_right_us,2); put(p+38,v.esc_neutral_us,2); put(p+40,v.esc_forward_limit_us,2); put(p+42,v.esc_brake_limit_us,2); p[44]=unsigned(v.brake_mode); p[45]=v.local_cap_pct; put(p+46,v.pwm_hz,2);
      } else if constexpr(std::is_same_v<T,ImuCalibrationV1>) {
        for(unsigned i=0;i<9;++i) p[32+i]=static_cast<std::uint8_t>(v.transform[i]);
        for(unsigned i=0;i<3;++i) {put(p+41+i*4,v.accel_bias_um_s2[i],4); put(p+53+i*4,v.gyro_bias_urad_s[i],4);}
      } else {put(p+32,v.cap_permille,2); std::copy(v.evidence_digest.bytes.begin(),v.evidence_digest.bytes.end(),p+34);}
    },r.payload);
    put(b.data()+size-2,crc16({b.data(),size-2}),2);
    std::copy_n(b.begin(),size,out.data); return {Reject::None,size};
  }
};
inline OrdinarySettingsV2 defaults() {
  return {static_cast<std::uint8_t>(kParameters[1].default_value),kProfileDefaults,
    static_cast<std::uint8_t>(kParameters[2].default_value),static_cast<std::uint8_t>(kParameters[3].default_value),false,
    static_cast<std::uint8_t>(kParameters[12].default_value),static_cast<std::uint8_t>(kParameters[13].default_value)};
}
inline std::array<std::uint8_t,24> payload(const OrdinarySettingsV2& s) {
  std::array<std::uint8_t,24> p{}; p[0]=s.profile_id;
  for(unsigned i=0;i<3;++i) {
    const auto& v=s.profiles[i]; const std::uint8_t values[]={v.gain_pct,v.center_pct,v.damping_pct,v.lateral_pct,v.yaw_pct,v.road_pct};
    std::copy_n(values,6,p.begin()+1+i*6);
  }
  p[19]=s.accel_limit_pct; p[20]=s.brightness_pct; p[21]=s.ffb_preference; p[22]=s.steering_expo_pct; p[23]=s.accel_progress_pct; return p;
}
inline bool equal(const OrdinarySettingsV2& a,const OrdinarySettingsV2& b) {return payload(a)==payload(b);}
inline bool valid_ordinary(const OrdinarySettingsV2& s) {
  const auto p=payload(s);
  if(!valid_parameter_value(2,p[0])) return false;
  constexpr unsigned ids[]={1,5,6,7,8,9};
  for(unsigned i=0;i<18;++i) if(!valid_parameter_value(ids[i%6],p[1+i])) return false;
  return valid_parameter_value(3,p[19]) && valid_parameter_value(4,p[20]) && valid_parameter_value(13,p[22]) && valid_parameter_value(14,p[23]);
}
class OrdinaryV2 final : public OrdinaryCodec {
public:
  Result<OrdinaryRecordV2> decode(Bytes b) const override {
    if(!b.data || b.size!=34) return {Reject::Length,{}};
    if(get(b.data,2)!=2) return {Reject::Version,{}};
    if(get(b.data+2,2)!=24) return {Reject::Length,{}};
    if(crc16({b.data,32})!=get(b.data+32,2)) return {Reject::Crc,{}};
    auto* p=b.data+8; OrdinaryRecordV2 r{}; r.revision=get(b.data+4,4); r.settings.profile_id=p[0];
    for(unsigned i=0;i<3;++i) {const auto* v=p+1+i*6; r.settings.profiles[i]={v[0],v[1],v[2],v[3],v[4],v[5]};}
    r.settings.accel_limit_pct=p[19]; r.settings.brightness_pct=p[20];
    if(p[21]>1) return {Reject::Value,{}};
    r.settings.ffb_preference=p[21]; r.settings.steering_expo_pct=p[22]; r.settings.accel_progress_pct=p[23];
    if(!valid_ordinary(r.settings)) return {Reject::Value,{}};
    return {Reject::None,r};
  }
  Result<std::size_t> encode(const OrdinaryRecordV2& r, MutableBytes out) const override {
    if(!valid_ordinary(r.settings)) return {Reject::Value,{}};
    if(!out.data || out.size<34) return {Reject::Length,{}};
    std::array<std::uint8_t,34> b{}; put(b.data(),2,2); put(b.data()+2,24,2); put(b.data()+4,r.revision,4);
    const auto p=payload(r.settings); std::copy(p.begin(),p.end(),b.begin()+8); put(b.data()+32,crc16({b.data(),32}),2);
    std::copy(b.begin(),b.end(),out.data); return {Reject::None,34};
  }
};
} // namespace rc::settings
