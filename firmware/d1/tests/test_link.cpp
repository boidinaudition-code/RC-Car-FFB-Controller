#include "d1_link.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace d1;
// Synthetic identities; never provision a device with this test vector.
constexpr Pair pair{{2,0,0,0,0,1},{2,0,0,0,0,2},1,{1},{2},true};
int main() {
    assert(valid(pair));
    Pair p=pair; p.channel=0; assert(!valid(p));
    p.channel=11; assert(valid(p)); p.channel=12; assert(!valid(p));
    p=pair; p.car=p.station; assert(!valid(p));
    p=pair; p.station[0]=1; assert(!valid(p));
    p=pair; p.car={}; assert(!valid(p));
    p=pair; p.pmk={}; assert(!valid(p));
    p=pair; p.lmk=p.pmk; assert(!valid(p));
    p=pair; p.isolated=false; assert(!valid(p));
    RxQueue q;
    Packet pkt; std::uint8_t raw[129]={8,9};
    assert(!q.pop(pkt));
    q.push(pair.station, pair.car.data(),raw,2,10);
    q.push(pair.station, nullptr,raw,2,10);
    q.push(pair.station, pair.station.data(),nullptr,2,10);
    q.push(pair.station, pair.station.data(),raw,0,10);
    q.push(pair.station, pair.station.data(),raw,sizeof(raw),10);
    assert(!q.pop(pkt) && !q.failed());
    for (unsigned j=0;j<90;++j) {
        for (unsigned i=0;i<q.capacity;++i) {
            raw[0]=static_cast<std::uint8_t>(i);
            q.push(pair.station,pair.station.data(),raw,128,100+i);
        }
        raw[0]=99;
        for (unsigned i=0;i<q.capacity;++i) {
            assert(q.pop(pkt) && pkt.size==128 && pkt.ms==100+i && pkt.bytes[0]==i);
        }
        assert(!q.pop(pkt));
    }
    for (unsigned i=0;i<=q.capacity;++i) q.push(pair.station,pair.station.data(),raw,2,i);
    assert(q.failed() && !q.pop(pkt));
    q.clear(); assert(!q.failed() && !q.pop(pkt));
    TxSlot tx;
    constexpr std::uint32_t t=UINT32_MAX-55;
    assert(tx.idle() && !tx.start({raw,129}, t) && !tx.start({},t));
    assert(tx.start({raw,2},t)); raw[0]=0;
    assert(tx.data()[0]==99 && tx.size()==2 && !tx.start({raw,2},t));
    assert(!tx.expired(t+119)); assert(tx.expired(t+120));
    tx.finish(true,t+120); assert(!tx.idle() && tx.failed());
    TxSlot ok; assert(ok.start({raw,2},t)); ok.finish(true,t+5); assert(ok.idle());
    assert(ok.start({raw,2},t+8)); ok.finish(false,t+10); assert(ok.failed() && !ok.idle());
    StopLatch stop; assert(!stop.closed());
    assert(!stop.poll(true,1,t)); assert(stop.poll(true,1,t+30));
    assert(!stop.poll(true,2,t+31)); // brief NC opening captured between two polls
    assert(!stop.poll(false,2,t+32)); assert(!stop.poll(true,2,t+39));
    assert(stop.poll(true,2,t+75)); assert(!stop.poll(false,3,t+76));
    puts("OK link: pair, source, bounds, copy, overflow, wrap, TX, NC edge");
}
