#pragma once

// The prototype is a different image from all bench / fault injection builds.
#if !defined(RC_PROTOTYPE) || !defined(RC_FFB_PREFLIGHT) || defined(RC_FFB_FAKE_MOTOR) || \
    defined(G29_FFB_SUPERVISED_V1) || defined(G29_FFB_SUPERVISED_V2) || \
    defined(G29_FFB_SUPERVISED_V3) || defined(G29_FFB_SUPERVISED_V4) || \
    defined(G29_FFB_DRIVE_V5) || defined(G29_RAMP_QUAL) || defined(G29_RAMP24_V2) || \
    defined(RC_G29_LED_SILENCE) || defined(RC_G29_WD24) || defined(RC_G29_WATCHDOG)
#error "Prototype FFB requires preflight and excludes bench profiles"
#endif
#include "wheel_range.hpp"
#include <array>
#include <atomic>
#include <cstdint>

namespace rc::usb::proto {
#if defined(RC_FFB_QUALIFIED) && RC_FFB_QUALIFIED
inline constexpr bool qualified=true;
#else
inline constexpr bool qualified=false;
#endif
// Standalone V8 uses a native, position-dependent spring.
#if defined(RC_IMU_SPRING_V8) && RC_IMU_SPRING_V8 && defined(RC_PEDALS_BENCH)
inline constexpr bool spring_enabled=true;
#else
inline constexpr bool spring_enabled=qualified;
#endif
#if defined(RC_IMU_SPRING_V8) && RC_IMU_SPRING_V8 && defined(RC_PEDALS_BENCH)
inline constexpr int max_permille=1000;
#else
inline constexpr int max_permille=50;
#endif
inline constexpr unsigned lease_ms=40;
inline std::atomic<unsigned> usb_cycles{}, skipped_inputs{};
inline std::atomic<unsigned> generation{1};

// Diagnostics only. One USB writer, reset by station before the first
// startup command, once boot STOP has completed. Completed transfers do
// not imply that the wheel actually applied torque.
inline std::atomic<unsigned> spring_ack{};
inline void note_spring_ack(unsigned clip_byte) {
  const auto last=spring_ack.load();
  const auto count=std::min(0xffffffu,(last>>8)+1u);
  spring_ack.store((count<<8)|std::max(last&255u,clip_byte));
}

// Urgent cancellation never needs the profile mutex, the mailbox or USB.
inline void revoke() { ++generation; }

// The USB task is the sole writer. Keep the first cause attached to
// the revoked token even when a later STOP also increments generation.
// No diagnostic state is consulted to enable a spring.
inline std::atomic<unsigned> trip_token{};
inline std::atomic<const char*> trip_reason{};
inline void note_trip(unsigned token,const char* why) {
  if(!token || !why || trip_token.load()==token) return;
  trip_token.store(0);
  trip_reason.store(why);
  trip_token.store(token);
}
inline const char* trip_for(unsigned token) {
  if (!token || trip_token.load()!=token) return nullptr;
  const auto* why=trip_reason.load();
  return trip_token.load()==token ? why : nullptr;
}

struct Lease {
  unsigned token{}, epoch{};
  std::uint32_t sent_ms{}, rx_ms{}, hid_ms{};
  int center{}, command{}; // command positive to the left, raw increases to the right
  unsigned extra_k{}; // P3 spring slope floor, 0..15
  bool wall{};        // exclusive, geometry checked again by USB
  // Only for the disarmed startup gesture before first radio contact.
  // Do not synthesize a radio time or accept an arbitrary spring centre.
  // USB derives any short approach correction from its own HID sample.
  bool local_start{};
  bool launch{}; // single far return, always fixed at physical centre
  unsigned finish_ms{}; // only the slow, initial approach; 0 during drive or HOLD
  unsigned takeup_pct{}; // slow final approach, only after a measurable standstill
  // Only for the outward component of a P3 spring. Captured raw rim
  // position, never a new zero for steering, startup or ordinary return.
  int turn_origin{};
  unsigned turn_limit{};
  bool turn_ok() const {
    using namespace g29range;
    if(!turn_origin || turn_limit>255 || wall || launch || local_start || finish_ms || takeup_pct ||
       turn_origin<left(119) || turn_origin>right(119) ||
       (turn_origin>left(18) && turn_origin<right(18)) ||
       center<g29range::center-2175 || center>g29range::center+2175 ||
       command < -max_permille || command>max_permille) return false;
    return (turn_origin<g29range::center && command>0 && center<g29range::center) ||
           (turn_origin>g29range::center && command<0 && center>g29range::center);
  }
  int target_raw() const {
    if(!turn_ok()) return center;
    const int goal=turn_origin+(center-g29range::center)*2/5;
    const int outer=turn_origin<g29range::center ? std::min(goal,center) : std::max(goal,center);
    return std::clamp(outer,g29range::left(119),g29range::right(119));
  }
  bool finish_ok() const {
    return finish_ms>=150 && finish_ms<=700 && !launch && !wall &&
        takeup_pct<=100 && (!takeup_pct || finish_ms>=200+5*takeup_pct) &&
        center==g29range::center && extra_k==15 && command>=-220 && command<=220;
  }
  bool current(unsigned usb_epoch) const {
    return spring_enabled && token && token==generation.load() && epoch && epoch==usb_epoch;
  }
  bool envelope_fresh(std::uint32_t now) const {
    if ((turn_origin || turn_limit) && (!turn_limit || !turn_ok())) return false;
    if ((finish_ms || takeup_pct) && !finish_ok()) return false;
    if (launch && (wall || extra_k!=15 || center!=g29range::center ||
                   command < -300 || command > 300)) return false;
    return extra_k<=15 && (!wall || (center==g29range::center && !extra_k && command)) &&
           center>=29768 && center<=35768 && command>=-max_permille && command<=max_permille &&
           now-sent_ms<lease_ms && sent_ms-hid_ms<lease_ms &&
           (local_start ? !rx_ms && !wall && center==g29range::center && extra_k==15 &&
                          (launch || finish_ms || (command>=-140 && command<=140)) : now-rx_ms<150);
  }
  bool valid(std::uint32_t now) const {
    return envelope_fresh(now) && now-hid_ms<lease_ms;
  }
};

// One station writer, one USB reader. Keep the last complete command
// readable while the next is being written. Atomic fields also cover a
// preemption long enough for the producer to wrap back to the same slot.
class Mailbox {
  struct Slot {
    std::atomic<unsigned> token{},epoch{},k{},finish_ms{},takeup_pct{};
    std::atomic<std::uint32_t> sent{},rx{},hid{};
    std::atomic<int> center{},command{},turn_origin{};
    std::atomic<unsigned> turn_limit{};
    std::atomic<bool> wall{},local{},launch{};
  };
  Slot slot_[2]{};
  std::atomic<unsigned> sequence_{};
 public:
  void publish(const Lease& value) {
    const unsigned seq=sequence_.load()+1;
    auto& x=slot_[seq&1];
    x.token=value.token;
    x.epoch=value.epoch;
    x.sent=value.sent_ms;
    x.rx=value.rx_ms;
    x.hid=value.hid_ms;
    x.center=value.center;
    x.command=value.command;
    x.k=value.extra_k;
    x.wall=value.wall;
    x.local=value.local_start;
    x.launch=value.launch;
    x.finish_ms=value.finish_ms;
    x.takeup_pct=value.takeup_pct;
    x.turn_origin=value.turn_origin;
    x.turn_limit=value.turn_limit;
    sequence_=seq;
  }
  void read(Lease& last) const {
    for (unsigned attempt=0;attempt<2;++attempt) {
      const auto seq=sequence_.load();
      const auto& x=slot_[seq&1];
      const Lease candidate{x.token.load(),x.epoch.load(),x.sent.load(),x.rx.load(),
          x.hid.load(),x.center.load(),x.command.load(),x.k.load(),x.wall.load(),x.local.load(),x.launch.load(),x.finish_ms.load(),x.takeup_pct.load(),x.turn_origin.load(),x.turn_limit.load()};
      if (sequence_.load()==seq) { last=candidate; return; }
    }
    // Fall back to the previous lease without changing any timestamp.
  }
};
inline Mailbox mailbox{};

inline bool stop_button(const std::uint8_t* p) {
  // G29 button word begins after the four D-pad bits. Square, Share, PS.
  return (p[0]&0x20) || (p[1]&0x10) || (p[3]&0x10);
}
inline int raw(const std::uint8_t* p) { return int(p[4]) | int(p[5])<<8; }

// Always restore towards the selected bounded target. No constant torque.
// Round down to the protocol's 8-bit clip. Keep one 11-bit centre cell quiet.
inline unsigned directional_clip(int command,int center,int position) {
  if (command < -max_permille || command > max_permille ||
      position<0 || position>65535 || (command>0 ? position<=center+32 : position>=center-32))
    return 0;
  const unsigned scaled=unsigned(command<0 ? -command : command)*255/1000;
  // A small positive setting (e.g. 5% of 5%) gets the first digital step.
  return command && !scaled ? 1u : scaled;
}
inline unsigned clip(int command,int center,int position) {
  return center<29768 || center>35768 ? 0u : directional_clip(command,center,position);
}
// The USB writer rechecks the most recent report. If the driver has
// withdrawn by more than ~2 degrees since capture, discard the old
// target. A newer report can only reduce the submitted clip.
inline unsigned turn_clip(const Lease& l,int position) {
  if (!l.turn_ok() || position<0 || position>65535) return 0;
  const bool left=l.command>0;
  if (left ? position>l.turn_origin+144 : position<l.turn_origin-144) return 0;
  const int remaining=left ? position-g29range::left(119) : g29range::right(119)-position;
  if (remaining<=32) return 0;
  const int ramp=left ? g29range::left(105)-g29range::left(119) :
                         g29range::right(119)-g29range::right(105);
  const int demand=l.command*std::min(remaining,ramp)/ramp;
  return directional_clip(demand,l.target_raw(),position);
}
// Fewer USB updates for sub-degree changes on the return stroke.
// Round down to a digital step; preserve a zero and full scale exactly.
inline unsigned wall_clip(int command,int position) {
  const unsigned n=clip(command,g29range::center,position);
  return n<8 || n==255 ? n : (n/8)*8;
}
using Packet=std::array<std::uint8_t,7>;
// Taper the maximum startup clip from 30% at 125 deg to 14% at 61.
// Shared by station and USB. A newer HID sample may only lower the clip.
inline int approach_cap(int angle10) {
  return 140+std::clamp(angle10-610,0,640)/4;
}
// Shared between the station and the final USB check. Fade the additional
// ceiling at both ends of the slow sector. Only then add limited spring
// displacement, which drops to zero before the physical centre.
// The ordinary moving taper remains. At rest V9.9 limited even the
// standstill correction to 60 % at 2.6 deg, and to zero below 2.1 deg.
// Permit the existing 164/1000, 720-count limits down to the actual
// settling band. The USB path checks the latest angle and cuts there.
inline int takeup(int original,int goal,int dist,unsigned pct) {
  if (dist<=15) return original;
  const int level=std::max(0,std::min({int(pct),100,3*(80-dist)}));
  return original+std::max(0,goal-original)*level/100;
}
inline int finish_cap(int dist,unsigned ms,unsigned pct=0) {
  const int base=std::min(140,70+dist/3);
  const int extra=std::max(0,std::min({80,(int(ms)-150)/4,2*(600-dist),2*(dist-20)}));
  return takeup(base+extra,164,dist,pct);
}
inline int finish_bias(int dist,unsigned ms,unsigned pct=0) {
  const int bias=std::max(0,std::min({720,2*(int(ms)-340),10*(600-dist),12*(dist-20)}));
  return takeup(bias,720,dist,pct);
}
inline Packet packet(const Lease& lease,int position,bool refresh) {
  if ((lease.turn_origin || lease.turn_limit) && (!lease.turn_limit || !lease.turn_ok())) return {0x13};
  if ((lease.finish_ms || lease.takeup_pct) && !lease.finish_ok()) return {0x13};
  if (lease.extra_k>15) return {0x13};
  if (lease.launch && (lease.wall || lease.center!=g29range::center || lease.extra_k!=15 ||
      lease.command < -300 || lease.command > 300 ||
      (position>g29range::left(60) && position<g29range::right(60)))) return {0x13};
  if (lease.wall) {
    // Same F0 slot as all other effects. A late HID report can only
    // reduce this request, and the wheel itself stops pulling inside
    // the dead band even if the host misses a frame on the way back.
    const int w=g29range::wall(position,true);
    if(lease.center!=g29range::center || lease.extra_k || lease.command>max_permille ||
       lease.command< -max_permille || w*lease.command<=0) return {0x13};
    const int allowed=w>0?std::min(w,lease.command):std::max(w,lease.command);
    const auto magnitude=wall_clip(allowed,position);
    if (!magnitude) return {0x13};
    constexpr unsigned a=g29range::left(119)>>5, b=g29range::right(119)>>5;
    return {std::uint8_t(refresh?0x1c:0x11),0x0b,std::uint8_t(a>>3),std::uint8_t(b>>3),
            0xff,std::uint8_t(((a&7)<<1)|((b&7)<<5)),std::uint8_t(magnitude)};
  }
  if (position<0 || position>65535) return {0x13};
  int command=lease.command;
  if(lease.launch) {
    const int angle=g29range::angle10(position);
    const int cap=approach_cap(angle<0 ? -angle : angle);
    command=std::clamp(command,-cap,cap);
  }
  int target=lease.target_raw();
  if (lease.finish_ms) {
    // Always check physical centre, not the artificial bias, against the
    // newest HID sample. A crossing or a stale launch cannot pull through.
    const int angle=g29range::angle10(position);
    const int dist=angle<0?-angle:angle;
    if (dist<=15 || dist>600 || angle*command<=0) return {0x13};
    const int cap=finish_cap(dist,lease.finish_ms,lease.takeup_pct);
    command=std::clamp(command,-cap,cap);
    const int bias=finish_bias(dist,lease.finish_ms,lease.takeup_pct);
    target+=angle<0?bias:-bias;
  }
  const unsigned limit=lease.turn_origin ? std::min(lease.turn_limit,turn_clip(lease,position)) :
                                      clip(command,lease.center,position);
  if (!limit) return {0x13};
  const unsigned d=unsigned(target)>>5;
  // Symmetric high-resolution spring. Vary both the slope and the clip:
  // a change in clip alone is imperceptible below saturation.
  const unsigned k=std::max(lease.extra_k,15*limit/255); // V5.3 native mapping. K=0 is not STOP.
  return {std::uint8_t(refresh?0x1c:0x11),0x0b,std::uint8_t(d>>3),std::uint8_t(d>>3),
          std::uint8_t(k*17),std::uint8_t((d&7)*34),std::uint8_t(limit)};
}
// Do not replay a force based on an expired copy of the input, even when
// the USB task has received a newer report in the meantime. Only F0 OFF
// can pass both packet creation and the final submit check in that gap.
inline Packet timed_packet(const Lease& l,int position,bool refresh,std::uint32_t now) {
  return l.valid(now) ? packet(l,position,refresh) : Packet{0x13};
}
} // namespace rc::usb::proto
