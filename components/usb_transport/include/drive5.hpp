#pragma once
#include "drive_lease.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace rc::usb::drive5 {
// The console can only publish a new run through permit4 + queue4. Updating
// 'last' alone can never revive a stopped slot. USB owns all effect state.
enum Gate : unsigned { Closed, Live, Released };
inline std::atomic<unsigned> checked_epoch{}, first{}, last{}, prepared{};
inline std::atomic<Gate> gate{Closed};
inline void begin(unsigned now, unsigned issued) {
  prepared=issued; first=now; last=now; gate=Live;
}
inline void begin(unsigned now) { begin(now,now); }
inline void cancel() { gate=Closed; }
inline void release() {
  Gate expected=Live;
  gate.compare_exchange_strong(expected,Released);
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
struct Run {
  using Packet=std::array<std::uint8_t,7>;
  Packet tx{};
  unsigned updated{}, updates{}, peak{};
  // Slot F0 only. Protocol v1.6 high resolution spring, D1=D2 in 11 bits.
  // Never rely on whatever default spring parameters were left in the wheel.
  static Packet encode(DriveMode mode,int center,unsigned cap,bool refresh,unsigned elapsed) {
    if (!direction(mode) || !cap || cap>6 || center<29768 || center>35768 ||
        elapsed>=5000 || (!refresh && elapsed)) return {};
    Packet p{};
    p[0]=refresh?0x1c:0x11;
    const unsigned ramp=std::min(elapsed,1000u);
    if (spring(mode)) {
      const unsigned d=unsigned(center+(mode==DriveMode::SpringOffset?900:0))>>5;
      p[1]=0x0b;
      p[2]=p[3]=std::uint8_t(d>>3);
      p[4]=0x88;
      p[5]=std::uint8_t((d&7)*34);
      p[6]=std::uint8_t(1+(2*cap-1)*ramp/1000);
    } else {
      p[2]=std::uint8_t(128+direction(mode)*int(cap*ramp/1000));
    }
    return p;
  }
  unsigned magnitude() const {
    return tx[1]==0x0b?tx[6]:(tx[2]>=128?tx[2]-128:128-tx[2]);
  }
};
}
