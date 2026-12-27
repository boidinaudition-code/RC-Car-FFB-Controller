#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace rc::usb::center53 {
constexpr unsigned sessionMs=30000;
inline std::atomic<unsigned> requested{}; // per mille, sole writer is the UART task

// USB range remains 900 degrees. Use both calibrated half-spans independently.
struct Axis {
  unsigned left{}, right{};
  bool valid(int center) const {
    if (center<29768 || center>35768 || left>=unsigned(center) ||
        right<=unsigned(center) || right>65535) return false;
    const auto lo=unsigned(center)-left, hi=right-unsigned(center);
    return lo>=13107 && hi>=13107 && 2*lo<=3*hi && 2*hi<=3*lo;
  }
  int span(int center,int raw) const {
    return raw<center ? center-int(left) : int(right)-center;
  }
  bool inside(int center,int raw) const {
    return valid(center) && raw>=0 && raw<=65535 &&
      (raw<center ? center-raw : raw-center)*10<=3*span(center,raw);
  }
  int angle10(int center,int raw) const {
    return valid(center) && raw>=0 && raw<=65535 ? (raw-center)*4500/span(center,raw) : 0;
  }
};

inline bool gain(std::string_view text,unsigned& cap) {
  if (text.empty() || text.size()>3 || text.front()=='0') return false;
  unsigned pct=0;
  for (const char digit:text) {
    if (digit<'0' || digit>'9') return false;
    pct=pct*10+unsigned(digit-'0');
  }
  if (pct>100) return false;
  cap=10*pct;
  return true;
}

// A GET_REPORT and an interrupt report can share the same USB service
// timestamp. Charge the full path of the group, not just its net movement.
struct StepGuard {
  static constexpr unsigned initial=300, per_ms=90, maximum=1800;
  unsigned interval{}, path{}, peak_raw{}, peak_ms{}, peak_limit{};
  int net{}, previous{};

  // Positions relative to the calibrated centre. The caller rejects HID gaps
  // >= 30 ms before this check. A zero interval never creates another budget.
  bool accept(int from,int to,unsigned dt,bool live) {
    if (dt) {
      interval=dt;
      previous=net;
      net=0;
      path=0;
    }
    if (from==to) return true;
    const int start=from-net;
    net=to-start;
    path+=unsigned(std::abs(to-from));
    // Allow a return from either side. Through zero or moving outwards, a
    // larger step needs a preceding interval moving in the same direction.
    const bool inward=(start>0 && to>=0 && to<start) || (start<0 && to<=0 && to>start);
    const bool continuing=(previous>=32 && net>0) || (previous<=-32 && net<0);
    const unsigned limit=live && (inward || continuing) ?
        std::clamp(interval*per_ms,initial,maximum) : initial;
    if (path>peak_raw || path>limit) {
      peak_raw=path;
      peak_ms=interval;
      peak_limit=limit;
    }
    return path<=limit;
  }
};

struct Spring {
  StepGuard step{};
  using Packet=std::array<std::uint8_t,7>;
  unsigned acknowledged{}, demand{}, movementTime{};
  int direction{}, anchor{};
  bool live{};
  // No automatic gain buildup on a stationary or frozen axis. Qualify during
  // the first natural movement, with two distinct service timestamps.
  void sample(int delta,unsigned now) {
    const int side=delta>=144?1:(delta<=-144?-1:0);
    if (!live && (!side || side!=direction)) {
      direction=side;
      anchor=delta;
      movementTime=now;
      return;
    }
    if (now==movementTime) return;
    if (!live && (delta-anchor)*side>=8) live=true;
    if (live && (delta-anchor>=8 || anchor-delta>=8)) {
      movementTime=now;
      anchor=delta;
    }
  }
  // One symmetric native F0 spring. No constant, offset, custom polarity
  // or hardware range change. K=0 isn't off. Zero gain always uses STOP.
  Packet packet(int center,bool refresh,unsigned now) const {
    if (center<29768 || center>35768 || demand<10 || demand>1000 ||
        demand%10 || acknowledged>255 || (refresh && !acknowledged)) return {};
    const unsigned d=unsigned(center)>>5;
    // A held wheel may resist at the existing level, but it must not
    // gain strength indefinitely on frozen reports. Reductions always apply.
    const unsigned step=now-movementTime<250?1u:0u;
    const unsigned limit=refresh && live ? std::min(acknowledged+step,demand*255/1000) : 1;
    const unsigned k=15*limit/255;
    return {std::uint8_t(refresh?0x1c:0x11),0x0b,std::uint8_t(d>>3),std::uint8_t(d>>3),
            std::uint8_t(k*17),std::uint8_t((d&7)*34),std::uint8_t(limit)};
  }
};
}
