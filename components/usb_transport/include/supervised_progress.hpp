#pragma once
#include <atomic>
#include <cstdint>

namespace rc::supervised {
inline std::atomic<unsigned> usb_cycles{},station_cycles{},model_cycles{},feeds{};
inline std::atomic<bool> stop_needed{}, stalled{};

// The supervisor consumes a complete set of independent heartbeats.
// Never use a mutex shared with the USB client on this path.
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
