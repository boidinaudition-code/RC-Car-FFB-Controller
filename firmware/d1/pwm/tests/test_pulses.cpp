// Exercise the real edge writer, including the ISR registered by begin().
#include <Arduino.h>
#include "pulses.hpp"
using namespace rc::pwm;
using namespace sim;
constexpr uint32_t steer=1u<<D6, esc=1u<<D7;

int main() {
    us=0xfffff000u;
    begin();
    assert(contact && timer && !timer_ticks && edges.empty());
    assert(healthy() && !busy());
    // Two independently timed channels. No automatic rising edge, even if loop stalls.
    const uint32_t start=us;
    Burst burst;
    assert(burst.start({1450,1675}));
    for (uint32_t i=0; i<5; ++i) {
        us=start+i*20000;
        burst.poll();
        assert(outputs==steer && timer_ticks==7250 && !ps);
        us+=1450; expire();
        assert(healthy() && !outputs && !timer_ticks);
        us=start+i*20000+4999; burst.poll(); assert(!outputs);
        ++us; burst.poll(); assert(outputs==esc && timer_ticks==8375);
        us+=1675; expire(); assert(!timer_ticks && !outputs);
        burst.poll();
    }
    assert(burst.done() && edges.size()==20 && healthy());
    us+=500000; burst.poll(); assert(!outputs && !timer_ticks && edges.size()==20);
    assert(!burst.start({1500,1500}));
    // No implicit saturation or wrapping of bad widths.
    assert((!Widths{0,0}.valid()));
    assert((!Widths{999,0}.valid()));
    assert((!Widths{0,2001}.valid()));
    assert((!Widths{1500,65535}.valid()));
    assert((Widths{1000,2000}.valid()));
    return 0;
}
