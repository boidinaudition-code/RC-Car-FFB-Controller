#pragma once
#include "wire/codec.hpp"
#include <array>
#include <algorithm>
#include <cstdint>

namespace bench {
// Dedicated bench envelope, NOT a driving v5 message. Six signed milli-SI axes.
using Axes = std::array<int32_t,6>;
using Frame = std::array<uint8_t,42>;
constexpr uint32_t ttl_ms=500; // RX silence only; no common RF clock
inline void put(uint8_t* p,uint64_t v,unsigned n) {
  for(unsigned i=0;i<n;++i,v>>=8) p[i]=static_cast<uint8_t>(v);
}
inline uint64_t get(const uint8_t* p,unsigned n) {
  uint64_t v=0; while(n) v=(v<<8)|p[--n]; return v;
}
inline Frame encode(uint64_t boot,uint32_t seq,const Axes* axes) {
  Frame f{'I','B',1,static_cast<uint8_t>(axes!=nullptr)};
  put(&f[4],boot,8); put(&f[12],seq,4);
  if(axes) for(unsigned i=0;i<6;++i) put(&f[16+4*i],static_cast<uint32_t>((*axes)[i]),4);
  put(&f[40],rc::wire::crc16({f.data(),40}),2); return f;
}
enum class State { LinkLost, Unavailable, Measured };
struct Receiver {
  Axes axes{};
  State state(uint32_t now) {
    if(now-received>=ttl_ms) invalidate();
    return current;
  }
  void invalidate() { current=State::LinkLost; axes={}; }
  bool accept(const uint8_t* p,size_t n,uint32_t rx,uint32_t now) {
    if(!p || n!=Frame{}.size() || p[0]!='I' || p[1]!='B' || p[2]!=1 || p[3]>1 ||
       get(p+40,2)!=rc::wire::crc16({p,40})) return false;
    const auto id=get(p+4,8); const auto seq=get(p+12,4);
    if(!id || (boot && boot!=id) || seq<=last) return false;
    Axes next{};
    for(unsigned i=0;i<6;++i) {
      auto u=get(p+16+4*i,4); auto v=static_cast<int64_t>(u)-(u>=0x80000000ULL ? 0x100000000LL : 0);
      const int bound=i<3 ? 153768 : 34208; // rounded 15.68 g / 1960 deg/s in milli-SI
      if(v < -bound || v > bound || (!p[3] && v)) return false;
      next[i]=static_cast<int32_t>(v);
    }
    boot=id; last=seq; // keep high-water even when a queued packet expired
    if(now-rx>=ttl_ms) { invalidate(); return false; }
    received=rx; axes=next; current=p[3]?State::Measured:State::Unavailable; return true;
  }
 private:
  uint64_t boot{}; uint32_t last{},received{}; State current=State::LinkLost;
};
}
