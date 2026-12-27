#include "d1_bench.hpp"
#include <cassert>
#include <cstring>

using namespace rc::contracts;
namespace bench=rc::prototype::d1_bench;

struct Peer final : rc::radio::Backend {
  bool ready{true}, accept{true};
  unsigned calls{};
  Bytes sent{};
  bool encrypted_peer_ready() const override { return ready; }
  bool fresh_nonce(std::uint64_t& n) override { n=42; return true; }
  bool try_send(Bytes b) override { ++calls; sent=b; return accept; }
};

int main() {
  Peer peer;
  bench::Backend guard(peer);
  rc::wire::Codec codec;
  std::array<std::uint8_t,kMaxDecodedBytes> buf{};
  auto encode=[&](RadioFrame frame,Direction dir=Direction::StationToCar) {
    const auto size=codec.encode_radio(frame,dir,{buf.data(),buf.size()});
    assert(size.value);
    return Bytes{buf.data(),*size.value};
  };
  auto check=[&](Bytes b,bool pass) {
    const auto before=peer.calls;
    assert(guard.try_send(b)==(pass && peer.accept));
    assert(peer.calls==before+unsigned(pass));
    if (pass) assert(peer.sent.size==b.size && !std::memcmp(peer.sent.data,b.data,b.size));
  };
  check({},false);
  check(encode({{RadioType::Offer,1,2},{}},Direction::CarToStation),false);
  check(encode({{RadioType::ImuCalReq,1,2,3},ImuCalRequest{1,1,ImuAction::Begin,1}}),false);
  check(encode({{RadioType::Hello,1},{}},Direction::StationToCar),true);
  check(encode({{RadioType::Confirm,1,2,1},{}}),true);
  const RadioHeader h{RadioType::Command,1,2,3,2,true};
  for (unsigned flags=0;flags<=30;flags+=2) {
    SafetyOutput s{};
    s.request_stop=flags&kCommandStop; s.request_disarm=flags&kCommandDisarm;
    s.request_arm=flags&kCommandArm; s.run_allowed=flags&kCommandRun;
    const auto safe=bench::command(s);
    assert(safe.flags==(s.request_stop?kCommandStop:s.request_disarm?kCommandDisarm:0));
    assert(!safe.steering && !safe.accelerator && !safe.brake);
    // All wire-encodable combinations, including mixed urgent + drive flags.
    if (s.request_arm && s.run_allowed && !s.request_stop && !s.request_disarm) continue;
    Command c{}; c.flags=flags;
    check(encode({h,c}),flags==0 || flags==kCommandStop || flags==kCommandDisarm);
    if (s.request_arm && !s.request_stop && !s.request_disarm) continue;
    c.steering=-1; check(encode({h,c}),false);
    c.steering=0; c.accelerator=1; check(encode({h,c}),false);
    c.accelerator=0; c.brake=1; check(encode({h,c}),false);
  }
  const auto b=encode({h,Command{}});
  peer.ready=false; check(b,false);
  peer.ready=true; peer.accept=false; check(b,true);
  peer.accept=true; check({b.data,b.size-1},false);
  buf[b.size-1]^=1; check(b,false);
}
