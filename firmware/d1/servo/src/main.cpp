#if !defined(RC_D1_SERVO_BENCH) || RC_D1_SERVO_BENCH != 1 || defined(SERVO_BENCH_HOST_SIMULATION) || \
    defined(RC_D1_BENCH) || defined(RC_D1_RADIO) || defined(RC_D1_PWM_SCOPE)
#error Use the isolated passive servo_bench environment
#endif
#include <Arduino.h>
#include <interrupts.h>
extern "C" {
#include <ets_sys.h>
#include <user_interface.h>
}
#include "console.hpp"
#include "passive.hpp"

namespace {
using namespace servo_bench;
constexpr auto kStop = D5, kServo = D6, kUnused = D7;
static_assert(kStop == 14 && kServo == 12 && kUnused == 13);
constexpr uint32_t kStopMask = 1u << kStop;
volatile uint32_t nc_open_generation = 0;

// Own the GPIO interrupt in this image. Arduino attachInterrupt(RISING)
// checks the final pin level before calling back; a brief opening could be lost.
void IRAM_ATTR nc_open_isr(void*, void*) {
    if (GPIE & kStopMask) {
        GPIEC = kStopMask;
        ++nc_open_generation;
    }
}
NcSample sample_nc() {
    esp8266::InterruptLock lock;
    // Fold in any pending rising edge before publishing the point-in-time pair.
    const bool open = (GPI & kStopMask) != 0;
    nc_open_isr(nullptr, nullptr);
    return {open, nc_open_generation};
}

class UsbTx {
public:
    bool ready() const { return size_ == 0; }
    bool try_send(const char* line, size_t size) {
        if (!ready() || size > buf_.size()) return false;
        memcpy(buf_.data(), line, size);
        size_ = size;
        return true;
    }
    bool pump() {
        // SDK reports a 128-byte capacity, but its writer waits at 127.
        const int room = Serial.availableForWrite() - 1;
        for (int i = 0; i < room && i < 64 && offset_ < size_; ++i) {
            if (Serial.write(static_cast<uint8_t>(buf_[offset_])) != 1) {
                size_ = offset_ = 0;
                return false;
            }
            ++offset_;
        }
        if (offset_ == size_) offset_ = size_ = 0;
        return true;
    }
private:
    std::array<char, kJsonCapacity> buf_{};
    size_t size_ = 0, offset_ = 0;
};

Passive authority;
UsbTx tx;
Console console(authority, tx);
Ms last_empty = 0, last_loop = 0, max_gap = 0;
bool off_requested = false;
unsigned reset_cause = 0;

bool wifi_off() { return off_requested && wifi_get_opmode() == NULL_MODE; }
void sample(Ms now) {
    const bool overrun = Serial.hasOverrun();
    const bool rx_error = Serial.hasRxError();
    if (overrun || rx_error) console.fault();
    console.observe(now, {sample_nc(), wifi_off() && !overrun && !rx_error});
}
} // namespace

void setup() {
    // Leave both lines high impedance; never enable a GPIO output on either.
    pinMode(kServo, INPUT);
    pinMode(kUnused, INPUT);
    pinMode(kStop, INPUT_PULLUP);
    ETS_GPIO_INTR_DISABLE();
    GPC(kStop) &= ~(0xFu << GPCI);
    GPIEC = kStopMask;
    ETS_GPIO_INTR_ATTACH(nc_open_isr, nullptr);
    GPC(kStop) |= RISING << GPCI;
    ETS_GPIO_INTR_ENABLE();

    // Arduino 3 already requests radio-off at boot. Never call the SDK's
    // persistent wifi_set_opmode() API, even when a change is needed here.
    off_requested = wifi_get_opmode() == NULL_MODE || wifi_set_opmode_current(NULL_MODE);
    Serial.begin(115200, SERIAL_8N1);
    Serial.setDebugOutput(false);
    const auto* reset = ESP.getResetInfoPtr();
    if (reset) reset_cause = reset->reason;
    last_empty = last_loop = millis();
    sample(last_loop);
    console.boot();
}

void loop() {
    const Ms now = millis();
    const Ms gap = elapsed(now, last_loop);
    if (gap > max_gap) max_gap = gap;
    last_loop = now;
    sample(now);
    for (unsigned budget = 0; budget < 64; ++budget) {
        const Ms before = millis();
        if (!Serial.available()) { last_empty = before; break; }
        const int byte = Serial.read();
        if (byte < 0) { console.fault(); break; }
        const bool overrun = Serial.hasOverrun();
        const bool bad_rx = Serial.hasRxError();
        if (overrun || bad_rx) console.fault();
        console.ingest(millis(), last_empty, static_cast<uint8_t>(byte));
    }
    const Ms process_at = millis();
    sample(process_at);
    if (!tx.pump()) console.fault();
    if (console.pending() && tx.ready()) {
        console.process(process_at, {reset_cause, ESP.getFreeHeap(), max_gap, ESP.getFreeContStack(), wifi_off()});
    }
}
