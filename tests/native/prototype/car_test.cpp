#include "proto_pwm.hpp"
#include "proto_vehicle_store.hpp"
#include <cassert>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace rc;
using namespace rc::car;
namespace {
struct FakeStore final : settings::BlobIo {
    std::map<std::string, std::vector<std::uint8_t>> values;
    unsigned writes{};
    bool fail_read{}, fail_commit{};
    settings::IoRead read(const char* key, MutableBytes dst) override {
        if (fail_read) return {settings::IoStatus::Error, 0};
        const auto it = values.find(key);
        if (it == values.end()) return {settings::IoStatus::Absent, 0};
        const auto& b = it->second;
        if (b.size() > dst.size) return {settings::IoStatus::Error, 0};
        std::copy(b.begin(), b.end(), dst.data);
        return {settings::IoStatus::Ok, b.size()};
    }
    bool write(const char* key, Bytes b) override {
        ++writes;
        values[key] = std::vector<std::uint8_t>(b.data, b.data + b.size);
        return true;
    }
    bool commit() override { return !fail_commit; }
};
// Synthetic, intentionally asymmetric lab values. Never a real board profile.
VehicleCalibrationV1 fixture() {
    VehicleCalibrationV1 v{};
    v.hardware.bytes[0] = 4;
    v.servo_center_us = 1400;
    v.servo_left_us = 1750;
    v.servo_right_us = 1000;
    v.esc_neutral_us = 1470;
    v.esc_forward_limit_us = 970;
    v.local_cap_pct = 9;
    v.pwm_hz = 50;
    return v;
}

void persistence() {
    auto v = fixture();
    FakeStore flash{};
    CalibrationContext context{};
    context.current_identity = v.hardware;
    assert(!valid_vehicle(sync_vehicle(flash, context, v, 1)));
    context.identity_attested = true;
    assert(valid_vehicle(sync_vehicle(flash, context, v, 1)));
    assert(valid_vehicle(sync_vehicle(flash, context, v, 1)));
    assert(flash.writes == 1);
    ++v.servo_left_us;
    assert(!valid_vehicle(sync_vehicle(flash, context, v, 1)));
    assert(valid_vehicle(sync_vehicle(flash, context, v, 2)));
    assert(!valid_vehicle(sync_vehicle(flash, context, v, 1)));
    assert(flash.writes == 2);
    flash.fail_read = true;
    assert(!valid_vehicle(sync_vehicle(flash, context, v, 3)));
    flash.fail_read = false;
    flash.fail_commit = true;
    assert(!valid_vehicle(sync_vehicle(flash, context, v, 3)));
    flash.fail_commit = false;
    flash.values["vehicle_invalid"] = {1};
    assert(!valid_vehicle(sync_vehicle(flash, context, v, 4)));
}

Frame frame(std::uint32_t t, Command c = {}) {
    Frame f{};
    f.now_ms = t;
    f.link.session = {true, 11, 99};
    f.link.command_health = f.link.ack_health = {true, true, t, t};
    f.command = c;
    f.nc_clear = f.pwm_healthy = f.imu_healthy = f.initialized = true;
    return f;
}

void prepare(Control& control, std::uint32_t t = 0) {
    for (unsigned i = 0; i <= 500; i += 20) {
        const auto out = control.step(frame(t+i));
        assert(out.telemetry.state == State::Disarmed && !out.pwm && !out.run);
        assert(out.can_begin == (i == 500));
    }
}
void arm(Control& c, std::uint32_t t = 0) {
    prepare(c,t);
    auto a = c.step(frame(t+520, {0, 0, 0, kCommandArm}));
    assert(a.telemetry.state == State::Armed && a.pwm && !a.run &&
           a.steer_us == 1400 && a.esc_us == 1470);
}
void service() {
    Control empty;
    Output out{};
    for (unsigned t = 0; t <= 520; t += 20) {
        Frame f = frame(t);
        f.imu_healthy = false;
        out = empty.step(f);
        assert(!out.run && !out.pwm && out.telemetry.state == State::Failsafe);
        assert(out.telemetry.validity == 0);
        if (!t) assert(out.invalidate);
    }
    assert(!out.service_allowed); // rejected tuple cannot authorize a calibration
    for (unsigned t = 540; t <= 1040; t += 20) {
        Frame f = frame(t);
        f.link.session.car_epoch = 100;
        f.imu_healthy = false;
        out = empty.step(f);
        assert(!out.run && !out.pwm);
    }
    assert(out.can_begin && out.service_allowed);

    // Saving a good IMU cannot clear the retained fault while a PWM
    // qualification is still absent. The IMU validity bit is independent.
    for (unsigned t = 1060; t <= 1640; t += 20) {
        Frame f = frame(t);
        f.link.session.car_epoch = 101;
        out = empty.step(f);
        assert(!out.run && !out.pwm && out.telemetry.state == State::Failsafe);
        assert(out.telemetry.fault_mask == (safety::bit(Fault::ImuInvalid) |
                                            safety::bit(Fault::ConfigInvalid)));
    }
    assert(out.can_begin && out.service_allowed);

    for (int event = 0; event < 2; ++event) {
        Control locked;
        Frame first = frame(0);
        first.nc_clear = event != 0;
        first.stop = event == 1;
        first.imu_healthy = false;
        auto fault = locked.step(first);
        assert(fault.invalidate && !fault.service_allowed);
        for (unsigned t = 20; t < 900; t += 20) {
            Frame f = frame(t);
            f.link.session.car_epoch = 102;
            f.imu_healthy = false;
            fault = locked.step(f);
            assert(!fault.service_allowed && !fault.can_begin && !fault.pwm);
            assert(fault.telemetry.fault_mask & safety::bit(event ? Fault::StopGt : Fault::StopNc));
        }
    }

    Control valid(fixture());
    prepare(valid);
    auto f = frame(520);
    f.service = true;
    f.imu_healthy = false; // BEGIN retires the normal attitude estimate
    out = valid.step(f);
    assert(out.service_allowed && !out.invalidate && !out.pwm && !out.run);
    assert(out.telemetry.state == State::Failsafe &&
           out.telemetry.fault_mask == safety::bit(Fault::ImuInvalid));
    f.command = Command{0, 0, 0, kCommandArm};
    out = valid.step(f);
    assert(out.invalidate && !out.pwm && !out.run && !out.service_allowed);
}

void movement() {
    auto v = fixture();
    assert(valid_vehicle(v));
    v.brake_mode = BrakeMode::QualifiedNoReverse;
    assert(!valid_vehicle(v));
    v = fixture();
    v.hardware = {};
    assert(!valid_vehicle(v));
    v = fixture();
    v.local_cap_pct = 21;
    assert(!valid_vehicle(v));

    Control c(fixture());
    arm(c);
    auto l = c.step(frame(540, {1000, 200, 0, kCommandRun}));
    assert(l.run && l.pwm && l.steer_us == 1750 && l.esc_us == 1425);
    assert(l.telemetry.local_accel_cap_pct == 9 && l.telemetry.validity == 64);
    auto r = c.step(frame(560, {-500, 60, 0, kCommandRun}));
    assert(r.run && r.steer_us == 1200 && r.esc_us == 1440);
    auto b = c.step(frame(580, {-1000, 200, 1, kCommandRun}));
    assert(b.run && b.steer_us == 1000 && b.esc_us == 1470);
    auto f = frame(600);
    f.link = {};
    f.command.reset();
    f.disarm = true;
    auto d = c.step(f);
    assert(d.invalidate && !d.run && !d.pwm && d.center_allowed);
    assert(d.telemetry.state == State::Disarmed);
    assert(!c.step(frame(620, {1000, 200, 0, kCommandRun})).run);

    for (int i = 0; i < 6; ++i) {
        Control g(fixture());
        arm(g);
        f = frame(540, {1000, 200, 0, kCommandRun});
        assert(g.step(f).run);
        switch (i) {
            case 0: f.nc_clear = false; break;
            case 1: f.imu_healthy = false; break;
            case 2: f.link.session.car_epoch++; break;
            case 3: f.stop = true; break;
            case 4: f.pwm_healthy = false; break;
            default: f.now_ms += 120; break;
        }
        auto x = g.step(f);
        assert(x.invalidate && !x.run && !x.pwm && x.telemetry.state == State::Failsafe);
    }
    Control wrap(fixture());
    constexpr std::uint32_t origin = std::numeric_limits<std::uint32_t>::max() - 150;
    arm(wrap, origin);
    assert(wrap.step(frame(origin + 540, {1000, 100, 0, kCommandRun})).run);
}

void autonomous_stop() {
    PulseGuard guard(fixture());
    Demand on_center{5, 5, 0, 1400, 1425, true, false};
    assert(guard.apply(on_center, 5, true).emit);
    Demand stop{};
    stop.center_allowed = true;
    for (unsigned t : {25u, 45u, 65u}) {
        const auto p = guard.apply(stop, t, true);
        assert(p.emit && p.esc_us == 1470 && p.steer_us == 1400);
    }
    assert(!guard.apply(stop, 85, true).emit);
    Demand d{100, 100, 0, 1750, 1425, true, false};
    assert(!PulseGuard({}).apply(d, 100, true).emit);
    assert(!guard.apply({}, 100, true).emit);
    auto ok = guard.apply(d, 114, true);
    assert(ok.emit && ok.steer_us == 1750 && ok.esc_us == 1425 && !ok.expired);
    auto stale = guard.apply(d, 115, true);
    assert(stale.expired && stale.emit && stale.steer_us == 1736 && stale.esc_us == 1470);
    for (unsigned t = 135; t < 680; t += 20) {
        d.published_ms = d.received_ms = t;
        auto p = guard.apply(d, t, true);
        assert(p.expired && (!p.emit || p.esc_us == 1470));
    }
    assert(!guard.apply({}, 690, true).emit);
    d.published_ms = 700;
    d.received_ms = 581;
    assert(guard.apply(d, 700, true).emit);
    assert(guard.apply(d, 701, true).expired);
    guard.apply({}, 702, true);
    d.received_ms = 700;
    assert(guard.apply(d, 703, true).emit);
    assert(guard.apply(d, 704, false).expired);
    guard.apply({}, 705, true);
    d.esc_us = 1424;
    assert(guard.apply(d, 706, true).expired);
}
}

int main() {
    persistence();
    movement();
    service();
    autonomous_stop();
}
