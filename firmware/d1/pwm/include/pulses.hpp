#pragma once
#include <stdint.h>
#if defined(RC_D1_LOOPBACK) && (RC_D1_LOOPBACK != 1 || RC_SCOPE_PIN != 12 || RC_D1_PWM_SCOPE != 1)
#error PWM requires D6 only in loopback mode
#endif

namespace rc::pwm {
enum class LockCause : uint8_t {
    None, Internal, WifiOff, UartOverrun, UartRxError, UartBeforeReady,
    UartRead, UartCommand, UartTimeout, UartRxAfterDrain, UartRxBeforeDone, UartTx,
    D5Stop, D7Mode, D7Start, D7Edge, D7Width, D7Period, D7Missing,
    TimingStart, TimingRise, TimingFall, TimingTimer1, TimingBurst,
};

// Generator envelope in microseconds, NOT a calibrated servo or ESC profile.
// Zero omits a lane. The scope application selects only one lane per image.
struct Widths {
    uint16_t steer, esc;
    static constexpr bool fits(uint16_t us) { return us==0 || (us>=1000 && us<=2000); }
    constexpr bool valid() const { return (steer || esc) && fits(steer) && fits(esc); }
};

// One owner of GPIO12/13 and FRC1. No software rearm after a trip.
void begin();
#ifdef RC_D1_LOOPBACK
void inhibit(LockCause cause);
LockCause lockCause();
#else
void inhibit();
#endif
bool healthy();
bool busy();

class Burst {
public:
#ifdef RC_D1_LOOPBACK
    bool start(Widths widths, uint32_t first_rx_bound_us);
#else
    bool start(Widths widths);
#endif
    void poll();
    bool done() const { return finished_; }
#ifdef RC_D1_LOOPBACK
    unsigned width[5]{}, period[4]{}; // D7 capture in us; valid only after done()
#endif
private:
#ifdef RC_D1_LOOPBACK
    uint32_t first_rx_bound_us_{};
#endif
    Widths widths_{};
    uint32_t epoch_{}, start_us_{};
    uint8_t frames_{};
    bool started_{}, second_{}, finished_{};
};
} // namespace rc::pwm
