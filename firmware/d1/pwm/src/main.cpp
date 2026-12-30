// Isolated measurement only. Never connect the steering servo or the XL-5.
#if !defined(RC_D1_PWM_SCOPE) || RC_D1_PWM_SCOPE != 1 || defined(RC_D1_BENCH) || defined(RC_D1_RADIO)
#error PWM requires a separate scope image
#endif
#if !defined(RC_SCOPE_PIN) || (RC_SCOPE_PIN != 12 && RC_SCOPE_PIN != 13)
#error PWM requires exactly one scope pin
#endif
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include "permit.hpp"
#include "pulses.hpp"
#ifdef RC_D1_LOOPBACK
#include <cstdio>
#endif

namespace {
using namespace rc::pwm;
Permit permit;
Burst burst;
uint32_t rxEmptyAt;

// Timestamp *before* checking the FIFO, so a pause cannot rejuvenate an order.
bool rxEmpty() {
    const uint32_t before=micros();
    if (Serial.available()) return false;
    rxEmptyAt=before;
    return true;
}
bool announced=false, faultReported=false, doneReported=false;

template<size_t N> bool report(const char (&msg)[N]) {
    return Serial.availableForWrite()>static_cast<int>(N-1) &&
           Serial.write(reinterpret_cast<const uint8_t*>(msg),N-1)==N-1;
}
#ifdef RC_D1_LOOPBACK
bool reportLock(LockCause cause) {
    switch (cause) {
#define PWM_LOCK(cause, text) case LockCause::cause: return report("PWM LOCK " text "\n")
        PWM_LOCK(WifiOff, "WIFI_OFF");
        PWM_LOCK(UartOverrun, "UART_OVERRUN");
        PWM_LOCK(UartRxError, "UART_RX_ERROR");
        PWM_LOCK(UartBeforeReady, "UART_BEFORE_READY");
        PWM_LOCK(UartRead, "UART_READ");
        PWM_LOCK(UartCommand, "UART_COMMAND");
        PWM_LOCK(UartTimeout, "UART_TIMEOUT");
        PWM_LOCK(UartRxAfterDrain, "UART_RX_AFTER_DRAIN");
        PWM_LOCK(UartRxBeforeDone, "UART_RX_BEFORE_DONE");
        PWM_LOCK(UartTx, "UART_TX");
        PWM_LOCK(D5Stop, "D5_STOP");
        PWM_LOCK(D7Mode, "D7_GPIO_MODE");
        PWM_LOCK(D7Start, "D7_START");
        PWM_LOCK(D7Edge, "D7_EDGE");
        PWM_LOCK(D7Width, "D7_WIDTH");
        PWM_LOCK(D7Period, "D7_PERIOD");
        PWM_LOCK(D7Missing, "D7_MISSING");
        PWM_LOCK(TimingStart, "TIMING_START");
        PWM_LOCK(TimingRise, "TIMING_RISE");
        PWM_LOCK(TimingFall, "TIMING_FALL");
        PWM_LOCK(TimingTimer1, "TIMING_TIMER1");
        PWM_LOCK(TimingBurst, "TIMING_BURST");
#undef PWM_LOCK
        default: return report("PWM LOCK INTERNAL\n");
    }
}
LockCause commandFault() {
    return permit.timedOut() ? LockCause::UartTimeout : LockCause::UartCommand;
}
#else
constexpr LockCause commandFault() { return LockCause::None; }
#endif
void checkInput() {
#ifdef RC_D1_LOOPBACK
    const bool overrun=Serial.hasOverrun();
    const bool bad=overrun || Serial.hasRxError();
    if (bad) inhibit(overrun ? LockCause::UartOverrun : LockCause::UartRxError);
#else
    const bool bad=Serial.hasOverrun() || Serial.hasRxError();
#endif
    permit.tick(micros(),healthy(),bad);
}
void lockOut([[maybe_unused]] LockCause cause=LockCause::Internal) {
#ifdef RC_D1_LOOPBACK
    inhibit(cause);
    if (!faultReported) faultReported=reportLock(lockCause());
#else
    inhibit();
    if (!faultReported) faultReported=report("PWM LOCK\n");
#endif
}
} // namespace

void setup() {
    rc::pwm::begin();
    Serial.begin(115200);
    WiFi.persistent(false);
#ifdef RC_D1_LOOPBACK
    if (!WiFi.mode(WIFI_OFF)) inhibit(LockCause::WifiOff);
#else
    if (!WiFi.mode(WIFI_OFF)) rc::pwm::inhibit();
#endif
    checkInput();
}

void loop() {
    using namespace rc::pwm;
    checkInput();
    if (permit.locked()) return lockOut(commandFault());
    if (!announced) {
        // Never grant a command already buffered at boot or before READY.
        if (!rxEmpty()) return lockOut(LockCause::UartBeforeReady);
        if (permit.ready()) {
#ifdef RC_D1_LOOPBACK
            if (!healthy()) return lockOut();
            announced=report("PWM LOOP RXFIX D6 OUT D7 IN READY\n");
#else
            if constexpr (RC_SCOPE_PIN==D6) announced=report("PWM SCOPE D6 READY\n");
            else announced=report("PWM SCOPE D7 READY\n");
#endif
        }
        return;
    }

    // Bounded work even under a flood. No console output mid-burst.
#ifdef RC_D1_LOOPBACK
    unsigned budget=16;
    for (; budget && Serial.available(); --budget) {
#else
    for (unsigned budget=16; budget && Serial.available(); --budget) {
#endif
        const int c=Serial.read();
        if (c<0) return lockOut(LockCause::UartRead);
        permit.feedBuffered(micros(),static_cast<uint8_t>(c),rxEmptyAt);
        if (permit.locked()) return lockOut(commandFault());
    }
    checkInput();
    if (permit.locked()) return lockOut(commandFault());
    if (!rxEmpty()) {
#ifdef RC_D1_LOOPBACK
        // A byte arrived after the drain observed empty. Leave it queued and
        // preserve rxEmptyAt; only an unfinished command may defer take().
        if (budget && permit.awaitingByte()) return;
#endif
        return lockOut(LockCause::UartRxAfterDrain);
    }
#ifdef RC_D1_LOOPBACK
    uint32_t takeAt=micros();
    if (permit.quietElapsed(takeAt)) {
        // The earlier RX check can have preceded the end of the silence.
        // Recheck before spending the permit, without updating RX age.
        if (Serial.available()) return lockOut(LockCause::UartRxAfterDrain);
        checkInput(); // UART errors and latched STOP; also expires a stale line.
        takeAt=micros();
    }
    // If the silence had not elapsed at takeAt, do not cross it in take().
    const uint16_t width=permit.take(takeAt);
    if (permit.locked()) return lockOut(commandFault());
#else
    const uint16_t width=permit.take(micros());
#endif
    if (width) {
#ifdef RC_D1_LOOPBACK
        if (!burst.start({width,0},permit.firstRxBoundUs())) return lockOut();
#else
        if constexpr (RC_SCOPE_PIN==D6) {
            if (!burst.start({width,0})) return lockOut();
        } else {
            // Fixed timing reference, NOT a calibrated neutral or drive command.
            if (width!=1500 || !burst.start({0,1500})) return lockOut();
        }
#endif
    }
    burst.poll();
    if (!healthy()) return lockOut();
#ifdef RC_D1_LOOPBACK
    if (!burst.done() || doneReported) return;
    char msg[96];
    const auto& w=burst.width;
    const auto& p=burst.period;
    const int n=snprintf(msg,sizeof msg,"PWM LOOP W=%u,%u,%u,%u,%u P=%u,%u,%u,%u\nPWM DONE\n",
                         w[0],w[1],w[2],w[3],w[4],p[0],p[1],p[2],p[3]);
    if (n<=0 || size_t(n)>=sizeof msg) return lockOut();
    if (Serial.availableForWrite()<=n) return;
    checkInput();
    if (permit.locked()) return lockOut(commandFault());
    if (!rxEmpty()) return lockOut(LockCause::UartRxBeforeDone);
    if (!healthy()) return lockOut();
    if (Serial.write(reinterpret_cast<const uint8_t*>(msg),n)!=size_t(n)) return lockOut(LockCause::UartTx);
    doneReported=true;
#else
    if (burst.done() && !doneReported) doneReported=report("PWM DONE\n");
#endif
}
