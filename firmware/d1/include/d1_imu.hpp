#pragma once

#include <stddef.h>
#include <stdint.h>

namespace d1 {
// Each call is one bounded transaction. read returns true only for exactly n bytes.
struct Bus {
    virtual bool read(uint8_t addr, uint8_t reg, uint8_t* out, size_t n) = 0;
    virtual bool write(uint8_t addr, uint8_t reg, uint8_t val) = 0;
};

struct Sample {
    int16_t ax{}, ay{}, az{}, gx{}, gy{}, gz{};
    uint32_t seq{}, ms{};
};

class Imu {
public:
    // Call regularly with the same monotonic uint32_t millisecond clock as fresh().
    // No waits or internal retries; at most two bus operations per call.
    void poll(Bus& bus, uint32_t now_ms) {
        if (polled_ && now_ms == last_poll_) return;
        polled_ = true;
        last_poll_ = now_ms;
        uint8_t value = 0;
        switch (state_) {
        case State::Backoff:
            if (elapsed(now_ms, since_) < retry_ms) return;
            state_ = State::Probe;
            [[fallthrough]];
        case State::Probe: {
            const auto candidate = next_addr_;
            next_addr_ = candidate == 0x6a ? 0x6b : 0x6a;
            if (bus.read(candidate, 0x0f, &value, 1) && value == 0x6c) {
                addr_ = candidate;
                missed_ = false;
                state_ = State::StartReset;
                status_ = "setup";
            } else if (missed_) {
                restart(now_ms, "absent");
            } else {
                missed_ = true;
                status_ = "probe";
            }
            return;
        }
        case State::StartReset:
            if (!bus.write(addr_, 0x12, 0x01)) return restart(now_ms, "io");
            since_ = now_ms;
            state_ = State::WaitReset;
            return;
        case State::WaitReset:
            if (!bus.read(addr_, 0x12, &value, 1)) return restart(now_ms, "io");
            if ((value & 0x01) == 0) {
                setting_ = 0;
                state_ = State::Configure;
            } else if (elapsed(now_ms, since_) >= reset_ms) {
                restart(now_ms, "reset");
            }
            return;
        case State::Configure:
            if (!bus.write(addr_, settings_[setting_].reg, settings_[setting_].value)) {
                return restart(now_ms, "io");
            }
            if (++setting_ == setting_count) {
                setting_ = 0;
                state_ = State::Verify;
            }
            return;
        case State::Verify:
            if (!bus.read(addr_, settings_[setting_].reg, &value, 1)) {
                return restart(now_ms, "io");
            }
            if (value != settings_[setting_].value) return restart(now_ms, "config");
            if (++setting_ == setting_count) {
                since_ = now_ms;
                state_ = State::Settle;
                status_ = "settle";
            }
            return;
        case State::Settle: {
            if (elapsed(now_ms, since_) < settle_ms) return;
            // Clear any output latched before settling (BDU), without publishing it.
            uint8_t discard[12]{};
            if (!bus.read(addr_, 0x22, discard, sizeof discard)) return restart(now_ms, "io");
            since_ = now_ms;
            state_ = State::Stream;
            status_ = "wait";
            return;
        }
        case State::Stream:
            stream(bus, now_ms);
            return;
        }
    }

    bool fresh(uint32_t now_ms) const {
        return valid_ && elapsed(now_ms, sample_.ms) < expiry_ms;
    }

    const char* status() const { return status_; } // state as of the last poll
    uint8_t address() const { return addr_; } // 0 while no device is selected
    const Sample& sample() const { return sample_; } // last accepted; check fresh()

private:
    enum class State { Probe, StartReset, WaitReset, Configure, Verify, Settle, Stream, Backoff };
    struct Setting { uint8_t reg, value; };
    static constexpr Setting settings_[] = {
        {0x12, 0x44}, // CTRL3_C: BDU + IF_INC, little-endian data
        {0x10, 0x54}, // CTRL1_XL: 208 Hz, +/-16 g
        {0x11, 0x5c}, // CTRL2_G: 208 Hz, +/-2000 dps
    }; // FIFO stays in bypass after software reset.
    static constexpr size_t setting_count = sizeof settings_ / sizeof *settings_;
    static constexpr uint32_t reset_ms = 20, settle_ms = 80, expiry_ms = 50, retry_ms = 100;

    static uint32_t elapsed(uint32_t now, uint32_t then) {
        return static_cast<uint32_t>(now - then);
    }

    static int16_t decode(const uint8_t* bytes) {
        const int32_t word = bytes[0] + 256L * bytes[1];
        return static_cast<int16_t>(word < 32768 ? word : word - 65536);
    }

    void restart(uint32_t now, const char* reason) {
        valid_ = false;
        addr_ = 0;
        missed_ = false;
        since_ = now;
        state_ = State::Backoff;
        status_ = reason;
    }

    void stream(Bus& bus, uint32_t now) {
        if (elapsed(now, since_) >= expiry_ms) return restart(now, "stale");
        uint8_t ready = 0;
        if (!bus.read(addr_, 0x1e, &ready, 1)) return restart(now, "io");
        if ((ready & 0x03) != 0x03) return; // XLDA and GDA
        uint8_t raw[12]{};
        if (!bus.read(addr_, 0x22, raw, sizeof raw)) return restart(now, "io");
        since_ = now;
        int16_t axes[6]{};
        for (size_t i = 0; i < 6; ++i) {
            axes[i] = decode(raw + 2 * i);
            if (axes[i] >= 32113 || axes[i] <= -32113) { // >= 98% of raw full scale
                valid_ = false;
                status_ = "sat";
                return;
            }
        }
        sample_ = {axes[3], axes[4], axes[5], axes[0], axes[1], axes[2],
                   static_cast<uint32_t>(sample_.seq + 1u), now};
        valid_ = true;
        status_ = "ok";
    }

    Sample sample_{};
    State state_ = State::Probe;
    const char* status_ = "probe";
    uint32_t since_ = 0, last_poll_ = 0;
    size_t setting_ = 0;
    uint8_t addr_ = 0, next_addr_ = 0x6a;
    bool polled_ = false, missed_ = false, valid_ = false;
};
} // namespace d1
