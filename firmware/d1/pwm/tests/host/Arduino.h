#pragma once
#if defined(ESP8266) || defined(ARDUINO)
#error Native tests only
#endif
#include <cassert>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#define IRAM_ATTR
#define F_CPU 80000000L
constexpr int D5=14, D6=12, D7=13, INPUT_PULLUP=2, OUTPUT=1, CHANGE=3;
constexpr int TIM_DIV16=1, TIM_EDGE=0, TIM_SINGLE=0;
namespace sim {
struct Edge { uint32_t us, high; };
inline std::vector<Edge> edges;
inline uint32_t us, outputs, enabled, timer_ticks, ps;
inline void (*timer)();
inline void (*contact)();
inline void (*feedback)();
inline bool feedback_pullup;
inline uint32_t pending_on_mask;
inline bool nc, inject_pending;
inline bool in_isr;
inline void irq(void (*handler)()) {
    assert(!in_isr);
    in_isr=true;
    handler();
    in_isr=false;
}
#if defined(RC_D1_LOOPBACK) && RC_D1_LOOPBACK == 1
constexpr uint32_t output_mask=1u<<D6;
inline void (*before_gpos)();
#else
constexpr uint32_t output_mask=(1u<<D6)|(1u<<D7);
#endif
struct Register {
    bool set;
    void operator=(uint32_t mask) const {
        const auto old=outputs;
        assert((mask & ~output_mask)==0);
        if (set) {
            assert(ps==15 && (mask & enabled)==mask && !outputs);
#if defined(RC_D1_LOOPBACK) && RC_D1_LOOPBACK == 1
            if (const auto hook=before_gpos) {
                before_gpos=nullptr;
                hook();
            }
#endif
            outputs |= mask;
        } else outputs &= ~mask;
        if (old!=outputs) edges.push_back({us,outputs});
    }
};
}
inline sim::Register GPOS{true}, GPOC{false};
inline uint32_t GPI, GPIE;
inline uint32_t& GPE=sim::enabled;
#ifdef RC_D1_LOOPBACK
constexpr unsigned UITO=8, UIBD=7, UIOF=4, UIFR=3, UIPE=2, USRXC=0;
inline volatile uint32_t U0IR, U0S;
#endif
#ifdef RC_D1_LOOPBACK
namespace sim {
inline void (*after_micros)();
inline void (*after_cycle_count)();
}
#endif
inline uint32_t micros() {
    const auto now=sim::us;
#ifdef RC_D1_LOOPBACK
    if (sim::ps && sim::after_micros) {
        const auto hook=sim::after_micros;
        sim::after_micros=nullptr;
        hook();
    }
#endif
    return now;
}
inline struct Clock {
    uint32_t getCycleCount() const {
        const auto count=sim::us*80u;
#ifdef RC_D1_LOOPBACK
        if (const auto hook=sim::after_cycle_count) {
            sim::after_cycle_count=nullptr;
            hook();
        }
#endif
        return count;
    }
} ESP;
inline uint32_t xt_rsil(int level) {
    auto old=sim::ps; sim::ps=level;
    if (sim::inject_pending) GPIE |= 1u<<D5;
    GPIE |= sim::pending_on_mask;
    return old;
}
inline void xt_wsr_ps(uint32_t ps) { sim::ps=ps; }
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void pinMode(int pin,int mode) {
    if (pin==D5) { assert(mode==INPUT_PULLUP); sim::nc=true; }
    else if (pin==D7 && sim::output_mask==(1u<<D6)) {
        assert(mode==INPUT_PULLUP);
        sim::enabled &= ~(1u<<D7);
        sim::feedback_pullup=true;
    } else {
        assert((pin==D6 || pin==D7) && mode==OUTPUT && !sim::outputs);
        sim::enabled |= 1u<<pin;
    }
}
inline void attachInterrupt(int pin,void (*fn)(),int mode) {
    assert(mode==CHANGE);
    if (pin==D5) { assert(sim::nc); sim::contact=fn; }
    else { assert(pin==D7 && sim::feedback_pullup); sim::feedback=fn; }
}
inline void timer1_disable() { sim::timer_ticks=0; }
inline void timer1_isr_init() {}
inline void timer1_attachInterrupt(void (*fn)()) { sim::timer=fn; }
inline void timer1_enable(int div,int edge,int reload) {
    assert(div==TIM_DIV16 && edge==TIM_EDGE && reload==TIM_SINGLE);
}
inline void timer1_write(uint32_t ticks) {
    assert(sim::ps==15 && !sim::timer_ticks && ticks<=0x7fffff);
    sim::timer_ticks=ticks;
}
inline void expire() {
    assert(sim::timer && sim::timer_ticks);
    sim::timer_ticks=0; sim::irq(sim::timer);
}
inline struct Uart {
    std::deque<uint8_t> in;
    std::string out;
    bool overrun=false, rx_error=false;
    void (*after_available)();
    int space=127;
    void begin(int rate) { assert(rate==115200); }
    int available() {
        assert(!sim::in_isr);
        auto count=static_cast<int>(in.size());
#ifdef RC_D1_LOOPBACK
        count+=(U0S>>USRXC)&0xffu;
#endif
        if (after_available) after_available();
        return count;
    }
    int availableForWrite() { assert(!sim::in_isr); return space; }
    size_t write(const uint8_t* data,size_t n) {
        assert(!sim::in_isr && static_cast<int>(n)<space && !sim::outputs);
        out.append(reinterpret_cast<const char*>(data),n); return n;
    }
    int read() { assert(!in.empty()); int b=in.front(); in.pop_front(); return b; }
    bool hasOverrun() {
        assert(!sim::in_isr);
        const bool seen=overrun;
        overrun=false;
        return seen;
    }
    bool hasRxError() {
        assert(!sim::in_isr);
        const bool seen=rx_error;
        rx_error=false;
        return seen;
    }
} Serial;
