#include <Arduino.h>
#include "pulses.hpp"

void setup();
void loop();
namespace {
constexpr uint32_t signal=1u<<RC_SCOPE_PIN;
void input(const std::string& line) {
    for (const auto c:line) Serial.in.push_back(c);
    loop();
}
void advance(uint32_t delta) { sim::us+=delta; loop(); }
void noRestart() {
    const auto count=sim::edges.size();
    assert(!sim::outputs);
    GPI=0;
    if (sim::timer_ticks) expire();
    advance(30000);
    input("SCOPE REF\n");
    advance(10000);
    advance(20000);
    assert(!sim::outputs && sim::edges.size()==count);
    assert(Serial.out.find("LOCK")!=std::string::npos && !rc::pwm::healthy());
}
} // namespace

// A fresh process for every boot; the hardware trip has no software reset.
int main(int argc,char** argv) {
    assert(argc==2);
    const std::string id=argv[1];
    if (id=="wrap" || id=="rx-wrap") sim::us=UINT32_MAX-45000u;
    if (id=="open") GPI=1u<<D5;
    if (id=="txfull") Serial.space=0;
    setup(); loop();
    assert(sim::nc && sim::contact && sim::timer && !sim::outputs);
    assert(sim::enabled==((1u<<D6)|(1u<<D7)) && !sim::timer_ticks);
    advance(29999);
    assert(Serial.out.find("READY")==std::string::npos);
    if (id=="early") input("SCOPE REF\n");
    if (id=="queued") Serial.in.push_back('S');
    advance(1);
    if (id=="txfull") { input("SCOPE REF\n"); Serial.space=127; loop(); }
    if (id=="open" || id=="queued" || id=="early" || id=="txfull") {
        assert(sim::edges.empty()); noRestart(); return 0;
    }
    assert(Serial.out.find(RC_SCOPE_PIN==12 ? "D6 READY" : "D7 READY")!=std::string::npos);
    if (id=="idle") { advance(3000000); assert(sim::edges.empty()); return 0; }
    if (id=="rx-backlog" || id=="rx-deadline" || id=="rx-wrap") {
        // First byte already in the FIFO: delay the *reader*, not the sender.
        Serial.in.push_back('S');
        sim::us+=id=="rx-backlog" ? 260000u : 240000u;
        input("COPE REF\n");
        advance(10000);
        assert(sim::edges.empty() && Serial.out.find("LOCK")!=std::string::npos);
        noRestart(); return 0;
    }
    if (id=="rx-fresh") {
        advance(3000000); // Last known empty read after idling.
        sim::us+=239999u; // Still fresh after the 10 ms quiet period.
    }
    if (id=="overrun") Serial.overrun=true;
    if (id=="error") Serial.rx_error=true;
    if (id=="bounce") sim::contact();
    const uint32_t width=id=="low" ? 1450 : id=="top" ? 1550 : 1500;
    if (id=="raw") input("SCOPE 1500\n");
    else if (id=="double") input("SCOPE REF\nSCOPE REF\n");
    else input(id=="low" ? "SCOPE LOW\n" : id=="top" ? "SCOPE TOP\n" : "SCOPE REF\r\n");
    advance(9999); assert(sim::edges.empty());
    if (id=="pending") sim::inject_pending=true;
    if (id=="extra") Serial.in.push_back('!');
    advance(id=="stale" ? 240001 : 1);
    if (id=="overrun" || id=="error" || id=="pending" || id=="double" || id=="raw" ||
        id=="bounce" || id=="extra" || id=="stale" || (RC_SCOPE_PIN==13 && width!=1500)) {
        assert(sim::edges.empty()); noRestart(); return 0;
    }
    const auto t0=sim::us;
    for (unsigned i=0;i<5;++i) {
        assert(sim::outputs==signal && sim::timer_ticks==5*width);
        assert(sim::edges.size()==2*i+1 && sim::edges.back().us==t0+i*20000);
        if (id=="stop" || id=="rx-active" || id=="level" || id=="rx-error-active") {
            sim::us+=400;
            if (id=="stop") { sim::contact(); assert(!sim::outputs); }
            if (id=="level") GPI=1u<<D5;
            if (id=="rx-active") input("S");
            if (id=="rx-error-active") Serial.overrun=true;
            loop(); noRestart(); return 0;
        }
        if (id=="no-irq") { advance(width+26); noRestart(); return 0; }
        sim::us+=id=="late-irq" ? width+26 : id=="early-irq" ? width-1 : width;
        expire();
        assert(!sim::outputs);
        if (id=="stall") { advance(100000); noRestart(); return 0; }
        loop();
        if (id=="late-irq" || id=="early-irq") { noRestart(); return 0; }
        if (id=="late-loop") { advance(20251-width); noRestart(); return 0; }
        assert(sim::edges.size()==2*i+2 && sim::edges.back().us==t0+i*20000+width);
        advance(20000-width);
    }
    assert(id=="ref" || id=="low" || id=="top" || id=="wrap" || id=="rx-fresh");
    assert(sim::edges.size()==10 && !sim::outputs && !sim::timer_ticks);
    assert(Serial.out.find("DONE")!=std::string::npos && rc::pwm::healthy());
    noRestart();
}
