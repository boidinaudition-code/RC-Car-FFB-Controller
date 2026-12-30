#pragma once

#include <cstdint>

namespace rc::pwm {

class Permit {
public:
    static constexpr std::uint32_t kMaxAgeUs = 250000u;
#ifdef RC_D1_LOOPBACK
    std::uint32_t firstRxBoundUs() const { return since_us_; }
#endif
    // L'appelant transmet le STOP mémorisé et traite les octets RX avant take().
    void tick(std::uint32_t now_us, bool closed, bool rxError) {
        if (!closed || rxError) {
            state_ = State::Locked;
        } else if (state_ == State::Boot) {
            since_us_ = now_us;
            state_ = State::Qualifying;
        } else if (state_ == State::Qualifying && elapsed(now_us, since_us_) >= 30000u) {
            state_ = State::Ready;
        } else {
            expire(now_us);
        }
    }

    // Direct input with an arrival timestamp, without a receive queue.
    void feed(std::uint32_t now_us, std::uint8_t byte) {
        feedBuffered(now_us, byte, now_us);
    }

    // UART bytes have no individual timestamp. Include the entire interval
    // since the last empty observation in the age of the first byte.
    void feedBuffered(std::uint32_t now_us, std::uint8_t byte, std::uint32_t last_empty_us) {
        if (state_ == State::Ready) {
            since_us_ = last_empty_us;
            state_ = State::Receiving;
        }
        expire(now_us);

        if (state_ == State::Receiving && pos_ < kCommandLength) {
            for (unsigned i = 0; i < kCommandCount; ++i) {
                if (byte != static_cast<std::uint8_t>(kCommands[i].text[pos_])) {
                    candidates_ &= ~(1u << i);
                }
            }
            ++pos_;
            if (candidates_ == 0) {
                state_ = State::Locked;
            }
        } else if (state_ == State::Receiving && byte == 0x0d) {
            state_ = State::AfterCr;
        } else if ((state_ == State::Receiving || state_ == State::AfterCr) && byte == 0x0a) {
            lf_us_ = now_us;
            state_ = State::Quiet;
        } else {
            state_ = State::Locked;
        }
    }

    bool ready() const { return state_ == State::Ready || active_line(); }
    bool locked() const { return state_ == State::Locked; }
#ifdef RC_D1_LOOPBACK
    bool timedOut() const { return timed_out_; }
    bool awaitingByte() const {
        return state_ == State::Ready || state_ == State::Receiving || state_ == State::AfterCr;
    }
#endif

    bool quietElapsed(std::uint32_t now_us) const {
        return state_ == State::Quiet && elapsed(now_us, lf_us_) >= 10000u;
    }

    std::uint16_t take(std::uint32_t now_us) {
        expire(now_us);
        if (!quietElapsed(now_us)) {
            return 0;
        }
        state_ = State::Spent;
        for (unsigned i = 0; i < kCommandCount; ++i) {
            if (candidates_ & (1u << i)) {
                return kCommands[i].width_us;
            }
        }
        return 0;
    }

private:
    enum class State { Boot, Qualifying, Ready, Receiving, AfterCr, Quiet, Spent, Locked };
    struct Command {
        char text[sizeof(u8"SCOPE LOW")];
        std::uint16_t width_us;
    };
    static constexpr Command kCommands[] = {
        {u8"SCOPE LOW", 1450}, {u8"SCOPE REF", 1500}, {u8"SCOPE TOP", 1550},
    };
    static constexpr unsigned kCommandCount = sizeof(kCommands) / sizeof(kCommands[0]);
    static constexpr unsigned kCommandLength = sizeof(kCommands[0].text) - 1;

    static std::uint32_t elapsed(std::uint32_t now_us, std::uint32_t then_us) {
        return static_cast<std::uint32_t>(now_us - then_us);
    }

    bool active_line() const {
        return state_ == State::Receiving || state_ == State::AfterCr || state_ == State::Quiet;
    }

    void expire(std::uint32_t now_us) {
        if (active_line() && elapsed(now_us, since_us_) >= kMaxAgeUs) {
#ifdef RC_D1_LOOPBACK
            timed_out_ = true;
#endif
            state_ = State::Locked;
        }
    }

#ifdef RC_D1_LOOPBACK
    bool timed_out_ = false;
#endif
    State state_ = State::Boot;
    std::uint32_t since_us_ = 0; // Premier tick, puis premier octet.
    std::uint32_t lf_us_ = 0;
    unsigned candidates_ = (1u << kCommandCount) - 1u;
    unsigned pos_ = 0;
};

} // namespace rc::pwm