#include <steering.hpp>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>
#include <vector>

#if !defined(__linux__) || defined(ARDUINO) || defined(ESP_PLATFORM) || defined(NDEBUG)
#error Native oracle only; assertions must remain enabled
#endif
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

namespace {
using namespace rc;
using namespace contracts;
using namespace pilot;
using Frame = std::vector<std::uint8_t>;
Bytes bytes(const Frame& f) { return {f.data(), f.size()}; }

struct Backend final : radio::Backend {
    explicit Backend(std::uint64_t seed) : nonce(seed) {}
    bool encrypted_peer_ready() const override { return online; }
    bool fresh_nonce(std::uint64_t& n) override { n = ++nonce; return true; }
    bool try_send(Bytes b) override {
        CHECK(out.empty());
        out.assign(b.data, b.data + b.size);
        return true;
    }
    Frame take() { return std::exchange(out, {}); }
    std::uint64_t nonce;
    bool online{true};
    Frame out;
};

struct Record {
    CalibrationContext context{};
    Frame encoded;
    explicit Record(bool inverted = false, std::uint32_t rev = 1) {
        const Fingerprint id{{42}};
        context.current_identity = id;
        context.identity_attested = true;
        const VehicleCalibrationV1 cal{id, std::uint16_t(inverted ? 1881 : 1111), 1479,
            std::uint16_t(inverted ? 1111 : 1881), 1507, 1799, 0xffff, BrakeMode::NeutralOnly, 0, 50};
        encoded.resize(128);
        const auto n = settings::CalibrationV1{}.encode_calibration({CalibrationKind::Vehicle, rev, cal}, context,
            {encoded.data(), encoded.size()});
        CHECK(n.value);
        encoded.resize(*n.value);
    }
};

struct Rig {
    Record record;
    Authority authority;
    Backend station_port{800}, car_port{1200};
    radio::Session station{radio::Role::Station, station_port}, vehicle{radio::Role::Car, car_port};
    safety::CarState car_state{};
    safety::CarOutput verdict{};
    Inputs in{};
    std::uint32_t arm_ms{};
    unsigned invocations{};

    explicit Rig(bool inverted = false, std::uint32_t start = 1000, bool arm = true) :
        record(inverted), authority(bytes(record.encoded), record.context, {bytes(record.encoded), true}),
        in{start, 7, true, true, false, false, true, true, true, true}, arm_ms(start + 520) {
        tick();
        CHECK(verdict.safety.state == State::Disarmed);
        connect(start);
        CHECK(!authority.publish(vehicle, verdict, in));
        if (!arm) return;
        arm_after_neutral(start);
    }
    void connect(std::uint32_t start) {
        telemetry();
        CHECK(station.begin(start));
        station.tick(start);
        vehicle.receive(bytes(station_port.take()), start);
        station.receive(bytes(car_port.take()), start);
        vehicle.receive(bytes(station_port.take()), start);
        station.receive(bytes(car_port.take()), start);
        CHECK(vehicle.observation(start).session.valid);
    }
    void arm_after_neutral(std::uint32_t start) {
        arm_ms = start + 520;
        for (unsigned offset = 1; offset <= 501; offset += 20) {
            send({}, start + offset);
            reply();
        }
        send({0, 0, 0, kCommandArm}, arm_ms);
        CHECK(verdict.awaiting_run && !verdict.command.run_allowed);
        CHECK(!authority.publish(vehicle, verdict, in));
        reply();
    }
    safety::CarInput facts() const {
        const auto l = vehicle.observation(in.now_ms);
        safety::CarInput out{};
        out.now_ms = in.now_ms;
        out.initialized = in.initialized;
        out.nc_clear = in.nc_closed;
        out.imu_healthy = in.imu_healthy;
        out.pwm_healthy = in.lane_healthy;
        out.config_valid = in.configuration_healthy;
        if (l.command_health.valid) { out.session = l.session; out.command_health = l.command_health; }
        return out;
    }
    void tick() { verdict = safety::car_step(car_state, facts()); }
    void telemetry() {
        Telemetry t{};
        t.state = verdict.safety.state;
        vehicle.set_local_telemetry(t);
        vehicle.set_outputs_safe(t.state == State::Disarmed || t.state == State::Failsafe);
    }
    void reply() {
        telemetry();
        CHECK(vehicle.send_telemetry(in.now_ms));
        station.receive(bytes(car_port.take()), in.now_ms);
    }
    Frame wire(Command c, std::uint32_t rx) {
        CHECK(station.send_command(c, rx));
        return station_port.take();
    }
    bool receive(const Frame& f, std::uint32_t rx, std::uint32_t decision, bool mismatch = false) {
        in.now_ms = decision;
        const auto c = authority.receive(vehicle, bytes(f), rx, in);
        if (c) {
            auto input = facts();
            if (mismatch) ++input.session.car_epoch;
            verdict = authority.decide(vehicle, car_state, input, in);
        }
        return c.has_value();
    }
    Frame send(Command c, std::uint32_t rx) {
        auto f = wire(c, rx);
        CHECK(receive(f, rx, rx));
        return f;
    }
    std::optional<Delivery> publish() { return authority.publish(vehicle, verdict, in); }
    std::optional<Delivery> feedback() { return authority.feedback(vehicle, verdict, in); }
    Apply apply(bool accepts = true, bool edge_during_sink = false) {
        return authority.apply(vehicle, verdict, [&] { return in; }, [&](const Delivery&) {
            ++invocations;
            if (edge_during_sink) { ++in.nc_generation; in.edge_pending = true; }
            return accepts;
        });
    }
    void run(int x = 0) { send({static_cast<std::int16_t>(x), 175, 300, kCommandRun}, arm_ms + 1); }
};

void nominal() {
    for (const bool inverted : {false, true}) {
        Rig r(inverted);
        for (const auto& test : std::array<std::array<int, 3>, 5>{{
            {{1000, 1111, 1881}}, {{500, 1295, 1680}}, {{0, 1479, 1479}},
            {{-500, 1680, 1295}}, {{-1000, 1881, 1111}}}}) {
            const auto time = r.in.now_ms + 1;
            r.send({static_cast<std::int16_t>(test[0]), 175, 300, kCommandRun}, time);
            CHECK(r.verdict.command.run_allowed);
            const auto q = r.publish();
            CHECK(q.has_value()); // RED : le RUN réel est admis, mais l'autorité passive ne livre rien.
            CHECK(q->width_us == test[inverted ? 2 : 1] && q->run.steering == test[0]);
            CHECK(q->run.seq == r.vehicle.status(time).rx_seq && q->run.rx_ms == time &&
                  q->published_ms == time && q->run.decision_ms == time && q->run.nc_generation == 7);
            CHECK(!r.feedback());
            CHECK(!r.publish()); // pas de rajeunissement, même sur le propriétaire vivant.
            CHECK(r.apply() == Apply::Delivered && r.feedback()->width_us == q->width_us);
            CHECK(r.apply() == Apply::Idle);
            r.reply();
        }
        CHECK(r.invocations == 5);
    }
    std::puts("PASS direction asymétrique/inversée, feedback et consommation unique");
}

void qualification() {
    const Record r, other(true), rev(false, 2);
    CHECK(Authority(bytes(r.encoded), r.context, {bytes(r.encoded), true}).calibrated());
    CHECK(!Authority(bytes(r.encoded), r.context, {}).calibrated());
    CHECK(!Authority(bytes(r.encoded), r.context, {bytes(r.encoded), false}).calibrated());
    CHECK(!Authority(bytes(r.encoded), r.context, {bytes(other.encoded), true}).calibrated());
    CHECK(!Authority(bytes(r.encoded), r.context, {bytes(rev.encoded), true}).calibrated());
    auto wrong = r.context;
    ++wrong.current_identity.bytes[0];
    CHECK(!Authority(bytes(r.encoded), wrong, {bytes(r.encoded), true}).calibrated());
    auto corrupt = r.encoded;
    corrupt[51] ^= 1;
    CHECK(!Authority(bytes(corrupt), r.context, {bytes(corrupt), true}).calibrated());
    // CRC réparé mais champs ESC obligatoires invalides : le vrai validateur doit refuser.
    corrupt[50] = corrupt[51] = 0;
    const auto crc = settings::crc16({corrupt.data(), corrupt.size() - 2});
    corrupt[corrupt.size() - 2] = static_cast<std::uint8_t>(crc);
    corrupt.back() = static_cast<std::uint8_t>(crc >> 8);
    CHECK(!Authority(bytes(corrupt), r.context, {bytes(corrupt), true}).calibrated());
    std::puts("PASS qualification indépendante liée au kind3 complet, CRC, identité et révision");
}

void thresholds() {
    for (const auto start : {1000u, std::numeric_limits<std::uint32_t>::max() - 525u}) {
        for (unsigned rx_age : {119u, 120u}) {
            Rig r(false, start);
            r.run(100);
            const auto rx = r.in.now_ms;
            r.in.now_ms = rx + rx_age - 14;
            CHECK(r.publish()->run.rx_ms == rx);
            r.in.now_ms = rx + rx_age;
            CHECK(r.apply() == (rx_age == 119 ? Apply::Delivered : Apply::Veto));
            CHECK(r.invocations == (rx_age == 119 ? 1u : 0u));
            r.in.now_ms = rx + 120;
            CHECK(!r.feedback());
        }
        for (unsigned age : {14u, 15u}) {
            Rig r(false, start);
            r.run();
            CHECK(r.publish());
            r.in.now_ms += age;
            CHECK(r.apply() == (age == 14 ? Apply::Delivered : Apply::Veto));
            CHECK(r.invocations == (age == 14 ? 1u : 0u));
        }
    }
    // Perte du flux COMMAND : Session expire avant d'admettre le paquet suivant.
    Rig r;
    r.run();
    CHECK(r.publish());
    const auto first = r.in.now_ms;
    const auto next = r.wire({0, 0, 0, kCommandRun}, first + 1);
    CHECK(!r.receive(next, first + 1, first + 120));
    CHECK(!r.vehicle.observation(first + 120).session.valid);
    CHECK(r.apply() == Apply::Veto && r.invocations == 0);
    std::puts("PASS 119/120 RX, 14/15 publication, wrap et perte radio");
}

void refusals() {
    Rig prearm(false, 1000, false);
    prearm.send({0, 0, 0, kCommandRun}, prearm.in.now_ms + 1);
    CHECK(!prearm.verdict.command.run_allowed && !prearm.publish());
    Rig mismatch;
    auto first = mismatch.arm_ms + 1;
    CHECK(mismatch.receive(mismatch.wire({0, 0, 0, kCommandRun}, first), first, first, true));
    CHECK(!mismatch.publish());
    // Rejeu et CRC faux n'écrasent ni la séquence, ni l'âge, ni la commande admise.
    Rig replay;
    const auto rx = replay.arm_ms + 1;
    const auto packet = replay.send({765, 0, 0, kCommandRun}, rx);
    CHECK(replay.publish());
    CHECK(!replay.receive(packet, rx + 1, rx + 1));
    auto bad = packet;
    bad.back() ^= 1;
    CHECK(!replay.receive(bad, rx + 2, rx + 2));
    CHECK(!replay.publish());
    CHECK(replay.authority.pending()->run.rx_ms == rx);
    replay.in.now_ms = rx + 15;
    CHECK(replay.apply() == Apply::Veto && replay.invocations == 0);
    for (const auto flag : {kCommandStop, kCommandDisarm}) {
        Rig r;
        r.run();
        CHECK(r.publish());
        const auto time = r.in.now_ms + 1;
        CHECK(!r.receive(r.wire({0, 0, 0, flag}, time), time, time));
        CHECK(!r.vehicle.observation(time).session.valid && r.apply() == Apply::Veto);
        CHECK(!r.feedback() && r.invocations == 0);
    }
    std::puts("PASS avant ARM/RUN, tuple incohérent, rejeu, CRC, STOP et DISARM");
}

void vetoes() {
    for (unsigned i = 0; i != 8; ++i) {
        Rig r;
        r.run();
        CHECK(r.publish());
        const auto fine = r.in;
        switch (i) {
        case 0: r.in.nc_low = false; break;
        case 1: ++r.in.nc_generation; break;
        case 2: r.in.edge_pending = true; break;
        case 3: r.in.overflow = true; break;
        case 4: r.in.imu_healthy = false; break;
        case 5: r.in.lane_healthy = false; break;
        case 6: r.in.configuration_healthy = false; break;
        case 7: r.in.initialized = false; break;
        }
        CHECK(r.apply() == Apply::Veto && r.invocations == 0);
        r.in = fine;
        CHECK(!r.publish() && !r.feedback() && r.apply() == Apply::Idle);
        CHECK(!r.authority.monitor(r.vehicle, r.verdict, r.in));
        r.reply();
        r.send({0, 0, 0, kCommandRun}, r.in.now_ms + 1);
        CHECK(!r.publish()); // même un RUN ultérieur ne rétablit pas ce tuple.
    }
    for (const bool accepts : {false, true}) {
        Rig r;
        r.run();
        CHECK(r.publish());
        CHECK(r.apply(accepts, accepts) == (accepts ? Apply::Veto : Apply::Refused));
        CHECK(r.invocations == 1 && !r.feedback());
        CHECK(r.apply() == Apply::Idle);
    }
    Rig r;
    r.run();
    CHECK(r.publish() && r.apply() == Apply::Delivered && r.feedback());
    r.in.edge_pending = true;
    CHECK(!r.feedback());
    r.in.edge_pending = false;
    CHECK(!r.feedback());
    std::puts("PASS veto NC/overflow/santé, refus sink, défaut pendant sink et révocation feedback");
}

void epoch_and_sequence() {
    Rig r;
    r.run();
    const auto old = r.publish();
    CHECK(old);
    ++r.in.now_ms;
    r.vehicle.invalidate();
    CHECK(r.vehicle.take_stop());
    r.tick();
    CHECK(r.verdict.safety.state == State::Failsafe);
    const auto start = r.in.now_ms;
    r.connect(start);
    const auto fresh = r.vehicle.observation(start).session;
    CHECK(!safety::same_session(old->run.tuple, fresh));
    CHECK(r.apply() == Apply::Veto && r.invocations == 0);
    r.arm_after_neutral(start);
    r.run();
    const auto q = r.publish();
    CHECK(q && safety::same_session(fresh, q->run.tuple) && r.apply() == Apply::Delivered);

    Rig wrap;
    auto rx = wrap.arm_ms + 1;
    const auto first = wrap.wire({418, 0, 0, kCommandRun}, rx);
    const wire::Codec codec;
    auto frame = codec.decode_radio(bytes(first), Direction::StationToCar);
    CHECK(frame.value);
    const auto packet = [&](std::uint32_t seq) {
        frame.value->header.seq = seq;
        Frame result(kMaxDecodedBytes);
        const auto n = codec.encode_radio(*frame.value, Direction::StationToCar, {result.data(), result.size()});
        CHECK(n.value);
        result.resize(*n.value);
        return result;
    };
    // Perte de séquences simulée nativement : vrais codec, filtre Session et car_step.
    for (const std::uint32_t seq : {0x80000000u, 0xffffffffu, 0u}) {
        CHECK(wrap.receive(packet(seq), rx, rx + 1));
        const auto request = wrap.publish();
        CHECK(request && request->run.seq == seq && request->run.rx_ms == rx && request->run.decision_ms == rx + 1);
        CHECK(wrap.apply() == Apply::Delivered);
        rx += 2;
    }
    CHECK(!wrap.receive(packet(0xffffffffu), rx, rx));
    CHECK(wrap.feedback()->run.seq == 0);
    CHECK(!wrap.receive(packet(1u), rx + 1, rx + 1)); // tuple épuisé selon Session.
    CHECK(!wrap.feedback());
    std::puts("PASS tuple neuf sans reprise implicite, nouvel ARM/RUN et wrap séquence réel");
}
} // namespace

int main() {
    nominal();
    qualification();
    thresholds();
    refusals();
    vetoes();
    epoch_and_sequence();
}
