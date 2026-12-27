#include "d1_controller.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <limits>

namespace {
using namespace rc::contracts;
using rc::radio::Role;
using rc::radio::Session;
using rc::radio::kCommandTimeoutMs;
using rc::radio::kNominalPeriodMs;

struct Packet {
    std::array<std::uint8_t, kMaxDecodedBytes> data{};
    std::size_t size{};
    Bytes bytes() const { return {data.data(), size}; }
};

struct Backend final : rc::radio::Backend {
    Packet last{};
    unsigned sent{};
    std::uint64_t nonce{100};
    bool ready{true}, fail{};
    bool encrypted_peer_ready() const override { return ready; }
    bool fresh_nonce(std::uint64_t& value) override { value = ++nonce; return true; }
    bool try_send(Bytes b) override {
        if (fail) return false;
        assert(b.size <= last.data.size());
        std::copy_n(b.data, b.size, last.data.begin());
        last.size = b.size;
        ++sent;
        return true;
    }
};

const rc::wire::Codec codec;
constexpr auto to_car = Direction::StationToCar;
constexpr auto to_station = Direction::CarToStation;

Packet encode(const RadioFrame& frame) {
    Packet p;
    const auto r = codec.encode_radio(frame, to_car, {p.data.data(), p.data.size()});
    assert(r.value);
    p.size = *r.value;
    return p;
}

RadioFrame decode(const Packet& p, Direction d) {
    const auto r = codec.decode_radio(p.bytes(), d);
    assert(r.value);
    return *r.value;
}

bool fault(const Telemetry& t, Fault f) { return (t.fault_mask & rc::safety::bit(f)) != 0; }

void unqualified(const Telemetry& t) {
    assert(t.state == State::Failsafe);
    assert(fault(t, Fault::ImuInvalid) && fault(t, Fault::ConfigInvalid));
    assert(t.validity == 0 && t.local_accel_cap_pct == 0);
    assert(t.imu_age_ms == 0xffff && t.steering_pwm_us == 0xffff && t.esc_pwm_us == 0xffff);
    assert(t.ax == 0 && t.ay == 0 && t.az == 0 && t.gx == 0 && t.gy == 0 && t.gz == 0);
}

struct Link {
    Backend station_io, car_io;
    Session station{Role::Station, station_io};
    d1::Controller car{car_io};

    void passive() const {
        const auto& o = car.output();
        assert(!o.run && !o.pwm && !o.center_allowed && !o.service_allowed && !o.can_begin);
        assert(o.steer_us == 0 && o.esc_us == 0);
        assert(o.telemetry.state != State::Armed && o.telemetry.state != State::ArmPending);
    }
    void step(std::uint32_t t, bool nc = true, bool tx = true) {
        car.step(t, nc, tx);
        passive();
    }
    void rx(const Packet& p, std::uint32_t received, std::uint32_t now, bool tx = true) {
        car.receive(p.bytes(), received, now);
        step(now, true, tx);
    }
    void hello(std::uint32_t t) {
        assert(station.begin(t));
        station.tick(t);
        assert(decode(station_io.last, to_car).header.type == RadioType::Hello);
    }
    SessionIdentity connect(std::uint32_t t) {
        step(t);
        const auto sent = car_io.sent;
        hello(t);
        rx(station_io.last, t, t);
        assert(car_io.sent == sent + 1 && !car.linked());
        assert(decode(car_io.last, to_station).header.type == RadioType::Offer);
        station.receive(car_io.last.bytes(), t);
        assert(decode(station_io.last, to_car).header.type == RadioType::Confirm);
        rx(station_io.last, t, t);
        assert(car_io.sent == sent + 2 && car.linked() && !car.healthy());
        const auto confirm = decode(car_io.last, to_station);
        assert(confirm.header.type == RadioType::Telemetry && confirm.header.seq == 1);
        assert(confirm.header.ack_valid && confirm.header.ack_seq == 1);
        station.receive(car_io.last.bytes(), t);
        const auto obs = station.observation(t);
        assert(obs.session.valid && obs.telemetry);
        unqualified(*obs.telemetry);
        return obs.session;
    }
    void send(std::uint32_t t, Command c = {}, bool tx = true) {
        assert(station.send_command(c, t));
        rx(station_io.last, t, t, tx);
    }
};

void handshake_and_telemetry() {
    Link l;
    l.passive();
    l.hello(0);
    l.car.receive(l.station_io.last.bytes(), 0, 0); // Pas de step initial : fail closed.
    assert(!l.car.linked() && !l.car.healthy() && l.car_io.sent == 0);
    l.connect(1);
    l.send(2);
    assert(l.car.linked() && l.car.healthy() && l.car_io.sent == 2);
    unqualified(l.car.output().telemetry);
    l.step(kNominalPeriodMs, true);
    assert(l.car_io.sent == 2);
    l.step(kNominalPeriodMs + 1, true, false);
    assert(l.car_io.sent == 2);
    l.step(kNominalPeriodMs + 1);
    assert(l.car_io.sent == 3);
    const auto t = decode(l.car_io.last, to_station);
    assert(t.header.seq == 2 && t.header.ack_valid && t.header.ack_seq == 2);
    l.station.receive(l.car_io.last.bytes(), kNominalPeriodMs + 1);
    const auto obs = l.station.observation(kNominalPeriodMs + 1);
    assert(obs.ack_health.last_progress_ms == kNominalPeriodMs + 1 && obs.telemetry);
    unqualified(*obs.telemetry);
}

void rejects_and_expiry(std::uint32_t start) {
    Link l;
    const auto id = l.connect(start);
    RadioFrame f{{RadioType::Command, id.station_nonce, id.car_epoch, 2, 1, true}, Command{}};
    auto bad = encode(f);
    bad.data[bad.size - 1] ^= 0x80;
    assert(codec.decode_radio(bad.bytes(), to_car).error == Reject::Crc);
    l.rx(bad, start + 1, start + 1);
    assert(l.car.linked() && !l.car.healthy());
    bad = encode(f);
    bad.data[kRadioHeaderBytes + 2] = 201; // Accélérateur hors domaine, CRC valide.
    const auto crc = rc::wire::crc16({bad.data.data(), bad.size - 2});
    bad.data[bad.size - 2] = static_cast<std::uint8_t>(crc);
    bad.data[bad.size - 1] = static_cast<std::uint8_t>(crc >> 8);
    assert(codec.decode_radio(bad.bytes(), to_car).error == Reject::Value);
    l.rx(bad, start + 2, start + 2);
    f.header.ack_seq = 999;
    l.rx(encode(f), start + 3, start + 3);
    assert(l.car.linked() && !l.car.healthy());

    // La fraîcheur part de l'horodatage callback, pas de l'instant de traitement.
    const auto received = start + 5;
    assert(l.station.send_command({}, received));
    const auto previous = l.station_io.last;
    l.rx(previous, received, start + 7);
    assert(l.car.healthy());
    l.rx(previous, start + 50, start + 50);
    const auto expiry = received + kCommandTimeoutMs;
    l.step(expiry - 1);
    assert(l.car.linked() && l.car.healthy());
    f.header.seq = 3;
    f.header.ack_seq = decode(l.car_io.last, to_station).header.seq;
    l.rx(encode(f), expiry, expiry); // ACK valide, mais l'échéance prime sur la RX.
    assert(!l.car.linked() && !l.car.healthy() && l.car.output().invalidate);
    const auto next = l.connect(expiry + 1);
    assert(next.station_nonce != id.station_nonce && next.car_epoch != id.car_epoch);
    l.rx(previous, expiry + 2, expiry + 2);
    assert(l.car.linked() && !l.car.healthy());
    l.send(expiry + 3);
    assert(l.car.healthy());
}

void ack_progress() {
    Link l;
    l.connect(0);
    l.send(11);
    l.send(kCommandTimeoutMs - 1); // Même ACK (seq 1), encore admissible.
    assert(l.car.healthy());
    l.step(11 + kCommandTimeoutMs - 1);
    assert(l.car.healthy());
    l.step(11 + kCommandTimeoutMs);
    assert(l.car.linked() && !l.car.healthy());
    l.station.receive(l.car_io.last.bytes(), 11 + kCommandTimeoutMs);
    l.send(12 + kCommandTimeoutMs);
    assert(l.car.healthy());
}

void stops_and_refusals() {
    Link l;
    const auto first = l.connect(10);
    l.send(11);
    l.step(12, false);
    assert(!l.car.linked() && !l.car.healthy() && l.car.output().invalidate);
    assert(fault(l.car.output().telemetry, Fault::StopNc));
    l.hello(13);
    const auto sent = l.car_io.sent;
    l.car.receive(l.station_io.last.bytes(), 13, 13);
    l.step(13, false);
    assert(l.car_io.sent == sent && !l.car.linked());
    const auto second = l.connect(14);
    assert(second.car_epoch != first.car_epoch);
    l.send(15);
    // STOP reste prioritaire sans ACK, même avec un bit RUN.
    const RadioFrame stop{{RadioType::Command, second.station_nonce, second.car_epoch, 3, 0, false},
                          Command{0, 0, 0, kCommandStop | kCommandRun}};
    l.rx(encode(stop), 16, 16);
    assert(!l.car.linked() && !l.car.healthy() && l.car.output().invalidate);
    assert(fault(l.car.output().telemetry, Fault::StopGt));
    std::uint32_t t = 20;
    for (const auto flag : {kCommandArm, kCommandRun, kCommandDisarm}) {
        l.connect(t++);
        l.send(t++);
        l.send(t++, {0, 0, 0, flag});
        assert(!l.car.linked() && !l.car.healthy() && l.car.output().invalidate);
    }
    l.connect(t++);
    l.send(t++);
    l.car.invalidate();
    assert(!l.car.linked() && !l.car.healthy());
    l.passive();
    l.connect(t++);
    l.send(t++);
    l.car_io.ready = false;
    l.step(t);
    assert(!l.car.linked() && !l.car.healthy());
}

void service_and_tx_failure() {
    Link l;
    l.connect(0);
    assert(l.station.send_service({12, 1, ImuAction::Begin, 1}, 1));
    l.rx(l.station_io.last, 1, 1);
    l.step(kNominalPeriodMs);
    assert(l.car_io.sent == 2 && l.car.linked() && !l.car.healthy());
    l.send(kNominalPeriodMs + 1, {}, false);
    assert(l.car.healthy());
    l.car_io.fail = true;
    l.step(2 * kNominalPeriodMs - 1);
    assert(l.car.healthy());
    l.step(2 * kNominalPeriodMs);
    assert(!l.car.linked() && !l.car.healthy() && l.car.output().invalidate);
}
} // namespace

int main() {
    handshake_and_telemetry();
    rejects_and_expiry(100);
    rejects_and_expiry(std::numeric_limits<std::uint32_t>::max() - 3);
    ack_progress();
    stops_and_refusals();
    service_and_tx_failure();
    std::puts("controller: OK");
}
