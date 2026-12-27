#include "d1_imu.hpp"

#include <cassert>
#include <cstring>
#include <limits>

namespace {
struct FakeBus : d1::Bus {
    uint8_t present = 0x6a;
    uint8_t who = 0x6c;
    uint8_t registers[256]{};
    uint8_t ready = 0;
    unsigned ops = 0, bursts = 0, resets = 0;
    unsigned probes[2]{};
    unsigned reset_polls = 2, reset_left = 0;
    bool corrupt = false, fail_burst = false;
    int16_t raw[6]{-123, 456, -789, 1011, -1213, 1415}; // gyro first on wire

    bool read(uint8_t addr, uint8_t reg, uint8_t* out, size_t n) override {
        ++ops;
        assert(addr == 0x6a || addr == 0x6b);
        if (reg == 0x0f) ++probes[addr - 0x6a];
        if (addr != present) return false;
        if (reg == 0x22) {
            assert(n == 12 && registers[0x12] == 0x44);
            ++bursts;
            for (size_t i = 0; i < 6; ++i) {
                const auto word = static_cast<uint16_t>(raw[i]);
                out[2 * i] = static_cast<uint8_t>(word);
                if (fail_burst) return false; // failed read can modify output
                out[2 * i + 1] = static_cast<uint8_t>(word >> 8);
            }
            ready = 0;
            return true;
        }
        assert(n == 1);
        if (reg == 0x12 && reset_left != 0 && --reset_left == 0) {
            registers[0x12] = 0;
        }
        if (reg == 0x0f) *out = who;
        else if (reg == 0x1e) *out = ready;
        else *out = registers[reg];
        return true;
    }

    bool write(uint8_t addr, uint8_t reg, uint8_t val) override {
        ++ops;
        assert(addr == present && who == 0x6c);
        if (reg == 0x12 && val == 1) {
            ++resets;
            reset_left = reset_polls;
            std::memset(registers, 0, sizeof registers);
            ready = 0;
        } else {
            assert(reset_left == 0);
        }
        registers[reg] = corrupt && reg == 0x11 ? static_cast<uint8_t>(val ^ 4) : val;
        return true;
    }
};

bool status(const d1::Imu& imu, const char* expected) {
    return std::strcmp(imu.status(), expected) == 0;
}

void poll(d1::Imu& imu, FakeBus& bus, uint32_t now) {
    bus.ops = 0;
    imu.poll(bus, now);
    assert(bus.ops <= 2);
}

uint32_t initialize(d1::Imu& imu, FakeBus& bus, uint32_t start) {
    const auto previous = bus.bursts;
    for (uint32_t dt = 0; dt < 250; ++dt) {
        bus.ready = 3;
        const auto now = static_cast<uint32_t>(start + dt);
        poll(imu, bus, now);
        if (bus.bursts != previous) {
            assert(dt >= 80);
            assert(!imu.fresh(now)); // discard the startup frame
            assert(bus.registers[0x12] == 0x44);
            assert(bus.registers[0x10] == 0x54);
            assert(bus.registers[0x11] == 0x5c);
            return now;
        }
    }
    assert(false && "startup never completed");
    return start;
}

void reads_complete_frames_and_expires() {
    FakeBus bus;
    bus.present = 0x6b;
    d1::Imu imu;
    assert(imu.address() == 0 && !imu.fresh(0) && imu.sample().seq == 0);
    const auto t = initialize(imu, bus, 0);
    assert(bus.probes[0] == 1 && bus.probes[1] == 1 && imu.address() == 0x6b);
    for (uint8_t flags = 0; flags < 3; ++flags) {
        bus.ready = flags;
        poll(imu, bus, t + 1 + flags);
        assert(bus.bursts == 1 && imu.sample().seq == 0);
    }
    bus.ready = 3;
    poll(imu, bus, t + 4);
    const auto s = imu.sample();
    assert(s.ax == 1011 && s.ay == -1213 && s.az == 1415);
    assert(s.gx == -123 && s.gy == 456 && s.gz == -789);
    assert(s.seq == 1 && s.ms == t + 4 && status(imu, "ok"));
    poll(imu, bus, t + 5);
    assert(bus.bursts == 2 && imu.sample().seq == 1);
    assert(imu.fresh(s.ms + 49));
    assert(!imu.fresh(s.ms + 50));
    bus.ready = 3; // a latched DRDY after a long pause is not fresh
    poll(imu, bus, s.ms + 50);
    assert(status(imu, "stale") && imu.address() == 0 && imu.sample().seq == 1);
    assert(bus.bursts == 2);
}

void rejects_bad_identity_configuration_and_reset() {
    FakeBus bus;
    d1::Imu imu;
    bus.who = 0xff;
    for (uint32_t t = 0; t < 300; ++t) poll(imu, bus, t);
    assert(bus.resets == 0 && bus.bursts == 0 && imu.address() == 0);
    assert(bus.probes[0] >= 2 && bus.probes[1] >= 2);
    bus.who = 0x6c;
    bus.corrupt = true;
    bool config_error = false;
    for (uint32_t t = 300; t < 600; ++t) {
        poll(imu, bus, t);
        config_error = config_error || status(imu, "config");
    }
    assert(config_error && bus.resets > 0 && bus.bursts == 0 && !imu.fresh(600));
    bus.corrupt = false;
    bus.reset_polls = 1000;
    bool reset_error = false;
    for (uint32_t t = 600; t < 900; ++t) {
        poll(imu, bus, t);
        reset_error = reset_error || status(imu, "reset");
    }
    assert(reset_error && bus.bursts == 0 && !imu.fresh(900));
    bus.reset_polls = 2;
    initialize(imu, bus, 900);
}

void rejects_saturation_and_recovers_after_io_error() {
    FakeBus bus;
    d1::Imu imu;
    const auto t = initialize(imu, bus, 0);
    bus.ready = 3;
    poll(imu, bus, t + 1);
    assert(imu.fresh(t + 1));
    for (unsigned axis = 0; axis < 6; ++axis) {
        const auto value = bus.raw[axis];
        bus.raw[axis] = axis % 2 ? std::numeric_limits<int16_t>::min() : 32113;
        bus.ready = 3;
        poll(imu, bus, t + 2 + axis);
        assert(status(imu, "sat") && !imu.fresh(t + 2 + axis));
        assert(imu.sample().seq == 1 && imu.sample().ms == t + 1);
        bus.raw[axis] = value;
    }
    bus.ready = 3;
    poll(imu, bus, t + 8);
    assert(imu.fresh(t + 8) && imu.sample().seq == 2);
    bus.ready = 3;
    bus.fail_burst = true;
    poll(imu, bus, t + 9);
    assert(status(imu, "io") && !imu.fresh(t + 9) && imu.address() == 0);
    assert(imu.sample().seq == 2 && imu.sample().gx == -123);
    bus.fail_burst = false;
    bus.present = 0; // unplugged through the first retry
    for (uint32_t dt = 10; dt < 150; ++dt) poll(imu, bus, t + dt);
    assert(imu.address() == 0 && !imu.fresh(t + 149));
    bus.present = 0x6b;
    const auto resumed = initialize(imu, bus, t + 150);
    bus.ready = 3;
    poll(imu, bus, resumed + 1);
    assert(imu.fresh(resumed + 1) && imu.address() == 0x6b && imu.sample().seq == 3);
    bus.present = 0;
    poll(imu, bus, resumed + 2);
    assert(status(imu, "io") && imu.address() == 0 && !imu.fresh(resumed + 2));
}

void waits_after_settle_and_backs_off_across_wrap() {
    const auto max = std::numeric_limits<uint32_t>::max();
    FakeBus bus;
    d1::Imu imu;
    const auto t = initialize(imu, bus, max - 165);
    poll(imu, bus, t + 49);
    assert(status(imu, "wait") && !imu.fresh(t + 49) && imu.sample().seq == 0);
    const auto expires = t + 50;
    poll(imu, bus, expires);
    assert(status(imu, "stale") && imu.address() == 0 && bus.ops == 0);
    const auto retry = static_cast<uint32_t>(expires + 100);
    assert(retry < 100);
    poll(imu, bus, retry - 1);
    assert(bus.ops == 0);
    poll(imu, bus, retry);
    assert(bus.ops == 1 && bus.probes[1] == 1);
    poll(imu, bus, retry);
    assert(bus.ops == 0);
    const auto restarted = initialize(imu, bus, retry + 1);
    bus.raw[0] = -32112; // largest magnitude still accepted
    bus.raw[1] = 32112;
    bus.ready = 3;
    poll(imu, bus, restarted + 1);
    assert(imu.fresh(restarted + 1) && imu.sample().gx == -32112 && imu.sample().gy == 32112);
}

void handles_millis_wrap() {
    const auto max = std::numeric_limits<uint32_t>::max();
    {
        FakeBus bus;
        d1::Imu imu;
        const auto t = initialize(imu, bus, max - 40);
        assert(t < 250);
    }
    {
        FakeBus bus;
        d1::Imu imu;
        const auto t = initialize(imu, bus, max - 120);
        bus.ready = 3;
        poll(imu, bus, t + 1);
        assert(imu.sample().ms > max - 50);
        assert(imu.fresh(0));
        const auto expires = static_cast<uint32_t>(imu.sample().ms + 50);
        assert(imu.fresh(expires - 1) && !imu.fresh(expires));
        poll(imu, bus, expires);
        assert(status(imu, "stale"));
    }
}
} // namespace

int main() {
    reads_complete_frames_and_expires();
    rejects_bad_identity_configuration_and_reset();
    rejects_saturation_and_recovers_after_io_error();
    waits_after_settle_and_backs_off_across_wrap();
    handles_millis_wrap();
}
