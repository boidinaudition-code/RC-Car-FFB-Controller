#include "wire/codec.hpp"
#include "wire/observation.hpp"
#include "contracts/parameters.hpp"
#include "contracts/validation.hpp"
#include <algorithm>
#include <type_traits>

namespace rc::wire {
using namespace contracts;
namespace {
template<class T> Result<T> fail(Reject error) { return {error,std::nullopt}; }
template<class T> Result<T> ok(T value) { return {Reject::None,value}; }

// Une liste de champs dans l'ordre wire, commune aux deux directions du codec.
// Aucun accès au layout d'un DTO. Conversions signées définies en C++17.
template<bool Reading> struct Cursor {
  std::uint8_t* data;
  std::size_t size, pos{};
  bool good{true};
  template<class T> void field(T& value) {
    if constexpr(std::is_enum_v<T>) {
      auto n=static_cast<std::underlying_type_t<T>>(value); field(n);
      if constexpr(Reading) value=static_cast<T>(n);
    } else {
      if(pos+sizeof(T)>size) { good=false; return; }
      if constexpr(Reading) {
        std::uint64_t n=0;
        for(std::size_t i=0;i<sizeof(T);++i) n|=std::uint64_t(data[pos++])<<(8*i);
        if constexpr(std::is_same_v<T,bool>) { if(n>1) good=false; value=n!=0; }
        else if constexpr(std::is_signed_v<T>) {
          constexpr auto high=std::uint64_t{1}<<(sizeof(T)*8-1);
          value=n<high ? static_cast<T>(n) : static_cast<T>(-1-static_cast<std::int64_t>((high*2-1)-n));
        } else value=static_cast<T>(n);
      } else {
        auto n=static_cast<std::uint64_t>(value);
        for(std::size_t i=0;i<sizeof(T);++i) data[pos++]=static_cast<std::uint8_t>(n>>(8*i));
      }
    }
  }
  void reserved() { std::uint8_t n=0; field(n); if(n) good=false; }
  void reserved16() { std::uint16_t n=0; field(n); if(n) good=false; }
};
#define F(name) c.field(s.name)
template<bool R> void fields(Cursor<R>& c, Command& s) {
  F(steering); F(accelerator); F(brake); F(flags);
}
template<bool R> void fields(Cursor<R>& c, Telemetry& s) {
  F(ax); F(ay); F(az); F(gx); F(gy); F(gz); F(battery_mv); F(steering_pwm_us); F(esc_pwm_us);
  F(state); F(fault_mask); F(rssi); F(validity); F(imu_age_ms); F(local_accel_cap_pct); c.reserved(); F(firmware_version); F(roll_ddeg);
}
template<bool R> void fields(Cursor<R>& c, ImuCalRequest& s) {
  F(transaction_id); F(request_id); F(action); F(step);
}
template<bool R> void fields(Cursor<R>& c, ImuCalStatus& s) {
  F(transaction_id); F(request_id); F(step); F(phase); F(reason); F(progress_pct); F(accepted_faces); F(record_flags); F(durable_revision);
}
template<bool R> void fields(Cursor<R>& c, Snapshot& s) {
  // UART 6 : vue prête à peindre. Aucune valeur de conduite ne provient du CYD.
  F(dashboard.screen); F(dashboard.power); F(dashboard.force); F(dashboard.gear);
  F(dashboard.requested); F(dashboard.last_cut); F(dashboard.profile); F(dashboard.gain);
  F(dashboard.gas); F(dashboard.brake); F(dashboard.progress); F(dashboard.row);
  F(dashboard.draft); F(dashboard.command); F(dashboard.edit);
  F(dashboard.center); F(dashboard.damping); F(dashboard.lateral); F(dashboard.yaw);
  F(dashboard.road); F(dashboard.roll); F(dashboard.yaw_rate); F(dashboard.angle);
  F(dashboard.steer_us); F(dashboard.esc_us); F(dashboard.age_ms);
}
template<bool R> void fields(Cursor<R>& c, Diag& s) {
  F(snapshot_seq); F(diag_validity); F(buttons); F(raw_steering); F(raw_accel); F(raw_brake); F(station_version); F(car_version); F(cyd_version);
  F(raw_report_id); F(raw_report_len); F(raw_report_crc); c.reserved16();
}
template<bool R> void fields(Cursor<R>& c, UiStatus& s) {
  F(rendered_snapshot_seq); F(render_counter); F(render_fault); F(firmware_version);
}
template<bool R> void fields(Cursor<R>& c, ObservationProbe& s) { F(version); F(token); }
template<bool R> void fields(Cursor<R>& c, RadioProbe& s) { F(version); F(cyd_epoch); F(token); }
template<bool R> void fields(Cursor<R>& c, CarNotice& s) { F(version); F(cyd_epoch); F(token); F(generation); F(notice); }
template<bool R> void fields(Cursor<R>& c, ScreenNotice& s) { F(version); F(token); F(vehicle_boot); F(generation); F(notice); F(snapshot_seq); }
#undef F
std::uint16_t u16(Bytes b, std::size_t at) { return std::uint16_t(b.data[at]) | (std::uint16_t(b.data[at+1])<<8); }
void put16(std::uint8_t* b, std::size_t at, std::uint16_t value) {
  b[at]=static_cast<std::uint8_t>(value); b[at+1]=static_cast<std::uint8_t>(value>>8);
}
template<std::size_t N> int payload_size(const std::array<WireSize,N>& sizes, std::uint8_t type) {
  for(const auto& s:sizes) if(s.type==type) return s.payload_bytes;
  return -1;
}
template<class Frame> int frame_size(bool radio, std::uint8_t type) {
  if constexpr(std::is_same_v<Frame,RadioObservation>) return type==0x22?13:type==0x23?18:-1;
  if constexpr(std::is_same_v<Frame,UartObservation>) return type==7?5:type==8?22:-1;
  return radio?payload_size(kRadioSizes,type):payload_size(kUartSizes,type);
}
template<class Frame> Reject envelope(Bytes b, bool radio) {
  const auto header=radio?kRadioHeaderBytes:kUartHeaderBytes;
  if(!b.data || b.size<header+2 || b.size>kMaxDecodedBytes) return Reject::Length;
  if(u16(b,0)!=(radio?0x5243:0x4442)) return Reject::Magic;
  if(b.size!=header+u16(b,header-2)+2) return Reject::Length;
  if(u16(b,b.size-2)!=crc16({b.data,b.size-2})) return Reject::Crc;
  if(b.data[2]!=(radio?kRadioVersion:kWireVersion)) return Reject::Version;
  const int length=frame_size<Frame>(radio,b.data[3]);
  if(length<0) return Reject::Type;
  if(length!=u16(b,header-2)) return Reject::Length;
  return Reject::None;
}
bool valid(const Command& s) {
  if(s.steering < -1000 || s.steering>1000 || s.accelerator>200 || s.brake>1000 || (s.flags&~30u)) return false;
  // STOP/DISARM dominent les bits ARM/RUN contradictoires, pas les erreurs wire.
  return (s.flags&(kCommandStop|kCommandDisarm)) || !(s.flags&kCommandArm) ||
    (!(s.flags&kCommandRun) && !s.steering && !s.accelerator && !s.brake);
}
bool sentinel(std::uint32_t validity, unsigned bit, std::uint16_t value) {
  return bool(validity&(1u<<bit)) != (value==0xffff);
}
bool valid(const Telemetry& s) {
  const auto v=s.validity;
  if(static_cast<unsigned>(s.state)>3 || (s.fault_mask&~kFaultMask) || (v&~127u)) return false;
  if(!(v&1) && (s.ax||s.ay||s.az||s.gx||s.gy||s.gz||s.roll_ddeg)) return false;
  if(s.roll_ddeg < -900 || s.roll_ddeg > 900) return false;
  return sentinel(v,1,s.battery_mv) && sentinel(v,2,s.steering_pwm_us) && sentinel(v,3,s.esc_pwm_us) &&
    sentinel(v,5,s.imu_age_ms) && s.rssi<=0 && bool(v&16)!=(s.rssi==-128) &&
    ((v&64)?s.local_accel_cap_pct<=20:s.local_accel_cap_pct==0);
}
bool valid(const ImuCalRequest& s) { return valid_imu_request(s); }
bool valid(const ObservationProbe& s) { return s.version==1 && s.token; }
bool valid(const RadioProbe& s) { return valid(static_cast<const ObservationProbe&>(s)) && s.cyd_epoch; }
bool valid(const CarNotice& s) { return s.version==2 && s.cyd_epoch && s.token && s.generation && s.notice<=ImuNotice::CalibrationRequired; }
bool valid(const ScreenNotice& s) { return s.version==2 && s.vehicle_boot && s.token && s.generation && s.notice<=ImuNotice::CalibrationRequired; }
bool valid(const ImuCalStatus& s) { return valid_imu_status(s); }
bool valid(const UiStatus& s) { return s.render_fault<=3; }
bool valid(const Diag& s) {
  const auto v=s.diag_validity;
  return !(v&~63u) && !(s.buttons&~0x1ffffu) && ((v&1)||!s.buttons) &&
    ((v&2)||(!s.raw_steering&&!s.raw_accel&&!s.raw_brake)) &&
    ((v&4)||!s.station_version) && ((v&8)||!s.car_version) && ((v&16)||!s.cyd_version) &&
    ((v&32)||(!s.raw_report_id&&!s.raw_report_len&&!s.raw_report_crc));
}
bool valid(const Snapshot& s) {
  const auto& d=s.dashboard;
  if (d.screen>=Screen::Count || d.power>Power::Fault || d.force>Force::On ||
      d.gear>Gear::Reverse || d.requested>Gear::Reverse || d.last_cut>Cut::Other ||
      !d.profile || d.profile>3 || d.gain>100 || d.gas>100 || d.brake>100 ||
      d.command < -100 || d.command>100 || d.row>=6 || d.progress>100 ||
      d.draft>100 || d.center>100 || d.damping>100 || d.lateral>100 ||
      d.yaw>100 || d.road>100) return false;
  if (d.force==Force::On && d.power!=Power::Armed) return false;
  if (d.screen==Screen::GearConfirmed &&
      (d.power!=Power::Armed || d.gear==Gear::Unknown || d.gear!=d.requested)) return false;
  if ((d.screen==Screen::HoldFfb || d.screen==Screen::HoldArm || d.screen==Screen::HoldDiag ||
       d.screen==Screen::Settings || d.screen==Screen::Diagnostic) && d.power!=Power::Disarmed) return false;
  return true;
}
// Payload attendu, sans conversion silencieuse d'une alternative variant erronée.
template<class T, bool R, class Variant> bool payload(Cursor<R>& c, Variant& v) {
  if constexpr(R) { auto& s=v.template emplace<T>(); fields(c,s); return c.good && valid(s); }
  else { auto* s=std::get_if<T>(&v); if(!s||!valid(*s)) return false; fields(c,*s); return c.good; }
}
template<bool R> bool radio_payload(Cursor<R>& c, RadioFrame& f) {
  switch(f.header.type) {
    case RadioType::Hello: case RadioType::Offer: case RadioType::Confirm: return std::holds_alternative<std::monostate>(f.payload);
    case RadioType::Command: return payload<Command>(c,f.payload);
    case RadioType::Telemetry: return payload<Telemetry>(c,f.payload);
    case RadioType::ImuCalReq: return payload<ImuCalRequest>(c,f.payload);
    case RadioType::ImuCalStatus: return payload<ImuCalStatus>(c,f.payload);
  }
  return false;
}
template<bool R> bool uart_payload(Cursor<R>& c, UartFrame& f) {
  switch(f.header.type) {
    case UartType::Hello: return std::holds_alternative<std::monostate>(f.payload);
    case UartType::Snapshot: return payload<Snapshot>(c,f.payload);
    case UartType::Diag: return payload<Diag>(c,f.payload);
    case UartType::UiStatus: return payload<UiStatus>(c,f.payload);
  }
  return false;
}
bool direction_ok(RadioType type, Direction direction) {
  // Driving types only. Observation frames use frame_header below.
  const bool from_car=type==RadioType::Offer||type==RadioType::Telemetry||type==RadioType::ImuCalStatus;
  return direction==(from_car?Direction::CarToStation:Direction::StationToCar);
}
template<bool R> bool radio_payload(Cursor<R>& c, RadioObservation& f) {
  if(f.header.type==kRadioProbe) return payload<RadioProbe>(c,f.payload) && std::get<RadioProbe>(f.payload).token==f.header.seq;
  return payload<CarNotice>(c,f.payload) && std::get<CarNotice>(f.payload).token==f.header.seq;
}
template<bool R> bool uart_payload(Cursor<R>& c,UartObservation& f) {
  return f.header.type==kScreenProbe?payload<ObservationProbe>(c,f.payload):payload<ScreenNotice>(c,f.payload);
}
bool direction_ok(UartType type, Direction direction) {
  return direction==((type==UartType::Hello||type==UartType::UiStatus)?Direction::CydToStation:Direction::StationToCyd);
}
Reject header_valid(const RadioHeader& h, Direction d) {
  if(!direction_ok(h.type,d)) return Reject::Direction;
  if(!h.station_nonce || (!h.ack_valid&&h.ack_seq)) return Reject::Identity;
  if(h.type==RadioType::Hello) return (!h.car_epoch&&!h.seq&&!h.ack_valid)?Reject::None:Reject::Identity;
  if(!h.car_epoch) return Reject::Identity;
  if(h.type==RadioType::Offer && (h.seq||h.ack_valid)) return Reject::Identity;
  if(h.type==RadioType::Confirm && (h.seq!=1||h.ack_valid)) return Reject::Identity;
  if((h.type==RadioType::ImuCalReq||h.type==RadioType::ImuCalStatus) && (h.ack_valid||h.ack_seq)) return Reject::Ack;
  return Reject::None;
}
Reject header_valid(const UartHeader& h, Direction d) {
  if(!direction_ok(h.type,d)) return Reject::Direction;
  if(!h.cyd_epoch) return Reject::Identity;
  if(h.type==UartType::Hello) return (!h.station_boot&&!h.seq)?Reject::None:Reject::Identity;
  return h.station_boot?Reject::None:Reject::Identity;
}
template<bool R> void header_fields(Cursor<R>& c, RadioHeader& h) {
  c.field(h.type); c.field(h.station_nonce); c.field(h.car_epoch); c.field(h.seq); c.field(h.ack_seq); c.field(h.ack_valid); c.reserved();
}
template<bool R> void header_fields(Cursor<R>& c, UartHeader& h) {
  c.field(h.type); c.field(h.station_boot); c.field(h.cyd_epoch); c.field(h.seq);
}
template<class Frame> Reject frame_header(const Frame& f,Direction d) {
  const auto& h=f.header;
  if constexpr(std::is_same_v<Frame,RadioObservation>) {
    const bool probe=h.type==kRadioProbe;
    if(d!=(probe?Direction::StationToCar:Direction::CarToStation)) return Reject::Direction;
    return h.station_nonce && h.seq && !h.ack_valid && !h.ack_seq && (probe==!h.car_epoch)?Reject::None:Reject::Identity;
  } else if constexpr(std::is_same_v<Frame,UartObservation>) {
    if(d!=(h.type==kScreenProbe?Direction::CydToStation:Direction::StationToCyd)) return Reject::Direction;
    return h.station_boot && h.cyd_epoch?Reject::None:Reject::Identity;
  } else return header_valid(h,d);
}
template<class Frame> constexpr bool radio_frame=std::is_same_v<Frame,RadioFrame> || std::is_same_v<Frame,RadioObservation>;
template<class Frame> Result<Frame> decode_decoded(Bytes input, Direction d, bool radio) {
  const auto error=envelope<Frame>(input,radio); if(error!=Reject::None) return fail<Frame>(error);
  // Le curseur ne modifie pas en lecture. Copie bornée pour un pointeur non const.
  std::array<std::uint8_t,kMaxDecodedBytes> b{};
  std::copy_n(input.data,input.size,b.data());
  Cursor<true> c{b.data(),input.size-2,3};
  Frame f{}; header_fields(c,f.header);
  std::uint16_t length=0; c.field(length);
  if(!c.good) return fail<Frame>(Reject::Reserved);
  const auto h=frame_header(f,d); if(h!=Reject::None) return fail<Frame>(h);
  bool good;
  if constexpr(radio_frame<Frame>) good=radio_payload(c,f);
  else good=uart_payload(c,f);
  if(!good) return fail<Frame>(Reject::Value);
  if(!c.good||c.pos!=input.size-2) return fail<Frame>(Reject::Length);
  return ok(f);
}
template<class Frame> Result<std::size_t> encode_decoded(Frame f, Direction d, MutableBytes out, bool radio) {
  const auto type=static_cast<std::uint8_t>(f.header.type);
  const int length=frame_size<Frame>(radio,type);
  if(length<0) return fail<std::size_t>(Reject::Type);
  const auto error=frame_header(f,d); if(error!=Reject::None) return fail<std::size_t>(error);
  const std::size_t total=(radio?kRadioHeaderBytes:kUartHeaderBytes)+length+2;
  if(!out.data||out.size<total) return fail<std::size_t>(Reject::Length);
  std::array<std::uint8_t,kMaxDecodedBytes> b{};
  put16(b.data(),0,radio?0x5243:0x4442); b[2]=radio?kRadioVersion:kWireVersion;
  Cursor<false> c{b.data(),total-2,3}; header_fields(c,f.header);
  auto n=static_cast<std::uint16_t>(length); c.field(n);
  bool good;
  if constexpr(radio_frame<Frame>) good=radio_payload(c,f);
  else good=uart_payload(c,f);
  if(!good) return fail<std::size_t>(Reject::Value);
  if(!c.good||c.pos!=total-2) return fail<std::size_t>(Reject::Length);
  put16(b.data(),total-2,crc16({b.data(),total-2}));
  std::copy_n(b.data(),total,out.data); return ok(total);
}
} // namespace

std::uint16_t crc16(Bytes bytes) {
  std::uint16_t crc=0xffff;
  for(std::size_t i=0;i<bytes.size;++i) {
    crc^=std::uint16_t(bytes.data[i])<<8;
    for(int bit=0;bit<8;++bit) crc=static_cast<std::uint16_t>((crc<<1)^((crc&0x8000)?0x1021:0));
  }
  return crc;
}
Result<std::size_t> cobs_encode(Bytes in, MutableBytes out) {
  if((in.size&&!in.data)||in.size>kMaxDecodedBytes||!out.data) return fail<std::size_t>(Reject::Length);
  std::array<std::uint8_t,kMaxCobsBytes> b{};
  std::size_t pos=1,code_at=0; std::uint8_t code=1;
  for(std::size_t i=0;i<in.size;++i) {
    if(in.data[i]) { b[pos++]=in.data[i]; ++code; }
    else { b[code_at]=code; code_at=pos++; code=1; }
  }
  b[code_at]=code;
  if(out.size<pos) return fail<std::size_t>(Reject::Length);
  std::copy_n(b.data(),pos,out.data); return ok(pos);
}
Result<std::size_t> cobs_decode(Bytes in, MutableBytes out) {
  if(!in.data||!in.size||in.size>kMaxCobsBytes||!out.data) return fail<std::size_t>(Reject::Length);
  std::array<std::uint8_t,kMaxDecodedBytes> b{}; std::size_t pos=0,i=0;
  while(i<in.size) {
    const auto code=in.data[i++];
    if(!code||std::size_t(code-1)>in.size-i) return fail<std::size_t>(Reject::Value);
    for(unsigned n=1;n<code;++n) {
      if(!in.data[i]||pos==b.size()) return fail<std::size_t>(Reject::Value);
      b[pos++]=in.data[i++];
    }
    if(code<255&&i<in.size) {
      if(pos==b.size()) return fail<std::size_t>(Reject::Length);
      b[pos++]=0;
    }
  }
  if(out.size<pos) return fail<std::size_t>(Reject::Length);
  std::copy_n(b.data(),pos,out.data); return ok(pos);
}
Result<RadioFrame> Codec::decode_radio(Bytes b, Direction d) const { return decode_decoded<RadioFrame>(b,d,true); }
template<class Frame> Result<Frame> decode_uart_frame(Bytes b, Direction d) {
  std::array<std::uint8_t,kMaxDecodedBytes> decoded{};
  const auto r=cobs_decode(b,{decoded.data(),decoded.size()});
  if(!r.value) return fail<Frame>(r.error);
  return decode_decoded<Frame>({decoded.data(),*r.value},d,false);
}
Result<std::size_t> Codec::encode_radio(const RadioFrame& f, Direction d, MutableBytes b) const { return encode_decoded(f,d,b,true); }
template<class Frame> Result<std::size_t> encode_uart_frame(const Frame& f, Direction d, MutableBytes out) {
  std::array<std::uint8_t,kMaxDecodedBytes> b{};
  const auto r=encode_decoded(f,d,{b.data(),b.size()},false);
  if(!r.value) return r;
  std::array<std::uint8_t,kMaxCobsBytes> encoded{};
  const auto e=cobs_encode({b.data(),*r.value},{encoded.data(),encoded.size()});
  if(!e.value) return e;
  if(!out.data||out.size<*e.value+1) return fail<std::size_t>(Reject::Length);
  std::copy_n(encoded.data(),*e.value,out.data); out.data[*e.value]=0;
  return ok(*e.value+1);
}
void UartReceiver::reset() { size_=0; overflow_=false; }
Result<UartFrame> Codec::decode_uart(Bytes b,Direction d) const { return decode_uart_frame<UartFrame>(b,d); }
Result<std::size_t> Codec::encode_uart(const UartFrame& f,Direction d,MutableBytes b) const { return encode_uart_frame(f,d,b); }
Result<std::size_t> encode(RadioObservation f,Direction d,MutableBytes b) { return encode_decoded(f,d,b,true); }
Result<std::size_t> encode(UartObservation f,Direction d,MutableBytes b) { return encode_uart_frame(f,d,b); }
Result<RadioObservation> radio_observation(Bytes b,Direction d) { return decode_decoded<RadioObservation>(b,d,true); }
Result<UartObservation> uart_observation(Bytes b,Direction d) { return decode_uart_frame<UartObservation>(b,d); }
std::optional<Result<UartFrame>> UartReceiver::feed(std::uint8_t byte, Direction d) {
  if(byte) {
    if(size_==bytes_.size()) overflow_=true;
    if(!overflow_) bytes_[size_++]=byte;
    return std::nullopt;
  }
  if(overflow_) { reset(); return fail<UartFrame>(Reject::Length); }
  if(!size_) return std::nullopt; // Séparateur vide : resynchronisation seulement.
  const auto r=Codec{}.decode_uart({bytes_.data(),size_},d); reset(); return r;
}
} // namespace rc::wire