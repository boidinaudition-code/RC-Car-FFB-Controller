// USB-only unloaded signal measurement. Not a vehicle or service image.
#if !defined(RC_D1_PWM_STOP) || RC_D1_PWM_STOP != 1 || !defined(ESP8266) || \
    !defined(ARDUINO_ESP8266_WEMOS_D1MINIPRO) || defined(RC_D1_BENCH) || defined(RC_D1_RADIO) || \
    defined(RC_D1_PWM_SCOPE) || defined(RC_D1_LOOPBACK) || defined(RC_SCOPE_PIN) || \
    defined(RC_D1_SERVO_BENCH) || defined(RC_D1_SERVO_CAPTURE) || defined(RC_D1_PILOT_PREVIEW) || defined(DEBUG_ESP_PORT)
#error Use only the isolated pwm_stop_d6 environment
#endif
#include <Arduino.h>
#include <core_version.h>
#if !defined(ARDUINO_ESP8266_RELEASE_3_1_2)
#error UART and timer contract requires Arduino ESP8266 3.1.2
#endif
#include <cstdio>
extern "C" {
#include <ets_sys.h>
#include <user_interface.h>
}

namespace {
static_assert(D5==14 && D6==12 && D7==13 && F_CPU==80000000L, "D1 Mini Pro at 80 MHz only");
constexpr uint32_t kNc=1u<<D5, kOut=1u<<D6, kEcho=1u<<D7, kSense=kNc|kEcho;
constexpr uint32_t kIrqMask=0xfu<<GPCI, kChange=CHANGE<<GPCI;
constexpr uint32_t kCycles=80, kWidthUs=1500, kPeriodUs=20000, kCount=150;
constexpr uint32_t kTimerOn=(1u<<TCTE)|(TIM_DIV16<<TCPD);
constexpr uint32_t kTimerMode=(1u<<TCTE)|(1u<<TCAR)|(3u<<TCPD)|(1u<<TCIT);
constexpr uint32_t kWidth=kCycles*kWidthUs, kPeriod=kCycles*kPeriodUs, kTrain=kCycles*3000000u;
constexpr uint32_t kWidthSlack=25*kCycles, kPeriodSlack=300*kCycles, kRiseSlack=250*kCycles;
constexpr uint32_t kEchoLag=25*kCycles, kSeparation=50*kCycles;
constexpr uint32_t kNcSettleUs=30000, kQuietUs=10000, kAgeUs=250000, kReserveUs=kRiseSlack/kCycles;
constexpr uint32_t kReadyLimitUs=10000000, kPollGapUs=1000;
constexpr uint32_t kClose=kNcSettleUs*kCycles, kWatch=1000000*kCycles, kReleaseLimit=5000000*kCycles;
constexpr uint32_t kObservationLimit=kReleaseLimit+kClose+kWatch;
constexpr unsigned kRxBudget=16, kEventMax=2*kCount+4;
constexpr int kTxFifoSize=128;
constexpr char kBoot[]="PWM STOP D6 V1 BOOT\n", kReady[]="PWM STOP D6 V1 READY\n";
constexpr char kCommand[]="STOP LAB D6";
constexpr unsigned kCommandSize=sizeof kCommand-1;
static_assert(kCount*kPeriod==kTrain && kObservationLimit<0x80000000u);
static_assert(kCommandSize+2<kRxBudget);

enum class Phase : uint8_t { Qualify, Announce, Listen, Train, Observe, Terminal };
enum class StopAt : uint8_t { None, Ambiguous, High, Between };
enum Fault : uint32_t {
    Stop=1u<<0, BeforeReady=1u<<1, UartError=1u<<2, UartData=1u<<3, Syntax=1u<<4,
    CommandAge=1u<<5, IdleTimeout=1u<<6, GpioMode=1u<<7, Echo=1u<<8, Timing=1u<<9,
    EndNoStop=1u<<10, Ambiguous=1u<<11, NcSequence=1u<<12, NoRelease=1u<<13,
    EvidenceFull=1u<<14, PollGap=1u<<15, Tx=1u<<16, Wifi=1u<<17, UartRead=1u<<18
};

// All task reads/writes of ISR state use IrqLock. Both callbacks also mask
// ordinary interrupts; no UART, flash-dependent work or waiting in either.
struct IrqLock {
    IrqLock() : saved(xt_rsil(15)) {}
    ~IrqLock() { xt_wsr_ps(saved); }
    const uint32_t saved;
};
volatile Phase phase=Phase::Qualify;
volatile StopAt stop_at=StopAt::None;
volatile uint32_t faults=0;
volatile bool high=false, echo_high=false, released=false, cut_fall=false, final_low=false;
volatile uint32_t epoch=0, rose=0, fell=0, echo_rose=0, cut=0, release=0, watch_cycles=0;
volatile unsigned raw_rises=0, rises=0, complete=0, d5_events=0, d7_events=0, post_events=0;
volatile uint32_t wmin=0,wmax=0,pmin=0,pmax=0;
uint32_t boot_at=0, ready_at=0, last_empty=0, first_bound=0, lf_at=0, last_poll=0;
unsigned pos=0;
bool cr=false, lf=false, boot_sent=false, boot_failed=false, report_staged=false;
char report[320];
size_t report_size=0, report_pos=0;

inline __attribute__((always_inline)) uint32_t cycles() { return ESP.getCycleCount(); }
inline __attribute__((always_inline)) void halt_timer() {
    T1C=0;        // FRC1 disabled, including when a one-shot was pending.
    TEIE&=~TEIE1;
    T1I=0;
}
inline __attribute__((always_inline)) void cut_output() {
    GPOC=kOut; // Cut before Timer1 disable or bookkeeping.
    halt_timer();
}
inline __attribute__((always_inline)) bool timer_matches(bool active) {
    return (T1C&kTimerMode)==(active?kTimerOn:0u) && bool(TEIE&TEIE1)==active;
}
inline __attribute__((always_inline)) bool modes_ok() {
    return (GPE&(kOut|kSense))==kOut && (GPC(D5)&kIrqMask)==kChange &&
           (GPC(D7)&kIrqMask)==kChange;
}
inline __attribute__((always_inline)) bool in_range(uint32_t dt,uint32_t target,uint32_t slack) {
    return dt>=target-slack && dt<=target+slack;
}
inline __attribute__((always_inline)) void include(uint32_t value,volatile uint32_t& lo,volatile uint32_t& hi) {
    if (!lo || value<lo) lo=value;
    if (value>hi) hi=value;
}
void IRAM_ATTR terminate(uint32_t reason) {
    cut_output();
    high=false;
    faults|=reason;
    final_low=((GPI|GPO)&(kOut|kEcho))==0;
    if (phase==Phase::Observe && (GPIE&kSense)) faults|=Ambiguous;
    phase=Phase::Terminal;
}
void IRAM_ATTR count_event(volatile unsigned& value) {
    if (value<kEventMax) ++value;
    else faults|=EvidenceFull;
}

// The caller's snapshot can describe the interrupted phase, but cannot order
// a D7 fall against the clear store.
void IRAM_ATTR stop_now(uint32_t pins,uint32_t pending,bool transition_uncertain=false) {
    GPOC=kOut;
    transition_uncertain|=(T1I&1u)!=0 || !timer_matches(high);
    halt_timer();
    const uint32_t t=cycles();
    const bool was_high=high;
    high=false;
    count_event(d5_events);
    faults|=Stop;
    if (phase!=Phase::Train) {
        stop_at=StopAt::Ambiguous;
        terminate(Ambiguous);
        return;
    }
    cut=t;
    stop_at=StopAt::Ambiguous;
    phase=Phase::Observe; // No path from here (or Terminal) back to a writer.
    if (transition_uncertain || !(pins&kNc) || (pending&kEcho) || !modes_ok() || !complete || t-epoch>=kTrain) {
        faults|=Ambiguous;
        return;
    }
    // Sample AFTER the clear, with the D7 latch untouched. A fall already
    // visible here cannot be distinguished from one before GPOC. Only a
    // later, distinct fall from a clean high can qualify as post-cut.
    const uint32_t post_before=GPIE, post_pins=GPI, post_after=GPIE;
    if (((post_before|post_after)&kEcho) || (post_pins&kOut) || !(post_pins&kNc)) {
        faults|=Ambiguous;
        return;
    }
    const uint32_t age=t-rose;
    if (was_high && (pins&(kOut|kEcho))==(kOut|kEcho) && (post_pins&kEcho) && echo_high && complete+1==rises &&
        age>=kSeparation && age<=kWidth-kSeparation) {
        stop_at=StopAt::High;
    } else if (!was_high && !(pins&(kOut|kEcho)) && !(post_pins&kEcho) && !echo_high && complete==rises && rises<kCount &&
               t-fell>=kSeparation && age<=kPeriod+kRiseSlack) {
        stop_at=StopAt::Between;
    } else faults|=Ambiguous;
}

void IRAM_ATTR observe_echo(uint32_t pins,uint32_t t) {
    count_event(d7_events);
    const bool level=(pins&kEcho)!=0;
    if (phase==Phase::Observe) {
        count_event(post_events);
        if (stop_at==StopAt::High && !cut_fall && !level && echo_high && !released &&
            !(pins&kOut) && t-cut<=kEchoLag) {
            echo_high=false;
            cut_fall=true;
        } else faults|=Echo;
        return;
    }
    if (phase!=Phase::Train || level==echo_high || level!=high || !modes_ok()) {
        terminate(Echo);
        return;
    }
    if (level) {
        if (complete+1!=rises || t-rose>kEchoLag) { terminate(Echo); return; }
        if (complete) {
            const uint32_t period=t-echo_rose;
            if (!in_range(period,kPeriod,kPeriodSlack)) { terminate(Echo); return; }
            include(period,pmin,pmax);
        }
        echo_rose=t;
    } else {
        const uint32_t width=t-echo_rose;
        if (complete+1!=rises || t-fell>kEchoLag || !in_range(width,kWidth,kWidthSlack)) {
            terminate(Echo);
            return;
        }
        include(width,wmin,wmax);
        ++complete;
    }
    echo_high=level;
}

// Own the GPIO IRQ. Arduino per-pin callbacks may clear the raw batch before
// delivery, which would lose evidence of D5 and D7 being pending together.
void IRAM_ATTR gpio_irq(void*,void*) {
    const uint32_t saved=xt_rsil(15);
    uint32_t pending=GPIE&kSense;
    const uint32_t pins=GPI;
    pending|=GPIE&kSense;
    if (phase!=Phase::Terminal) {
        const bool observing=phase==Phase::Observe;
        if (!observing && ((pending|pins)&kNc)) stop_now(pins,pending);
        if (pending) GPIEC=pending;
        const uint32_t live=GPI;
        if ((pins^live)&pending) {
            if (phase==Phase::Observe) faults|=Ambiguous;
            else if (phase!=Phase::Terminal) terminate(Echo);
        }
        if (observing && (pending&kNc)) {
            count_event(d5_events);
            const uint32_t t=cycles();
            if ((pending&kEcho) || (stop_at==StopAt::High && !cut_fall)) faults|=NcSequence;
            if (released || ((pins|live)&kNc) || t-cut>=kReleaseLimit) faults|=NcSequence;
            else { release=t; released=true; }
        }
        if ((pending&kEcho) && phase!=Phase::Terminal) observe_echo(pins,cycles());
    } else if (pending) GPIEC=pending;
    xt_wsr_ps(saved);
}

void IRAM_ATTR timer_irq() {
    const uint32_t saved=xt_rsil(15);
    const uint32_t pins=GPI, pending=GPIE;
    cut_output();
    if (phase==Phase::Train && ((pins|pending)&kNc)) {
        stop_now(pins,pending,true); // Timer expiry and STOP ordering not established.
        GPIEC=pending&kNc;
    } else if (phase==Phase::Train) {
        fell=cycles();
        if (!high || !echo_high || (pending&kEcho) || !(pins&kEcho) || !(pins&kOut) ||
            fell-rose<kWidth || fell-rose>kWidth+kWidthSlack) terminate(Timing);
        high=false;
    } else if (phase==Phase::Observe) faults|=Timing;
    else if (phase!=Phase::Terminal) terminate(Timing);
    xt_wsr_ps(saved);
}

struct Rx { bool data, error; };
Rx raw_rx() {
    const uint32_t fifo=(U0S>>USRXC)&0xffu, raw=U0IR;
    constexpr uint32_t mask=(1u<<UIFR)|(1u<<UIPE)|(1u<<UIBD)|(1u<<UITO)|(1u<<UIOF);
    return {fifo!=0,(raw&mask)!=0};
}
// Task only. Serial.available() cannot yield with PS.INTLEVEL != 0 in 3.1.2.
// No byte consumed. The core flags cover errors already handled by UART ISR.
Rx rx() {
    const bool queued=Serial.available()!=0;
    const bool overrun=Serial.hasOverrun(), error=Serial.hasRxError();
    const Rx raw=raw_rx();
    return {queued || raw.data, overrun || error || raw.error};
}

bool nc_guard(uint32_t pins,uint32_t pending,bool uncertain=false) {
    if (!((pins|pending)&kNc)) return true;
    stop_now(pins,pending,uncertain);
    if (pending&kNc) GPIEC=kNc;
    return false;
}

bool rise_rx_guard(uint32_t pins,uint32_t pending,const Rx& uart) {
    // STOP cuts and disarms first. Even on that exit, keep the already-read
    // snapshot: the software error flags in rx() are clear-on-read.
    if (!nc_guard(pins,pending)) {
        if (uart.error || uart.data) faults|=uart.error?UartError:UartData;
        return false;
    }
    if (uart.error || uart.data) {
        terminate(uart.error?UartError:UartData);
        return false;
    }
    return true;
}

bool slot_ok(uint32_t at) {
    const uint32_t elapsed=at-epoch;
    return rises<kCount && elapsed<kTrain-kWidth-kWidthSlack &&
           elapsed-rises*kPeriod<=kRiseSlack && in_range(at-rose,kPeriod,kPeriodSlack);
}

bool wait_expired(uint32_t now) { return now-boot_at>=kReadyLimitUs; }
uint32_t rise_clock_fault(bool first,uint32_t now) {
    if (!first) return now-last_poll>kPollGapUs?uint32_t(PollGap):0u;
    if (wait_expired(now)) return IdleTimeout;
    return now-first_bound>=kAgeUs?uint32_t(CommandAge):0u;
}

void rise() {
    const bool first=rises==0;
    const Rx uart=rx();
    const bool reserve=first && micros()-first_bound>=kAgeUs-kReserveUs;
    const uint32_t pins=GPI, pending=GPIE;
    if (!rise_rx_guard(pins,pending,uart)) return;
    if (!modes_ok()) { terminate(GpioMode); return; }
    if (!timer_matches(false) || T1I) { terminate(Timing); return; }
    if (((pins|pending)&kEcho) || (pins&kOut) || (GPO&kOut) || echo_high || complete!=rises || high) {
        terminate(Echo);
        return;
    }
    if (reserve) { terminate(CommandAge); return; }
    // Re-read raw hardware close to the write; the software ring is frozen.
    const uint32_t early=cycles();
    const Rx last_uart=raw_rx();
    const uint32_t last_pins=GPI, last_pending=GPIE;
    if (!rise_rx_guard(last_pins,last_pending,last_uart)) return;
    if (((last_pins|last_pending)&(kEcho|kOut)) || !modes_ok()) { terminate(Echo); return; }
    const uint32_t at=cycles();
    if (!first && (!slot_ok(at) || at-early>kWidthSlack)) { terminate(Timing); return; }
    if (const auto fault=rise_clock_fault(first,micros())) { terminate(fault); return; }
    GPOS=kOut;
    // Nothing atomic about GPOS / these samples / arming FRC1. A pause here
    // can expose a raw front, but must never grant a permit or a second front.
    const uint32_t after_us=micros();
    const uint32_t after=cycles();
    ++raw_rises;
    const uint32_t levels=GPI, edges=GPIE;
    if (!nc_guard(levels,edges,true)) return;
    if (const auto fault=rise_clock_fault(first,after_us)) { terminate(fault); return; }
    const Rx after_uart=raw_rx();
    if (after_uart.error || after_uart.data) { terminate(after_uart.error?UartError:UartData); return; }
    if (after-at>kWidthSlack || !(levels&kOut) || !modes_ok() || (!first && !slot_ok(after))) {
        terminate(Timing);
        return;
    }
    // Time can cross the limit even while validating the post-GPOS samples.
    if (const auto fault=rise_clock_fault(first,micros())) { terminate(fault); return; }
    timer1_enable(TIM_DIV16,TIM_EDGE,TIM_SINGLE);
    timer1_write(kWidthUs*5);
    if (first) epoch=at;
    rose=at;
    high=true;
    ++rises;
    const uint32_t final_pins=GPI, final_pending=GPIE;
    nc_guard(final_pins,final_pending,true);
}

void receive(uint32_t now) {
    if (pos && now-first_bound>=kAgeUs) { terminate(CommandAge); return; }
    unsigned budget=kRxBudget;
    for (; budget && Serial.available(); --budget) {
        if (lf) { terminate(UartData); return; }
        const int c=Serial.read();
        if (c<0) { terminate(UartRead); return; }
        if (!pos) first_bound=last_empty;
        const uint32_t got=micros();
        if (got-first_bound>=kAgeUs) { terminate(CommandAge); return; }
        if (pos<kCommandSize && c==kCommand[pos]) ++pos;
        else if (pos==kCommandSize && !cr && c=='\r') cr=true;
        else if (pos==kCommandSize && c=='\n') { lf=true; lf_at=got; }
        else { terminate(Syntax); return; }
    }
    const uint32_t before=micros();
    const Rx uart=rx();
    if (uart.error) { terminate(UartError); return; }
    if (uart.data) {
        if (!lf && budget) return; // Concurrent byte, keep last_empty and first_bound unchanged.
        terminate(UartData);
        return;
    }
    if (!pos) { last_empty=before; return; }
    const uint32_t take_at=micros();
    if (take_at-first_bound>=kAgeUs) { terminate(CommandAge); return; }
    if (lf && take_at-lf_at>=kQuietUs) {
        phase=Phase::Train;
        rise(); // No later command can be parsed, even if this first attempt aborts.
    }
}

void observe(uint32_t pins,uint32_t pending,uint32_t t,bool tx_full,uint32_t previous_poll) {
    if (tx_full) faults|=Tx;
    if (pins&kOut || GPO&kOut || !timer_matches(false) || T1I) { cut_output(); faults|=Timing; }
    if (stop_at==StopAt::High && !cut_fall) {
        if (t-cut>kEchoLag) faults|=Echo;
    } else if (pins&kEcho) faults|=Echo;
    if ((!released && !(pins&kNc) && !(pending&kNc)) || (released && (pins&kNc))) faults|=NcSequence;
    if ((!released && t-cut>=kReleaseLimit) || t-cut>=kObservationLimit) {
        terminate(NoRelease);
        return;
    }
    if (!released || t-release<kClose+kWatch) return;
    // Close the evidence under the same mask as the guarded sample. A live
    // D7 IRQ plus a level read catches visible changes between observations.
    const Rx uart=rx();
    const uint32_t finish=cycles(), before=GPIE, levels=GPI, after=GPIE;
    if ((pending|before|after)&kSense) faults|=Ambiguous;
    if (levels&(kNc|kOut|kEcho) || GPO&kOut || !timer_matches(false) || T1I || echo_high ||
        (stop_at==StopAt::High && !cut_fall)) faults|=Echo;
    if (uart.error || uart.data) faults|=uart.error?UartError:UartData;
    const Rx raw=raw_rx();
    if (raw.error || raw.data) faults|=raw.error?UartError:UartData;
    if (!modes_ok()) faults|=GpioMode;
    if (micros()-previous_poll>kPollGapUs) faults|=PollGap;
    if (finish-cut>=kObservationLimit) faults|=NoRelease;
    watch_cycles=finish-release-kClose;
    terminate(0);
}

void poll(bool tx_full) {
    const IrqLock lock;
    if (phase==Phase::Terminal) return;
    const uint32_t previous_poll=last_poll, now=micros(), gap=now-previous_poll;
    last_poll=now;
    const uint32_t pins=GPI, pending=GPIE;
    if (phase!=Phase::Observe && !nc_guard(pins,pending)) {
        if (phase==Phase::Observe && gap>kPollGapUs) faults|=PollGap;
        return;
    }
    if (!modes_ok()) {
        if (phase!=Phase::Observe) { terminate(GpioMode); return; }
        faults|=GpioMode;
    }
    const Rx uart=rx();
    if (phase==Phase::Observe) {
        if (gap>kPollGapUs) faults|=PollGap;
        if (uart.error || uart.data) faults|=uart.error?UartError:UartData;
        observe(pins,pending,cycles(),tx_full,previous_poll);
        return;
    }
    if (uart.error) { terminate(UartError); return; }
    if (phase!=Phase::Train) {
        if (wait_expired(now)) { terminate(IdleTimeout); return; }
        if ((pins|pending)&(kOut|kEcho) || GPO&kOut || T1C) { terminate(Echo); return; }
        if (phase!=Phase::Listen && uart.data) { terminate(BeforeReady); return; }
        // Leave time for the complete READY line to leave UART0, including
        // its final stop bit; the preceding BOOT is long drained by design.
        if (phase==Phase::Announce && now-ready_at>=sizeof(kReady)*88u) {
            phase=Phase::Listen;
            last_empty=now;
            return;
        }
        if (phase==Phase::Listen) receive(now);
        return;
    }
    if (uart.data) { terminate(UartData); return; }
    if (gap>kPollGapUs) { terminate(PollGap); return; }
    const uint32_t t=cycles();
    if (t-epoch>=kTrain || (high && t-rose>kWidth+kWidthSlack) || !timer_matches(high)) {
        terminate(Timing);
        return;
    }
    if (bool(pins&kOut)!=high || bool(GPO&kOut)!=high) { terminate(Timing); return; }
    if ((high && t-rose>kEchoLag && (!echo_high || !(pins&kEcho) || (pending&kEcho))) ||
        (!high && t-fell>kEchoLag && (echo_high || (pins&kEcho) || (pending&kEcho) || complete!=rises))) {
        terminate(Echo);
        return;
    }
    if (high) return;
    if (rises==kCount) {
        if (t-rose>=kWidth+1000*kCycles) terminate(EndNoStop);
    } else if (t-epoch>=rises*kPeriod) rise();
}

template<size_t N> bool write_line(const char (&line)[N]) {
    for (size_t i=0;i<N-1;++i) if (Serial.write(static_cast<uint8_t>(line[i]))!=1) return false;
    return true;
}
void announce() {
    // Only the loop writes UART; the core may report 128 free but waits at 127.
    if (!boot_sent) {
        if (boot_failed || Serial.availableForWrite()<=static_cast<int>(sizeof kBoot-1)) return;
        boot_sent=write_line(kBoot);
        if (!boot_sent) {
            boot_failed=true;
            const IrqLock lock;
            if (phase!=Phase::Terminal) terminate(Tx);
            return;
        }
    }
    if (phase!=Phase::Qualify || micros()-boot_at<kNcSettleUs ||
        Serial.availableForWrite()!=kTxFifoSize) return;
    {
        const IrqLock lock;
        const uint32_t pins=GPI,pending=GPIE;
        if (phase!=Phase::Qualify || !nc_guard(pins,pending)) return;
        const Rx uart=rx();
        if (uart.error || uart.data) { terminate(uart.error?UartError:BeforeReady); return; }
        if (!modes_ok() || (pins|pending)&(kOut|kEcho) || GPO&kOut) { terminate(GpioMode); return; }
        if (wait_expired(micros())) { terminate(IdleTimeout); return; }
        phase=Phase::Announce;
    }
    const bool sent=write_line(kReady);
    const IrqLock lock;
    ready_at=micros();
    if (!sent && phase!=Phase::Terminal) terminate(Tx);
}

unsigned number(uint32_t x) { return static_cast<unsigned>(x); }
void report_terminal() {
    // State/metrics are immutable since Terminal; ISR still clears GPIO flags.
    if (!report_staged) {
        report_staged=true;
        const bool ordered=(stop_at==StopAt::High && cut_fall && post_events==1) ||
                           (stop_at==StopAt::Between && !cut_fall && post_events==0);
        const bool observed=faults==Stop && ordered && released && d5_events==2 && complete && final_low && watch_cycles>=kWatch;
        const char* result=!observed?"INCONCLUSIVE":stop_at==StopAt::High?"OBSERVED_HIGH":"OBSERVED_BETWEEN";
        const int n=std::snprintf(report,sizeof report,
            "PWM STOP D6 V1 RESULT %s mask=%05x phase=%u raw_rising=%u rising=%u complete=%u wmin_c=%u wmax_c=%u "
            "pmin_c=%u pmax_c=%u d5_evt=%u d7_evt=%u post_evt=%u post_fall=%u release=%u watch_us=%u low=%u\n",
            result,number(faults),static_cast<unsigned>(stop_at),raw_rises,rises,complete,number(wmin),number(wmax),
            number(pmin),number(pmax),d5_events,d7_events,post_events,unsigned(cut_fall),unsigned(released),
            number(watch_cycles/kCycles),unsigned(final_low));
        if (n>0 && static_cast<size_t>(n)<sizeof report) report_size=static_cast<size_t>(n);
    }
    if (report_pos==report_size) return;
    const int room=Serial.availableForWrite()-1;
    if (room<=0) return;
    size_t n=report_size-report_pos;
    if (n>64) n=64;
    if (n>static_cast<size_t>(room)) n=static_cast<size_t>(room);
    while (n--) {
        if (Serial.write(static_cast<uint8_t>(report[report_pos]))!=1) { report_size=report_pos; return; }
        ++report_pos;
    }
}
} // namespace

// ESP8266 Arduino 3.1.2: preserve UART0 RX routing and pull-up until Serial.begin.
// Dropping GPIO3 into generic INPUT during initPins can latch BREAK + RX data.
// Keep the core's reset behavior for all other non-flash pins. Do not clear RX.
static_assert(RX == 3 && NUM_DIGITAL_PINS == 17, "D1 Mini Pro RX mapping required");
extern "C" void resetPins() {
    for (uint8_t pin = 0; pin < NUM_DIGITAL_PINS; ++pin) {
        if (!isFlashInterfacePin(pin) && pin != RX) {
            pinMode(pin, INPUT);
        }
    }
}

void setup() {
    cut_output();
    pinMode(D5,INPUT_PULLUP);
    pinMode(D7,INPUT_PULLUP);
    {
        const IrqLock lock;
        ETS_GPIO_INTR_DISABLE();
        GPC(D7)&=~kIrqMask;
        GPIEC=kSense;
        ETS_GPIO_INTR_ATTACH(gpio_irq,nullptr);
        GPC(D5)=(GPC(D5)&~kIrqMask)|kChange;
        ETS_GPIO_INTR_ENABLE();
        const uint32_t initial_nc=GPI&kNc;
        // The linked pull-up may fall when the pre-cleared D6 starts driving.
        // Arm D7 only after that change in direction; never flush its latch
        // afterwards. D5 is already armed through the entire transition.
        pinMode(D6,OUTPUT);
        GPC(D7)=(GPC(D7)&~kIrqMask)|kChange;
        boot_at=last_poll=micros();
        const uint32_t pins=GPI,pending=GPIE;
        nc_guard(pins|initial_nc,pending);
    }
    timer1_disable();
    timer1_isr_init();
    timer1_attachInterrupt(timer_irq);
    const Rx before_begin=raw_rx(); // Serial.begin can clear visible preexisting FIFO/error state.
    Serial.begin(115200,SERIAL_8N1);
    Serial.setDebugOutput(false);
    // Arduino 3.1.2 starts with modem disabled; never turn it on or write RF settings.
    const bool radio_off=wifi_get_opmode()==NULL_MODE;
    if (before_begin.error || before_begin.data || !radio_off) {
        const IrqLock lock;
        const uint32_t uart_faults=(before_begin.error?uint32_t(UartError):0u) |
                                   (before_begin.data?uint32_t(BeforeReady):0u);
        // A boot STOP may already have cut; no terminal report exists before loop().
        if (phase==Phase::Terminal) faults|=uart_faults;
        else terminate((!radio_off?uint32_t(Wifi):0u) | uart_faults);
    }
}
void loop() {
    const bool tx_full=phase==Phase::Observe && Serial.availableForWrite()<=1;
    poll(tx_full);
    announce();
    if (phase==Phase::Terminal && boot_sent) report_terminal();
}
