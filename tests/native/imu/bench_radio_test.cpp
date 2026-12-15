#include "observation.hpp"
#include <cassert>
using namespace bench;
int main() {
  Receiver r;
  const Axes axes{1,-2,3,-4,5,-6};
  auto a=encode(7,1,&axes);
  assert(r.state(0)==State::LinkLost);
  assert(r.accept(a.data(),a.size(),100,100));
  assert(r.axes==axes && r.state(100)==State::Measured);
  assert(!r.accept(a.data(),a.size(),400,400));
  assert(r.state(100+ttl_ms-1)==State::Measured);
  assert(r.state(100+ttl_ms)==State::LinkLost);
  assert(!r.accept(a.data(),a.size(),900,900));
  auto b=encode(7,2,nullptr);
  assert(r.accept(b.data(),b.size(),901,901));
  assert(r.state(901)==State::Unavailable && r.axes==Axes{});
  auto c=encode(7,3,&axes);
  assert(!r.accept(c.data(),c.size(),910,910+ttl_ms));
  assert(r.state(910+ttl_ms)==State::LinkLost);
  auto d=encode(7,4,&axes);
  assert(!r.accept(d.data(),d.size()-1,1800,1800));
  d.back()^=1; assert(!r.accept(d.data(),d.size(),1800,1800)); d.back()^=1;
  assert(r.accept(d.data(),d.size(),1800,1800));
  assert(r.state(1800)==State::Measured && r.axes==axes);
  auto other=encode(8,1,&axes);
  assert(!r.accept(other.data(),other.size(),1900,1900));
}
