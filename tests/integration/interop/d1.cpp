#include <src/main.cpp> // Vrai sketch, comme dans tests/test_radio_loop.cpp
#include "bench.hpp"

namespace bench {
using namespace rc::contracts;
namespace {
unsigned raw{}, statuses{}, last_seq{}, last_command{}, splits{};
Datagram replay;
bool duplicated{}, expired{};

void safe_outputs() {
    const auto& out = controller.output();
    assert(active && peerAdded && txCallback && rxCallback && d6Input && d7Input && pullup && risingEdge);
    assert(!out.pwm && !out.run && !out.center_allowed && !out.can_begin && !out.service_allowed);
    assert(!out.steer_us && !out.esc_us);
    rc::check::safe(out.telemetry);
}

void serial(unsigned t) {
    if (load(t) && t % 1000 == 0 && !Serial.fragment.empty()) ++splits;
    for (const auto& line : Serial.lines) {
        if (line.find("RAW ") == 0) {
            if (!load(t)) continue;
            ++raw;
            assert(t == kLoadStart + 20 * raw && imu.fresh(t) && imu.sample().seq > last_seq);
            last_seq = imu.sample().seq;
            assert(line == "RAW seq=" + std::to_string(last_seq) +
                    " age=0ms A=-32112,-32112,-32112 G=-32112,-32112,-32112\r\n");
        } else {
            const auto start = Serial.statusStart;
            ++statuses;
            assert(start == 1000 * statuses);
            assert(line.find("D1 BANC PWM=OFF NC=") == 0);
            assert(line.find(start == 9000 ? "NC=STOP edges=1" : "NC=CLOSED") != std::string::npos);
            const bool wait = start == 7000 || start == 9000;
            assert(line.find(wait ? "IMU=ok@6A RF=WAIT state=3 faults=" :
                                    "IMU=ok@6A RF=ACK state=3 faults=") != std::string::npos);
        }
    }
}
}

void start_car() {
    testPair = local_pair;
    ncLevel = LOW;
    setup();
    safe_outputs();
    // Même collision RAW/statut que dans test_radio_loop.cpp, sur chaque seconde.
    for (unsigned i=0; i<6; ++i) {
        Wire.regs[0x22 + 2*i] = std::uint8_t(-32112);
        Wire.regs[0x23 + 2*i] = std::uint8_t(std::uint16_t(-32112) >> 8);
    }
}
void to_car(Datagram data) {
    auto f = rc::check::canonical(data, Direction::StationToCar);
    if (f.header.type == RadioType::Command) {
        if (load(clock_ms)) assert(f.header.ack_valid && f.header.ack_seq);
        if (clock_ms < kCut) { replay = data; last_command = clock_ms; }
    }
    rxCallback(testPair.station.data(), data.data(), std::uint8_t(data.size()));
}
void tick_car(unsigned t) {
    assert(t == clock_ms + 1);
    clock_ms = t;
    Serial.drain(1);
    Serial.lines.clear();
    if (t == kOpen) { assert(controller.healthy()); ncLevel = 1; risingEdge(); }
    if (t == kClose) ncLevel = LOW;
    if (blackout(t) && t == last_command + 60) {
        assert(controller.healthy() && last_command >= kCut - 20 && !replay.empty());
        rxCallback(testPair.station.data(), replay.data(), std::uint8_t(replay.size()));
        duplicated = true;
    }
    loop();
    safe_outputs();
    if (t >= 30 && t < kOpen) assert(stop.closed() && !edges);
    assert(yields == t);
    if (load(t) || t == 6200 || t == 8200 || t >= 10000) assert(controller.healthy());
    if (t == kStop + 1 || t == kDisarm + 1) assert(!controller.linked());
    if (t == kStop + 1) assert(controller.output().telemetry.fault_mask & unsigned(Fault::StopGt));
    if (blackout(t)) {
        assert(controller.linked() == (t - last_command < 120));
        if (t == last_command + 120) expired = duplicated && !controller.linked();
    }
    if (t >= kOpen && t < kClose + 30) {
        assert(!stop.closed() && !controller.linked() && edges == 1);
        assert(controller.output().telemetry.fault_mask & unsigned(Fault::StopNc));
    }
    if (t == kClose + 30) assert(stop.closed());
    serial(t);
    if (outbound.size) {
        Datagram data(outbound.bytes.begin(), outbound.bytes.begin() + outbound.size);
        rc::check::canonical(data, Direction::CarToStation);
        txCallback(testPair.station.data(), 0);
        outbound.size = 0;
        to_station(std::move(data));
    }
}
void finish_car() {
    assert(raw == 200 && statuses == 11 && splits == 4 && Serial.fragment.empty());
    assert(expired && controller.healthy() && edges == 1 && stop.closed());
    std::printf("D1 : %u RAW / 4 s, %u statuts fractionnés sous charge, %u statuts au total ; "
                "doublon, expiration 120 ms et STOP D5 simulé OK\n", raw, splits, statuses);
}
}
