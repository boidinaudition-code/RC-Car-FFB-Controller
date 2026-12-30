#include <Arduino.h>
#include "pulses.hpp"
#ifdef RC_D1_LOOPBACK
#include "permit.hpp"
#endif

namespace rc::pwm {
namespace {
static_assert(D5==14 && D6==12 && D7==13 && F_CPU==80000000L, "D1 mini Pro at 80 MHz only");
constexpr uint32_t stop=1u<<D5, steer=1u<<D6, esc=1u<<D7;
constexpr uint32_t cycles=80, ticks=5; // CCOUNT and FRC1 /16 per microsecond
constexpr uint32_t frameUs=20000, gapUs=5000, frames=5;
constexpr uint32_t riseSlack=250*cycles, fallSlack=25*cycles;
volatile bool tripped=false, high=false;
volatile uint32_t roseAt, duration;
#ifdef RC_D1_LOOPBACK
constexpr uint32_t outputs=steer;
// Reuse the allowed rise jitter as a conservative first-front reserve.
constexpr uint32_t firstRiseReserveUs=riseSlack/cycles;
static_assert(frames==5);
volatile uint32_t stamp[2*frames];
volatile unsigned count=0;
volatile bool capturing=false;
volatile LockCause firstCause=LockCause::None;

// Used from both contexts. Cut the output before recording the cause;
// the short critical section makes the first recorded cause immutable.
void IRAM_ATTR trip(LockCause cause) {
    const uint32_t saved=xt_rsil(15);
    GPOC=outputs;
    tripped=true;
    high=false;
    if (firstCause==LockCause::None) firstCause=cause;
    xt_wsr_ps(saved);
}
#else
constexpr uint32_t outputs=steer|esc;
#endif

// CHANGE, not RISING: Arduino's GPIO dispatcher filters RISING by the sampled
// level, so a brief opening that has already reclosed could otherwise vanish.
void IRAM_ATTR onContact() {
#ifdef RC_D1_LOOPBACK
    trip(LockCause::D5Stop);
#else
    GPOC=outputs;
    tripped=true;
    high=false;
#endif
}

#ifdef RC_D1_LOOPBACK
// Timestamp D7 transitions only. Never synthesize samples from Timer1 or D6.
void IRAM_ATTR onReturn() {
    const uint32_t now=ESP.getCycleCount();
    const bool level=GPI&esc;
    if (!capturing || tripped) return;
    const unsigned i=count;
    if (i>=2*frames || level!=(i%2==0) || level!=high) return trip(LockCause::D7Edge);
    if (level && i>=2) {
        const uint32_t dt=now-stamp[i-2];
        if (dt<(frameUs-300)*cycles || dt>(frameUs+300)*cycles) return trip(LockCause::D7Period);
    } else if (!level) {
        const uint32_t dt=now-stamp[i-1];
        if (dt<duration-fallSlack || dt>duration+fallSlack) return trip(LockCause::D7Width);
    }
    stamp[i]=now;
    count=i+1;
}
#endif

// Timer 1 is single-shot. Interrupts can only lower outputs, never repeat them.
void IRAM_ATTR onEnd() {
    GPOC=outputs;
    const uint32_t elapsed=ESP.getCycleCount()-roseAt;
#ifdef RC_D1_LOOPBACK
    if (!high || elapsed<duration || elapsed>duration+fallSlack) return trip(LockCause::TimingTimer1);
#else
    if (!high || elapsed<duration || elapsed>duration+fallSlack) tripped=true;
#endif
    high=false;
}

// Check raw level AND pending edges while the GPIO callback cannot run.
// This narrows the check/write window; it is not an external OE interlock.
bool IRAM_ATTR checkLocked() {
#ifdef RC_D1_LOOPBACK
    if ((GPE&(steer|esc))!=steer) trip(LockCause::D7Mode);
    if (tripped) {
        GPOC=outputs;
        return false;
    }
    if ((GPI|GPIE)&stop) onContact();
    else if (high && ESP.getCycleCount()-roseAt>duration+fallSlack) trip(LockCause::TimingFall);
    return !tripped;
#else
    if (tripped || ((GPI|GPIE)&stop) ||
        (high && ESP.getCycleCount()-roseAt>duration+fallSlack)) {
        onContact();
        return false;
    }
    return true;
#endif
}

#ifdef RC_D1_LOOPBACK
// Task context only (Burst::poll). Arduino's RX APIs may reside in flash.
void IRAM_ATTR __attribute__((noinline)) rise(uint32_t frame,uint32_t us,uint32_t due,
                                             uint32_t first_rx_bound_us) {
    const uint32_t saved=xt_rsil(15);
    // Freeze the ISR-owned ring and flags from this sample through GPOS.
    // In core 3.1.2, available() cannot yield at nonzero PS.INTLEVEL.
    const bool queued=Serial.available()!=0;
    const bool overrun=Serial.hasOverrun();
    const bool rxError=Serial.hasRxError();

    if (checkLocked()) {
        // These are non-destructive peripheral reads, not ISR-derived flags.
        // U0S and U0IR cannot be sampled atomically with GPOS.
        const bool fifo=(U0S>>USRXC)&0xffu;
        const uint32_t raw=U0IR;
        constexpr uint32_t rxErrors=(1u<<UIFR)|(1u<<UIPE)|(1u<<UIBD)|(1u<<UITO);
        if (overrun || (raw&(1u<<UIOF))) trip(LockCause::UartOverrun);
        else if (rxError || (raw&rxErrors)) trip(LockCause::UartRxError);
        else if (queued || fifo) trip(LockCause::UartRxAfterDrain);
        else {
            // Keep the conservative reserve on the first-front decision.
            const bool stale=frame==0 && micros()-first_rx_bound_us>=Permit::kMaxAgeUs-firstRiseReserveUs;
            const uint32_t at=ESP.getCycleCount();
            const uint32_t pins=GPI|GPIE;
            if (pins&stop) onContact();
            else if ((GPE&(steer|esc))!=steer) trip(LockCause::D7Mode);
            else if (count!=2*frame || (pins&esc)) trip(LockCause::D7Missing);
            else if (stale) trip(LockCause::UartTimeout);
            else if (high || at-due>riseSlack) trip(LockCause::TimingRise);
            // The previous micros() and CCOUNT snapshots may predate a pause.
            else if (frame==0 && micros()-first_rx_bound_us>=Permit::kMaxAgeUs) trip(LockCause::UartTimeout);
            else {
                GPOS=steer;
                // GPOS and the clock read are not atomic. Cut before publishing
                // a pulse or arming Timer1 if the deadline was crossed here.
                if (frame==0 && micros()-first_rx_bound_us>=Permit::kMaxAgeUs) trip(LockCause::UartTimeout);
                else {
                    capturing=true;
                    high=true;
                    duration=us*cycles;
                    roseAt=at;
                    timer1_write(us*ticks);
                    if ((GPI|GPIE)&stop) onContact();
                }
            }
        }
    }
    xt_wsr_ps(saved);
}
#else
void IRAM_ATTR __attribute__((noinline)) rise(uint32_t lane,uint32_t us,uint32_t due) {
    const uint32_t saved=xt_rsil(15);
    const uint32_t pin=lane;
    if (!checkLocked() || high || ESP.getCycleCount()-due>riseSlack) {
        onContact();
    } else {
        high=true;
        duration=us*cycles;
        roseAt=ESP.getCycleCount();
        GPOS=pin;
        timer1_write(us*ticks);
        if ((GPI|GPIE)&stop) onContact();
    }
    xt_wsr_ps(saved);
}
#endif
} // namespace

void begin() {
    GPOC=outputs;
#ifdef RC_D1_LOOPBACK
    pinMode(D7,INPUT_PULLUP);
#endif
    pinMode(D6,OUTPUT);
#ifndef RC_D1_LOOPBACK
    pinMode(D7,OUTPUT);
#endif
    pinMode(D5,INPUT_PULLUP);
    if (GPI&stop) onContact();
    attachInterrupt(digitalPinToInterrupt(D5),onContact,CHANGE);
#ifdef RC_D1_LOOPBACK
    attachInterrupt(digitalPinToInterrupt(D7),onReturn,CHANGE);
#endif
    timer1_disable();
    timer1_isr_init();
    timer1_attachInterrupt(onEnd);
    timer1_enable(TIM_DIV16,TIM_EDGE,TIM_SINGLE);
    healthy();
}

#ifdef RC_D1_LOOPBACK
void inhibit(LockCause cause) { trip(cause); }
LockCause lockCause() { return firstCause; }
#else
void inhibit() { onContact(); }
#endif
bool busy() { return high; }
bool IRAM_ATTR healthy() {
    const uint32_t saved=xt_rsil(15);
    const bool ok=checkLocked();
    xt_wsr_ps(saved);
    return ok;
}

#ifdef RC_D1_LOOPBACK
bool Burst::start(Widths widths,uint32_t first_rx_bound_us) {
    if (widths.esc || ((GPI|GPIE)&esc)) { inhibit(LockCause::D7Start); return false; }
#else
bool Burst::start(Widths widths) {
#endif
    if (started_ || !widths.valid() || !healthy() || busy()) {
#ifdef RC_D1_LOOPBACK
        inhibit(LockCause::TimingStart);
#else
        inhibit();
#endif
        return false;
    }
    widths_=widths;
#ifdef RC_D1_LOOPBACK
    first_rx_bound_us_=first_rx_bound_us;
#endif
    start_us_=micros();
    epoch_=ESP.getCycleCount();
    started_=true;
    return true;
}

void Burst::poll() {
    if (!started_ || finished_ || !healthy()) return;
    if (micros()-start_us_>=frames*frameUs) {
#ifdef RC_D1_LOOPBACK
        inhibit(LockCause::TimingBurst);
#else
        inhibit();
#endif
        return;
    }
    if (busy()) return;
#ifdef RC_D1_LOOPBACK
    if (frames_==frames) {
        // Allow the last falling IRQ and a low guard before sealing the samples.
        if (ESP.getCycleCount()-roseAt<duration+1000*cycles) return;
        const uint32_t saved=xt_rsil(15);
        capturing=false;
        const bool ok=checkLocked() && count==2*frames && !((GPI|GPIE)&esc);
        if (!ok) trip(LockCause::D7Missing);
        xt_wsr_ps(saved);
        if (!ok) return;
        for (unsigned i=0;i<frames;++i) {
            const uint32_t t=stamp[2*i];
            width[i]=(stamp[2*i+1]-t+cycles/2)/cycles;
            if (i) period[i-1]=(t-stamp[2*i-2]+cycles/2)/cycles;
        }
        finished_=true;
        return;
    }
    const uint32_t due=frames_*frameUs*cycles;
    if (ESP.getCycleCount()-epoch_<due) return;
    rise(frames_,widths_.steer,epoch_+due,first_rx_bound_us_);
    ++frames_;
#else
    if (frames_==frames) { finished_=true; return; }
    // Phase offsets from a single epoch: no drift, no catch-up on late calls.
    const uint32_t due=(frames_*frameUs+(second_ ? gapUs : 0))*cycles;
    if (ESP.getCycleCount()-epoch_<due) return;
    const bool onD7=second_ || !widths_.steer;
    rise(onD7 ? esc : steer,onD7 ? widths_.esc : widths_.steer,epoch_+due);
    second_=!onD7 && widths_.esc;
    if (!second_) ++frames_;
#endif
}
} // namespace rc::pwm
