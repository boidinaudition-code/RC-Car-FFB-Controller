#pragma once
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#define IRAM_ATTR
#define F_CPU 80000000L
constexpr uint8_t RX=3;
#define NUM_DIGITAL_PINS 17
constexpr bool isFlashInterfacePin(uint8_t pin) { return pin>=6 && pin<=11; }
constexpr int D5=14,D6=12,D7=13,INPUT=0,INPUT_PULLUP=2,OUTPUT=1,CHANGE=3,SERIAL_8N1=0;
constexpr int TIM_DIV16=1,TIM_EDGE=0,TIM_SINGLE=0,GPCI=7;
constexpr int TCTE=7,TCAR=6,TCPD=2,TCIT=0;
constexpr unsigned USRXC=0,USRXD=15,UIFR=3,UIPE=2,UIBD=7,UITO=8,UIOF=4;
constexpr uint32_t TEIE1=2;
namespace sim {
constexpr uint32_t nc=1u<<D5, pwm=1u<<D6, echo=1u<<D7, both=pwm|echo;
struct Edge { uint64_t us; bool high; };
inline uint64_t time=0,timer_due=0;
inline uint32_t pins=0,pending=0,latch=0,enabled=0,ps=0,config[16]={};
inline bool linked=false,gpio_enabled=false,timer_suppressed=false,inside=false;
inline int wifi=0;
inline unsigned setups=0, arms=0, cycle_calls=0, clock_calls=0;
inline unsigned available_calls=0, output_modes=0;
inline std::vector<Edge> pulses,gas;
inline bool resetting=false;
inline std::vector<int> reset_pins;
inline void (*gpio)(void*,void*),(*timer)();
inline void (*on_cycle)(),(*on_micros)(),(*on_set)(),(*on_pins)(),(*on_available)(),(*on_tx_room)();
inline void (*after_set)(),(*before_clear)(),(*after_output)();
inline bool model_echo_pullup=false;
inline void edge(uint32_t bit,bool high) {
    if (bool(pins&bit)==high) return;
    if (high) pins|=bit; else pins&=~bit;
    if (config[bit==nc?D5:D7] & (0xfu<<GPCI)) pending|=bit;
}
inline void hook(void (*&ptr)()) { if (ptr) { const auto h=ptr; ptr=nullptr; h(); } }
inline void dispatch() {
    assert(!ps && !inside);
    for (unsigned i=0;gpio_enabled && pending && i<8;++i) {
        inside=true; gpio(nullptr,nullptr); inside=false;
    }
    assert(!gpio_enabled || !pending);
}
struct Levels { operator uint32_t() const { const auto value=pins; hook(on_pins); return value; } };
struct ClearPending { void operator=(uint32_t m) { pending&=~m; } };
struct WritePin {
    bool high;
    void operator=(uint32_t m) {
        assert(m==pwm || m==echo || (!high && m==both));
        if(high) { assert(ps==15 && (enabled&m) && !latch); hook(on_set); }
        else if(latch&m) hook(before_clear);
        if(bool(latch&m)==high) return;
        const auto channel=high?m:latch;
        latch=high?m:0;
        pins=(pins&~both)|latch;
        (channel==pwm?pulses:gas).push_back({time,high});
        if (high) hook(after_set);
    }
};
struct TimerControl {
    uint32_t value=0;
    operator uint32_t() const { return value; }
    void operator=(uint32_t v) { value=v; if (!v) timer_due=0; }
};
}
inline sim::Levels GPI;
inline sim::ClearPending GPIEC;
inline sim::WritePin GPOC{false},GPOS{true};
inline sim::TimerControl T1C;
inline uint32_t& GPO=sim::latch;
inline uint32_t& GPIE=sim::pending;
inline uint32_t& GPE=sim::enabled;
inline uint32_t U0S=0,U0IR=0,T1I=0,TEIE=0;
inline uint32_t& GPC(int pin) { return sim::config[pin]; }
inline uint32_t micros() { ++sim::clock_calls; const uint32_t t=sim::time; sim::hook(sim::on_micros); return t; }
constexpr int LED_BUILTIN=2,HIGH=1,LOW=0;
inline int led=HIGH;
inline void digitalWrite(int pin,int val) { assert(pin==LED_BUILTIN); led=val; }
inline uint8_t testSlot[64]{};
inline struct Clock {
    bool flashRead(uint32_t address,uint8_t* data,size_t n) {
        assert(address==0x48000 && n==sizeof(testSlot));
        std::copy(testSlot,testSlot+n,data);
        return true;
    }
    uint32_t getCycleCount() {
        ++sim::cycle_calls;
        const uint32_t t=static_cast<uint32_t>(sim::time)*80u;
        sim::hook(sim::on_cycle); return t;
    }
} ESP;
inline uint32_t xt_rsil(int level) { auto was=sim::ps; sim::ps=level; return was; }
inline void xt_wsr_ps(uint32_t ps) { sim::ps=ps; }
inline void pinMode(int pin,int mode) {
    if (sim::resetting) {
        assert(mode==INPUT && pin>=0 && pin<=16 && pin!=3 && (pin<6 || pin>11));
        sim::reset_pins.push_back(pin);
        return;
    }
    if(pin==LED_BUILTIN && mode==OUTPUT) return;
    if(pin==D7 && mode==OUTPUT) {
        assert(!(sim::latch&sim::echo)); sim::enabled|=sim::echo;
    } else if (pin==D6) {
        assert(mode==OUTPUT && !sim::latch); sim::enabled|=sim::pwm; ++sim::output_modes;
        if (sim::model_echo_pullup && sim::linked) sim::edge(sim::echo,false);
        sim::hook(sim::after_output);
    } else {
        assert((pin==D5 && mode==INPUT_PULLUP) || (pin==D7 && mode==INPUT));
        if (pin==D7 && sim::model_echo_pullup)
            sim::edge(sim::echo,!sim::linked || !(sim::enabled&sim::pwm));
    }
}
inline void timer1_disable() { T1C=0; }
inline void timer1_isr_init() {}
inline void timer1_attachInterrupt(void (*handler)()) { sim::timer=handler; }
inline void timer1_enable(int div,int edge,int single) { assert(++sim::setups==1 && div==1 && edge==0 && single==0); T1I=0; T1C=(1u<<TCTE)|(div<<TCPD); }
inline void timer1_write(uint32_t ticks) {
    assert(!sim::inside && sim::ps==15 && T1C && !sim::timer_due && (ticks>=(sim::latch==sim::pwm?5500u:5000u) && ticks<=(sim::latch==sim::pwm?9500u:10000u) && ticks%5==0));
    TEIE|=TEIE1;
    ++sim::arms; sim::timer_due=sim::time+ticks/5;
}
inline struct Uart {
    std::deque<uint8_t> in;
    std::string out;
    int room=128;
    unsigned tx_occupied=0;
    uint64_t tx_epoch=0;
    bool overrun=false,error=false,bad_read=false,short_tx=false;
    unsigned reads=0, begins=0;
    bool reset_rx_on_begin=false;
    uint32_t status_before_begin=0,raw_before_begin=0;
    void begin(int rate,int config) {
        assert(!sim::resetting && rate==115200 && config==SERIAL_8N1 && !begins);
        ++begins;
        // Opt-in des seuls scénarios de démarrage comparant les relevés V2 et V3.
        // Le pilote remet la FIFO et les drapeaux à zéro. RXD est haut après begin.
        if (reset_rx_on_begin) {
            status_before_begin=U0S;
            raw_before_begin=U0IR;
            U0S=1u<<USRXD;
            U0IR=2;
            overrun=false;
            error=false;
            in.clear();
        }
    }
    void setDebugOutput(bool active) { assert(!active); }
    bool hasOverrun() { assert(!sim::inside && sim::ps==15); bool b=overrun; overrun=false; return b; }
    bool hasRxError() { assert(!sim::inside && sim::ps==15); bool b=error; error=false; return b; }
    int available() {
        assert(!sim::inside);
        ++sim::available_calls;
        int n=static_cast<int>(in.size())+static_cast<int>((U0S>>USRXC)&0xffu);
        sim::hook(sim::on_available); return n;
    }
    int read() {
        assert(!sim::inside); ++reads;
        if (bad_read || in.empty()) return -1;
        auto c=in.front(); in.pop_front(); return c;
    }
    int tx_available() {
        const auto sent=(sim::time-tx_epoch)/87;
        tx_occupied=sent<tx_occupied?tx_occupied-static_cast<unsigned>(sent):0;
        tx_epoch=tx_occupied?tx_epoch+sent*87:sim::time;
        return room-static_cast<int>(tx_occupied);
    }
    int availableForWrite() { assert(!sim::inside); sim::hook(sim::on_tx_room); return tx_available(); }
    size_t write(const uint8_t* src,size_t n) {
        assert(!sim::inside && !sim::latch && static_cast<int>(n)<tx_available());
        size_t len=short_tx ? 0 : n;
        tx_occupied+=static_cast<unsigned>(len);
        out.append(reinterpret_cast<const char*>(src),len);
        return len;
    }
    size_t write(uint8_t byte) { return write(&byte,1); }
    template<typename... Args> void printf(const char* fmt,Args... args) {
        char buf[128];
        std::snprintf(buf,sizeof buf,fmt,args...);
        out+=buf;
    }
    void println(const char* msg) { out+=msg; out+="\r\n"; }
} Serial;
inline uint32_t millis() { return sim::time/1000; }
