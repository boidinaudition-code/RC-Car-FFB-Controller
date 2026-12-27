#include "d1_radio.hpp"
#include <cassert>
#include <cstdio>

namespace {
using namespace d1;
// Native transport double only; this does not emulate RF or encryption.
const Pair local{{2,1,1,1,1,1},{2,2,2,2,2,2},6,{1},{2},true};
struct Driver {
    unsigned now=0,send_count=0,stop_count=0;
    bool open_ok=true,match=true,rng=true,submit=true;
    std::uint8_t *pending=nullptr;
    bool open(const Pair& cfg,void(*)(std::uint8_t*,std::uint8_t*,std::uint8_t),void(*)(std::uint8_t*,std::uint8_t)) {
        return open_ok && cfg.car==local.car && cfg.lmk==local.lmk;
    }
    void close() { ++stop_count; }
    bool paired(const Pair&) const { return match; }
    bool send(std::uint8_t* b,int len) { assert(len==2); ++send_count; pending=b; return submit; }
    bool nonce(std::uint64_t& v) { v=123; return rng; }
    unsigned millis() const { return now; }
};
using Link=Radio<Driver>;
}
int main() {
    Driver sdk;
    Link radio(sdk); Pair cfg=local;
    std::uint8_t b[2]={42,33};
    assert(!radio.encrypted_peer_ready() && !radio.try_send({b,2}));
    assert(radio.begin(cfg)); assert(radio.encrypted_peer_ready());
    std::uint64_t value=0; assert(radio.fresh_nonce(value) && value);
    sdk.rng=false; assert(!radio.fresh_nonce(value));
    sdk.now=7; Link::onRx(cfg.station.data(),b,2); sdk.now=8; b[0]=1;
    Packet pkt; assert(radio.pop(pkt) && pkt.ms==7 && pkt.bytes[0]==42);
    assert(radio.try_send({b,2}) && !radio.canSend()); b[0]=2;
    assert(sdk.pending[0]==1 && !radio.try_send({b,2}) && sdk.send_count==1);
    Link::onTx(cfg.station.data(),0); assert(radio.canSend());
    for (unsigned i=0;i<8;i++) Link::onRx(cfg.station.data(),b,2);
    assert(radio.fault() && !radio.pop(pkt));
    radio.close(); assert(!radio.encrypted_peer_ready());
    Link::onRx(cfg.station.data(),b,2); assert(!radio.pop(pkt));
    auto with=[&](auto test) { Driver mock; Link x(mock); assert(x.begin(local)); test(mock,x); x.close(); };
    with([&](Driver& m,Link& r){ m.match=false; assert(r.fault() && !r.try_send({b,2})); });
    with([&](Driver& m,Link& r){ m.submit=false; assert(!r.try_send({b,2}) && r.fault()); });
    with([&](Driver&,Link& r){ assert(r.try_send({b,2})); Link::onTx(cfg.car.data(),0); assert(r.fault()); });
    with([&](Driver&,Link& r){ assert(r.try_send({b,2})); Link::onTx(cfg.station.data(),1); assert(r.fault()); });
    with([&](Driver& m,Link& r){ assert(r.try_send({b,2})); m.now=119; assert(!r.fault()); m.now++; assert(r.fault()); });
    for (int i=0;i<3;++i) {
        Driver m; Link x(m); auto bad=local;
        if(i==0) bad.car[5]=77;
        if(i==1) bad.lmk={};
        if(i==2) m.match=false;
        assert(!x.begin(bad) && !x.encrypted_peer_ready());
    }
    puts("OK radio: synthetic SDK, fail closed, callbacks, deadlines and identity");
}
