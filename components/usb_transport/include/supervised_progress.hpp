#pragma once
#include <atomic>
#include <cstdint>

namespace rc::supervised {
inline std::atomic<unsigned> usb_cycles{},station_cycles{},model_cycles{},feeds{};
inline std::atomic<bool> stop_needed{}, stalled{};

// The supervisor consumes a complete set of independent heartbeats.
// Never use a mutex shared with the USB client on this path.
#if defined(G29_FFB_SUPERVISED_V2) || defined(G29_FFB_SUPERVISED_V4)
enum class Target : unsigned { None, Model, Usb, Station, Monitor, Irq, Rtc };
#ifdef G29_FFB_SUPERVISED_V3
inline std::atomic<unsigned> led_epoch{}, led_request{}, led_result{};
#endif
inline bool confirmed(unsigned epoch,unsigned ack,unsigned count) {
  return epoch && epoch==ack && count;
}
inline std::atomic<Target> requested{Target::None};
struct StopGuard {
  unsigned epoch{}, since{};
  bool expired(bool active,unsigned current,unsigned ack,unsigned count,unsigned now) {
    if (!active || confirmed(current,ack,count)) { epoch=0; return false; }
    if (!epoch || epoch!=current) { epoch=current; since=now; }
    return now-since>=500;
  }
};
inline void (*inject_hook)(Target)=nullptr;
inline void checkpoint(Target t) {
  if (requested.load()==t) inject_hook(t);
}
#endif
struct Progress {
  unsigned usb{},station{},model{};
  std::uint32_t last{};
  bool advance(unsigned u,unsigned s,unsigned m,std::uint32_t now) {
    if (u==usb || s==station || m==model) return false;
    usb=u; station=s; model=m; last=now;
    return true;
  }
  bool overdue(std::uint32_t now) const { return now-last>=100; }
};

struct Link {
  bool seen{};
  unsigned epoch{};
  unsigned errors{};
  bool fault(bool native,bool fresh,unsigned current,unsigned err,bool bad) {
    const bool lost=seen && (!native || !fresh || current!=epoch);
    const bool increased=err!=errors;
    errors=err;
    if (native && fresh) { seen=true; epoch=current; }
    else seen=false;
    return lost || increased || bad;
  }
};
}
