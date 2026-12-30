#pragma once
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>

#define IRAM_ATTR
constexpr uint8_t RX=3;
#define NUM_DIGITAL_PINS 17
constexpr bool isFlashInterfacePin(uint8_t pin) { return pin>=6 && pin<=11; }
constexpr uint8_t D5 = 14, D6 = 12, D7 = 13;
constexpr uint32_t F_CPU = 80000000L;
constexpr int GPCI = 7, CHANGE = 3, INPUT = 0, INPUT_PULLUP = 2, SERIAL_8N1 = 0x1c;

namespace sim {
inline uint32_t clock_us = 0, irq_level = 0;
inline uint32_t defaults[16]{}, levels = 0, pending = 0;
inline void (*callbacks[16])(){};
inline int modes[16]{};
inline unsigned pin_mode_calls = 0;
inline bool resetting = false;
inline uint32_t reset_mask = 0;
inline bool defer_irq = false;
inline void (*on_micros)() = nullptr;

inline void service() {
    if (irq_level || defer_irq) return;
    const uint32_t status = std::exchange(pending, 0);
    irq_level = 15;
    for (unsigned pin = 0; pin < 16; ++pin) {
        if ((status & (1u << pin)) && callbacks[pin]) callbacks[pin]();
    }
    irq_level = 0;
}
inline void level(uint8_t pin, bool high) {
    const uint32_t bit = 1u << pin;
    if (((levels & bit) != 0) == high) return;
    levels ^= bit;
    if ((defaults[pin] >> GPCI) & 0xf) pending |= bit;
    service();
}
struct Clear {
    void operator=(uint32_t bits) { pending &= ~bits; }
};
inline Clear clear;
} // namespace sim

#define GPI sim::levels
#define GPIE sim::pending
#define GPIEC sim::clear
#define GPC(pin) sim::defaults[pin]
inline uint32_t micros() {
    if (sim::on_micros) sim::on_micros();
    return sim::clock_us;
}
inline uint32_t xt_rsil(uint32_t level) { return std::exchange(sim::irq_level, level); }
inline void xt_wsr_ps(uint32_t ps) { sim::irq_level = ps; sim::service(); }
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterrupt(int pin, void (*fn)(), int mode) {
    assert(sim::irq_level && (pin == D5 || pin == D6) && mode == CHANGE);
    sim::callbacks[pin] = fn;
    GPC(pin) = uint32_t(mode) << GPCI;
    GPIEC = 1u << pin;
}
inline void pinMode(uint8_t pin, int mode) {
    if (sim::resetting) {
        assert(pin <= 16 && pin != RX && !isFlashInterfacePin(pin) && mode == INPUT);
        assert(!(sim::reset_mask & (1u << pin)));
        sim::reset_mask |= 1u << pin;
        return;
    }
    assert((pin == D5 && mode == INPUT_PULLUP) || ((pin == D6 || pin == D7) && mode == INPUT));
    sim::modes[pin] = mode;
    ++sim::pin_mode_calls;
}

struct FakeSerial {
    std::deque<uint8_t> rx;
    std::string tx;
    int free = 128;
    bool overrun = false, rx_error = false, started = false;

    void begin(unsigned baud, int config) { assert(baud == 115200 && config == SERIAL_8N1); started = true; }
    int available() { assert(started); return static_cast<int>(rx.size()); }
    int availableForWrite() { assert(started && !sim::irq_level); return free; }
    bool hasOverrun() { assert(started && !sim::irq_level); return std::exchange(overrun, false); }
    bool hasRxError() { assert(started && !sim::irq_level); return std::exchange(rx_error, false); }
    int read() {
        assert(!sim::irq_level && !rx.empty());
        const auto c = rx.front();
        rx.pop_front();
        return c;
    }
    size_t write(const uint8_t* bytes, size_t count) {
        assert(!sim::irq_level && count <= 32 && count < static_cast<size_t>(free));
        tx.append(reinterpret_cast<const char*>(bytes), count);
        return count;
    }
};
inline FakeSerial Serial;
