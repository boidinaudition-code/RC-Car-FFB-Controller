#pragma once
#include "drive_lease.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace rc::usb::drive5 {
// The console can only publish a new run through permit4 + queue4. Updating
// 'last' alone can never revive a stopped slot. USB owns all effect state.
enum Gate : unsigned { Closed, Live, Released, OperatorUp };
inline std::atomic<unsigned> checked_epoch{}, first{}, last{}, prepared{};
inline std::atomic<Gate> gate{Closed};
inline void begin(unsigned now, unsigned issued) {
  prepared=issued; first=now; last=now; gate=Live;
}
inline void begin(unsigned now) { begin(now,now); }
inline void cancel() { gate=Closed; }
inline void release(bool manual=false) {
  Gate expected=Live;
  gate.compare_exchange_strong(expected,manual?OperatorUp:Released);
}
inline bool recent(unsigned now, unsigned at, unsigned limit) {
  // A concurrent UART timestamp can be one USB service tick ahead.
  return now-at<limit || at-now<=10;
}
inline bool held(unsigned epoch,unsigned start,unsigned now) {
  return epoch && epoch==checked_epoch.load() && start==first.load() &&
#ifdef G29_FFB_DRIVE_V5_3
      recent(now,start,center53::sessionMs) &&
#else
      recent(now,prepared.load(),10000) && recent(now,start,5000) &&
#endif
      recent(now,last.load(),250) && gate.load()==Live;
}
inline bool spring(DriveMode mode) { return mode==DriveMode::Spring || mode==DriveMode::SpringOffset; }
inline int direction(DriveMode mode) {
  if (spring(mode) || mode==DriveMode::Positive) return 1;
  return mode==DriveMode::Negative ? -1 : 0;
}
inline const char* name(DriveMode mode) {
  switch (mode) {
    case DriveMode::Spring: return "spring";
    case DriveMode::SpringOffset: return "offset";
    case DriveMode::Positive: return "positive";
    case DriveMode::Negative: return "negative";
    default: return "none";
  }
}
#ifdef G29_FFB_DRIVE_V5_1
// All caps are per mille of the *digital* range. The default spring uses CLIP,
// not a constant-force byte. Its delivered force also depends on deflection.
inline constexpr unsigned rampMs=2000;
inline unsigned scale(DriveMode mode) { 
#ifdef G29_FFB_DRIVE_V5_2
  (void)mode; return 127u;
#else
  return spring(mode)?255u:127u;
#endif
 }
inline unsigned ceiling(DriveMode mode,unsigned cap) {
  return direction(mode) && validDriveCap(cap) ? cap*scale(mode)/1000u : 0u;
}
struct Limits {
  // Volatile, local to the USB owner and copied to the station snapshot.
  // Never transfer qualification between sign, effect or device sessions.
  unsigned max_for(DriveMode mode) const {
#ifdef G29_FFB_DRIVE_V5_3
    return mode==DriveMode::Spring ? 1000 : 0;
#else
    return direction(mode)?levels_[index(mode)]:0;
#endif
  }
  bool allows(DriveMode mode,unsigned cap) const {
    return validDriveCap(cap) && cap<=max_for(mode);
  }
  void advance(DriveMode mode,unsigned cap) {
    if (allows(mode,cap) && cap==max_for(mode) && cap<300)
      levels_[index(mode)]=cap+25;
  }
 private:
  static unsigned index(DriveMode mode) { return unsigned(mode)-unsigned(DriveMode::Spring); }
  std::array<unsigned,4> levels_{
#ifdef G29_FFB_DRIVE_V5_2
    300,300,
#else
    75,75,
#endif
    75,75};
};
#endif
struct Run {
  using Packet=std::array<std::uint8_t,7>;
  Packet tx{};
#ifdef G29_FFB_DRIVE_V5_3
  center53::Spring native{};
#endif
#ifdef G29_FFB_DRIVE_V5_2
  int previous{}, velocity{}, command{};
  // Positive Logitech code moves left. Position increases to the right.
  // Velocity is expressed in encoder counts per 20 ms.
  Packet dynamic(DriveMode mode,int center,int raw,unsigned cap,Tuning tune,
                 bool refresh,unsigned elapsed,unsigned now) {
    if (!spring(mode) || !validDriveCap(cap) || !tune.valid() || elapsed>=5000 ||
        center<29768 || center>35768 || raw<center-1800 || raw>center+1800) return {};
    if (!refresh) {
      previous=raw; velocity=command=0;
      return {0x11,0,128,0,0,0,0};
    }
    const unsigned dt=now-updated;
    if (dt<20 || dt>=40) return {};
    velocity=(velocity+(raw-previous)*20/int(dt))/2;
    previous=raw;
    // Hands-free step response. Return the target smoothly in 600 ms.
    const int target=mode==DriveMode::SpringOffset ?
        900*std::clamp(2600-int(elapsed),0,600)/600 : 0;
    const int x=raw-center-target;
    const int error=x-std::clamp(x,-48,48);
    const int magnitude=error<0?-error:error;
    const int speed=velocity<0?-velocity:velocity;
    // Static assist fades near the target and with motion. No positive
    // velocity feedback. Damping always opposes measured motion.
    const int assist=(tune.k ? int(tune.friction) : 0)*2*std::min(400,magnitude)*std::max(0,80-speed)/32000;
    const int desired=error*int(tune.k)/250 + int(tune.damping)*velocity/24
        + (error<0?-assist:assist);
    const int limit=int(ceiling(mode,cap)*std::min(elapsed,rampMs)/rampMs);
    const int goal=std::clamp(desired,-limit,limit);
    if ((goal<0 && command>0) || (goal>0 && command<0)) command=0;
    else if (goal>0) command=std::min(goal,command+1);
    else if (goal<0) command=std::max(goal,command-1);
    else command=0;
    return {0x1c,0,std::uint8_t(128+command),0,0,0,0};
  }
#endif
#ifdef G29_FFB_DRIVE_V5_1
  bool manual{};
  unsigned peak_permille(DriveMode mode) const { return 1000u*peak/scale(mode); }
#endif
  unsigned updated{}, updates{}, peak{};
  // Slot F0 only. Protocol v1.6 high resolution spring, D1=D2 in 11 bits.
  // Never rely on whatever default spring parameters were left in the wheel.
#ifndef G29_FFB_DRIVE_V5_3
  static Packet encode(DriveMode mode,int center,unsigned cap,bool refresh,unsigned elapsed) {
    if (!direction(mode) || !validDriveCap(cap) || center<29768 || center>35768 ||
        elapsed>=5000 || (!refresh && elapsed)) return {};
    Packet p{};
    p[0]=refresh?0x1c:0x11;
#ifdef G29_FFB_DRIVE_V5_1
    const unsigned ramp=std::min(elapsed,rampMs);
    const unsigned maximum=ceiling(mode,cap);
#else
    const unsigned ramp=std::min(elapsed,1000u);
#endif
#ifdef G29_FFB_DRIVE_V5_2
    if (spring(mode)) return {};
#endif
    if (spring(mode)) {
      const unsigned d=unsigned(center+(mode==DriveMode::SpringOffset?900:0))>>5;
      p[1]=0x0b;
      p[2]=p[3]=std::uint8_t(d>>3);
#ifdef G29_FFB_DRIVE_V5_1
      // Gradually raise both K coefficients too. Raising CLIP alone would
      // have no effect when the spring is below saturation.
      const unsigned extra=cap>50 ? (7*(std::min(cap,200u)-50)+75)/150 : 0;
      const unsigned slope=8+extra*ramp/rampMs;
      p[4]=std::uint8_t(slope*17);
#else
      p[4]=0x88;
#endif
      p[5]=std::uint8_t((d&7)*34);
#ifdef G29_FFB_DRIVE_V5_1
      p[6]=std::uint8_t(1+(maximum-1)*ramp/rampMs);
#else
      p[6]=std::uint8_t(1+(2*cap-1)*ramp/1000);
#endif
    } else {
#ifdef G29_FFB_DRIVE_V5_1
      p[2]=std::uint8_t(128+direction(mode)*int(maximum*ramp/rampMs));
#else
      p[2]=std::uint8_t(128+direction(mode)*int(cap*ramp/1000));
#endif
    }
    return p;
  }
#endif
  unsigned magnitude() const {
    return tx[1]==0x0b?tx[6]:(tx[2]>=128?tx[2]-128:128-tx[2]);
  }
};
}
