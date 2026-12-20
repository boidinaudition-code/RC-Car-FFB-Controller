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
      recent(now,prepared.load(),10000) && recent(now,start,5000) &&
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
inline unsigned scale(DriveMode mode) { return spring(mode)?255u:127u; }
inline unsigned ceiling(DriveMode mode,unsigned cap) {
  return direction(mode) && validDriveCap(cap) ? cap*scale(mode)/1000u : 0u;
}
struct Limits {
  // Volatile, local to the USB owner and copied to the station snapshot.
  // Never transfer qualification between sign, effect or device sessions.
  unsigned max_for(DriveMode mode) const {
    return direction(mode)?levels_[index(mode)]:0;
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
  std::array<unsigned,4> levels_{75,75,75,75};
};
#endif
struct Run {
  using Packet=std::array<std::uint8_t,7>;
  Packet tx{};
#ifdef G29_FFB_DRIVE_V5_1
  bool manual{};
  unsigned peak_permille(DriveMode mode) const { return 1000u*peak/scale(mode); }
#endif
  unsigned updated{}, updates{}, peak{};
  // Slot F0 only. Protocol v1.6 high resolution spring, D1=D2 in 11 bits.
  // Never rely on whatever default spring parameters were left in the wheel.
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
  unsigned magnitude() const {
    return tx[1]==0x0b?tx[6]:(tx[2]>=128?tx[2]-128:128-tx[2]);
  }
};
}
