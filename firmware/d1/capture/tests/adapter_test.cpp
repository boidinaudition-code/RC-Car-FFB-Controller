#include <Arduino.h>
#include <iostream>
#include <string_view>

extern "C" void resetPins();
void setup();
void loop();
using sim::clock_us;

namespace {
void run(unsigned passes = 36) {
    while (passes--) loop();
}
void feed(std::string_view input) {
    for (const auto c : input) Serial.rx.push_back(static_cast<uint8_t>(c));
}
void command(std::string_view cmd) { feed(cmd); run(); }
bool irq_on() { return ((GPC(D6) >> GPCI) & 0xf) == CHANGE; }
std::string reply(uint32_t id) {
    const auto key = "\"req_id\":" + std::to_string(id) + ',';
    const auto at = Serial.tx.find(key);
    assert(at != std::string::npos && Serial.tx.find(key, at + 1) == std::string::npos);
    const auto end = Serial.tx.find('\n', at);
    assert(end != std::string::npos);
    return Serial.tx.substr(at, end - at);
}
void expect(uint32_t id, const char* text) {
    const auto value = reply(id);
    if (value.find(text) == std::string::npos) std::cerr << "missing " << text << " in " << value << '\n';
    assert(value.find(text) != std::string::npos);
}
bool stale_rejected(uint32_t id, uint32_t status_id, const char* scenario) {
    const auto accepted = "\"req_id\":" + std::to_string(id) + ",\"status\":\"OK\"";
    const auto state = reply(status_id);
    const bool ok = Serial.tx.find(accepted) == std::string::npos &&
                    state.find("\"isolation_attested\":false") != std::string::npos;
    if (!ok) std::cerr << scenario << ": stale entry " << id << ", " << state << '\n';
    return ok;
}
void pulse_nc() {
    sim::level(D5, true);
    sim::level(D5, false);
}
void wave(uint32_t duration, uint32_t period, uint32_t width, bool close = true) {
    const uint32_t start = clock_us;
    assert(irq_on());
    sim::level(D6, false);
    for (uint32_t offset = 100; offset < duration; offset += period) {
        clock_us = start + offset;
        sim::level(D6, true);
        loop();
        if (offset + width < duration) {
            clock_us = start + offset + width;
            sim::level(D6, false);
            loop();
        }
    }
    clock_us = start + duration;
    if (close) { run(); assert(!irq_on()); }
}
} // namespace

int main() {
    clock_us = UINT32_MAX - 100000;
    sim::levels = 1u << D5;
    sim::resetting = true;
    resetPins();
    sim::resetting = false;
    assert(sim::reset_mask == 0x1f037u && !Serial.started && Serial.tx.empty());
    setup();
    assert(sim::pin_mode_calls == 3 && !irq_on());
    run();
    assert(Serial.tx.find("D1 SERVO_CAPTURE PASSIVE V1") != std::string::npos);
    command("4294967295 status\r\n");
    expect(UINT32_MAX, "\"nc_open\":true");
    expect(UINT32_MAX, "\"nc_event_latched\":true");
    command("1 service enter isolated\n"); expect(1, "NOT_HEALTHY");
    sim::level(D5, false);
    run();
    clock_us += 29999;
    command("2 service enter isolated\n"); expect(2, "NOT_HEALTHY");
    ++clock_us;
    command("3 capture pwm 1\n"); expect(3, "WRONG_STATE");
    command("4 service enter isolated\n"); expect(4, "\"status\":\"OK\"");
    command("5 capture pwm 01\n"); expect(5, "BAD_ARG");
    command("6 capture pwm 11\n"); expect(6, "BAD_ARG");
    command("7 capture pwm 0\n"); expect(7, "BAD_ARG");
    command("8 capture pwm 1\n");
    command("9 capture pwm 1\n"); expect(9, "\"status\":\"BUSY\"");
    wave(1000000, 20000, 1370); // Micros wraps during the capture.
    expect(8, "\"samples\":49"); expect(8, "\"mean\":1370"); expect(8, "\"mean\":20000");
    command("10 status\n"); expect(10, "\"capturing\":false");
    assert(reply(10).find("samples") == std::string::npos);

    command("11 capture pwm 10\n");
    wave(10000000, 40000, 2500);
    expect(11, "\"duration_us\":10000000"); expect(11, "\"samples\":249");
    command("12 capture pwm 1\n");
    wave(1000000, 9998, 250); // Exclusive end clips the last high.
    expect(12, "\"clipped_end\":1"); expect(12, "\"samples\":100");
    sim::level(D6, false);

    command("13 capture pwm 1\n");
    const auto hold = xt_rsil(15);
    sim::level(D5, true);
    sim::level(D5, false); // Coalesced IRQ; level is already closed.
    xt_wsr_ps(hold);
    assert(!irq_on());
    run(); expect(13, "NC_EVENT"); expect(13, "\"stats\":null");
    clock_us += 30000;
    command("14 status\n"); expect(14, "\"nc_healthy\":true"); expect(14, "PASSIVE_IDLE");
    command("15 capture pwm 1\n"); expect(15, "WRONG_STATE");
    command("16 service enter isolated\n");

    command("17 capture pwm 1\n");
    Serial.free = 0;
    const auto prior = Serial.tx.size();
    feed("30 status\n31 status\n32 status\n33 status\n34 status\n35 status\n36 status\nSTOP\r\n");
    run(1); assert(irq_on());
    run(1); assert(!irq_on() && Serial.tx.size() == prior);
    Serial.free = 128;
    run(); expect(17, "\"quality\":\"STOP\"");
    command("18 status\n"); expect(18, "PASSIVE_IDLE"); expect(18, "\"dropped_commands\":3");

    command("19 service enter isolated\n");
    command("20 capture pwm 1\n");
    for (int i = 0; i < 128; ++i) {
        ++clock_us;
        sim::level(D6, (i % 2) == 0);
    }
    assert(!irq_on());
    run(); expect(20, "EDGE_OVERFLOW"); expect(20, "\"stats\":null");
    command("21 capture pwm 1\n");
    Serial.free = 0;
    command("22 service exit\n"); assert(!irq_on());
    Serial.free = 128;
    run(); expect(21, "SERVICE_EXIT"); expect(22, "\"status\":\"OK\"");

    command("23 service enter isolated\n");
    command("24 capture pwm 1\n");
    Serial.overrun = true;
    command("25 service enter isolated\n"); assert(!irq_on());
    expect(24, "UART_LOSS_OR_BACKLOG");
    command("\n26 status\n"); expect(26, "\"uart_faults\":1"); expect(26, "PASSIVE_IDLE");
    command("27 service enter isolated\n");
    command("28 capture pwm 1\n");
    wave(1000000, 20000, 800, false);
    sim::defer_irq = true;
    sim::level(D6, true);
    assert(GPIE & (1u << D6));
    loop();
    sim::defer_irq = false;
    sim::service();
    run(); expect(28, "WINDOW_TIMING"); expect(28, "\"stats\":null");

    command("29 capture pwm 1\n");
    clock_us += 1000000;
    run(); expect(29, "SIGNAL_GAP_OR_CADENCE"); expect(29, "\"samples\":0");
    command("50 capture pwm 1\n");
    wave(1000000, 20000, 1100, false);
    feed(std::string(67, 'z') + "\nSTOP\n"); // More RX than the boundary may safely drain.
    run(); expect(50, "UART_LOSS_OR_BACKLOG");
    command("51 status\n"); expect(51, "PASSIVE_IDLE");

    bool ok = true;
    Serial.free = 0;
    command("60 status\n"); // Occupy TX while idle, then fill a queue slot.
    command("61 service enter isolated\n");
    sim::level(D5, true);
    run();
    sim::level(D5, false);
    run();
    clock_us += 30000;
    Serial.free = 128;
    run(); expect(60, "PASSIVE_IDLE");
    command("62 status\n");
    ok &= stale_rejected(61, 62, "queued while idle");
    command("STOP\n");

    command("63 service enter "); // Still incomplete when NC is observed.
    pulse_nc();
    feed("isol");
    run();
    clock_us += 30000;
    command("ated\n64 status\n");
    ok &= stale_rejected(63, 64, "partial line across NC");
    command("STOP\n");

    Serial.free = 0;
    command("65 status\n");
    pulse_nc();
    feed(std::string(66, 'z') + "\n66 service enter isolated\n");
    run(1); // The entire stale Enter is still unread after one RX budget.
    assert(!Serial.rx.empty());
    clock_us += 30000;
    Serial.free = 128;
    command("67 status\n81 service enter isolated\n"); // Fresh bytes behind the old backlog.
    ok &= stale_rejected(66, 67, "RX backlog across NC");
    command("STOP\n");

    command("68 service enter isolated\n"); expect(68, "\"status\":\"OK\"");
    command("69 capture pwm 1\n"); assert(irq_on());
    command("70 service enter ");
    sim::on_micros = [] {
        static unsigned locked_samples = 0;
        // The window observes NC after both ordinary loop polls.
        if (sim::irq_level && ++locked_samples == 3) {
            sim::on_micros = nullptr;
            pulse_nc();
        }
    };
    run(1); assert(!sim::on_micros && !irq_on());
    run(); expect(69, "NC_EVENT"); expect(69, "\"stats\":null");
    clock_us += 30000;
    command("isolated\n71 status\n");
    ok &= stale_rejected(70, 71, "NC consumed by window");
    command("STOP\n");

    sim::level(D5, true);
    run();
    clock_us += 30000;
    command("72 status\n"); expect(72, "\"nc_open\":true");
    expect(72, "\"isolation_attested\":false");
    sim::level(D5, false);
    run();
    clock_us += 30000;
    command("73 service enter isolated\n"); expect(73, "\"status\":\"OK\"");

    command("ST");
    pulse_nc();
    const auto before_stop = Serial.tx.size();
    command("OP\r\n");
    assert(Serial.tx.find("\"req_id\":null,\"status\":\"OK\"", before_stop) != std::string::npos);
    clock_us += 30000;
    command("74 service enter isolated\n"); expect(74, "\"status\":\"OK\"");

    sim::on_micros = [] {
        static unsigned locked_samples = 0;
        // The start guard observes NC after the dispatch poll, not in it.
        if (sim::irq_level && ++locked_samples == 4) {
            sim::on_micros = nullptr;
            pulse_nc();
        }
    };
    command("75 capture pwm 1\n76 service enter ");
    assert(!sim::on_micros && !irq_on()); expect(75, "NOT_HEALTHY");
    clock_us += 30000;
    command("isolated\n77 status\n");
    ok &= stale_rejected(76, 77, "NC consumed by capture start");
    command("STOP\n");

    Serial.free = 0;
    pulse_nc();
    command("78 status\n");
    command("79 service enter isolated\n"); // Read during the guard, dispatched after it.
    clock_us += 30000;
    Serial.free = 128;
    run();
    command("80 status\n");
    ok &= stale_rejected(79, 80, "entry read during the NC guard");

    assert(ok);
    expect(81, "\"status\":\"OK\"");
    std::cout << Serial.tx;
}
