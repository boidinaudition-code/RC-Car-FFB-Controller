#include "permit.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace {
using rc::pwm::Permit;
using std::uint32_t;

constexpr uint32_t kFirst = 31000;

void qualify(Permit& permit, uint32_t boot_us = 1000) {
    permit.tick(boot_us, true, false);
    assert(!permit.ready() && !permit.locked());
    permit.tick(boot_us + 29999u, true, false);
    assert(!permit.ready() && !permit.locked());
    permit.tick(boot_us + 30000u, true, false);
    assert(permit.ready() && !permit.locked());
}

void byte(Permit& permit, uint32_t now_us, std::uint8_t value) {
    permit.tick(now_us, true, false);
    permit.feed(now_us, value);
}

void send(Permit& permit, uint32_t now_us, const char* text) {
    for (; *text; ++text) {
        byte(permit, now_us, static_cast<std::uint8_t>(*text));
    }
}

void expect_locked(Permit& permit, uint32_t now_us) {
    assert(permit.locked() && !permit.ready());
    assert(permit.take(now_us) == 0);
    send(permit, now_us + 30000u, "SCOPE REF\n");
    permit.tick(now_us + 40000u, true, false);
    assert(permit.locked() && !permit.ready() && permit.take(now_us + 40000u) == 0);
}

void qualification() {
    Permit early;
    assert(!early.ready() && !early.locked() && early.take(1000) == 0);
    early.tick(1000, true, false);
    byte(early, kFirst - 1, 'S');
    expect_locked(early, kFirst - 1);

    Permit idle;
    qualify(idle);
    idle.tick(kFirst + 250000u, true, false);
    assert(idle.ready() && !idle.locked() && idle.take(kFirst + 250000u) == 0);
    send(idle, kFirst + 250000u, "SCOPE REF\n");
    assert(idle.take(kFirst + 260000u) == 1500);
}

void valid_lines() {
    const struct { const char* line; std::uint16_t width_us; } cases[] = {
        {"SCOPE LOW\n", 1450}, {"SCOPE LOW\r\n", 1450},
        {"SCOPE REF\n", 1500}, {"SCOPE REF\r\n", 1500},
        {"SCOPE TOP\n", 1550}, {"SCOPE TOP\r\n", 1550},
    };
    for (const auto& test : cases) {
        Permit permit;
        qualify(permit);
        send(permit, kFirst, test.line);
        assert(permit.ready() && !permit.locked());
        assert(permit.take(kFirst) == 0);
        permit.tick(kFirst + 9999u, true, false);
        assert(permit.take(kFirst + 9999u) == 0);
        permit.tick(kFirst + 10000u, true, false);
        assert(permit.take(kFirst + 10000u) == test.width_us);
        assert(!permit.ready() && !permit.locked() && permit.take(kFirst + 10000u) == 0);
        permit.tick(kFirst + 250000u, true, false);
        assert(!permit.ready() && !permit.locked() && permit.take(kFirst + 250000u) == 0);
        byte(permit, kFirst + 250001u, 'S');
        expect_locked(permit, kFirst + 250001u);
    }
}

void rejects_noise_and_extras() {
    for (const char* invalid : {"s", " SCOPE LOW\n", "SCOPE\tLOW\n", "SCOPE  LOW\n",
                                "SCOPE 1400\n", "SCOPE 1540\n", "SCOPE 1551\n", "SCOPE 145\n",
                                "SCOPE LOW \n", "SCOPE LOW0\n", "SCOPE LOW\r\r",
                                "SCOPE LOW\rX", "SCOPE LOW\n\n", "SCOPE LOW\nSCOPE REF\n"}) {
        Permit permit;
        qualify(permit);
        send(permit, kFirst, invalid);
        expect_locked(permit, kFirst);
    }
    for (std::uint8_t noise : {std::uint8_t{0}, std::uint8_t{0x80}, std::uint8_t{0xff}}) {
        Permit permit;
        qualify(permit);
        send(permit, kFirst, "SCOPE L");
        byte(permit, kFirst, noise);
        expect_locked(permit, kFirst);
    }
    Permit extra_at_grant;
    qualify(extra_at_grant);
    send(extra_at_grant, kFirst, "SCOPE LOW\n");
    byte(extra_at_grant, kFirst + 10000u, '\n');
    expect_locked(extra_at_grant, kFirst + 10000u);
}

void deadlines(uint32_t first_us) {
    for (uint32_t age_us : {249999u, 250000u, 250001u}) {
        Permit permit;
        qualify(permit, first_us - 30000u);
        send(permit, first_us, "SCOPE TOP");
        byte(permit, first_us + age_us - 10000u, '\n');
        const auto now_us = first_us + age_us;
        if (age_us == 249999u) {
            assert(permit.take(now_us) == 1550 && !permit.locked());
        } else {
            assert(permit.take(now_us) == 0);
            expect_locked(permit, now_us);
        }
    }

    for (const char* incomplete : {"S", "SCOPE LOW", "SCOPE REF\r"}) {
        Permit permit;
        qualify(permit, first_us - 30000u);
        send(permit, first_us, incomplete);
        permit.tick(first_us + 249999u, true, false);
        assert(!permit.locked() && permit.take(first_us + 249999u) == 0);
        permit.tick(first_us + 250000u, true, false);
        expect_locked(permit, first_us + 250000u);
    }

    Permit late_lf;
    qualify(late_lf, first_us - 30000u);
    send(late_lf, first_us, "SCOPE LOW\r");
    late_lf.tick(first_us + 249999u, true, false);
    assert(late_lf.take(first_us + 249999u) == 0);
    late_lf.feed(first_us + 250000u, '\n');
    expect_locked(late_lf, first_us + 250000u);
}

void wrapping_clocks() {
    Permit qualification_wrap;
    qualify(qualification_wrap, UINT32_MAX - 10000u);

    Permit silence_wrap;
    const uint32_t lf_us = UINT32_MAX - 5000u;
    qualify(silence_wrap, lf_us - 40000u);
    send(silence_wrap, lf_us - 10000u, "SCOPE LOW\r");
    byte(silence_wrap, lf_us, '\n');
    assert(silence_wrap.take(lf_us) == 0); // Silence starts at LF, not CR.
    assert(silence_wrap.take(lf_us + 9999u) == 0);
    assert(silence_wrap.take(lf_us + 10000u) == 1450);

    deadlines(UINT32_MAX - 100000u);
}

void faults() {
    const struct { bool closed; bool rx_error; } cases[] = {{false, false}, {true, true}};
    for (const auto& fault : cases) {
        Permit boot;
        boot.tick(1000, fault.closed, fault.rx_error);
        expect_locked(boot, 1000);

        Permit settling;
        settling.tick(1000, true, false);
        settling.tick(kFirst, fault.closed, fault.rx_error);
        expect_locked(settling, kFirst);

        for (const char* text : {"", "SCOPE L", "SCOPE LOW\r", "SCOPE LOW\n"}) {
            Permit permit;
            qualify(permit);
            send(permit, kFirst, text);
            permit.tick(kFirst + 10000u, fault.closed, fault.rx_error);
            expect_locked(permit, kFirst + 10000u);
        }

        Permit spent;
        qualify(spent);
        send(spent, kFirst, "SCOPE REF\n");
        assert(spent.take(kFirst + 10000u) == 1500 && !spent.locked());
        spent.tick(kFirst + 10001u, fault.closed, fault.rx_error);
        expect_locked(spent, kFirst + 10001u);
    }
}
} // namespace

int main() {
    qualification();
    valid_lines();
    rejects_noise_and_extras();
    deadlines(kFirst);
    wrapping_clocks();
    faults();
    std::puts("Permit: 6 suites OK");
}