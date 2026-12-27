#pragma once
#include "radio/session.hpp"
#include "safety/safety.hpp"
#include "settings/codecs.hpp"

namespace rc::car {
using namespace contracts;
struct Frame {
    std::uint32_t now_ms{};
    radio::Observation link{};
    std::optional<Command> command{};
    bool stop{}, disarm{}, nc_clear{}, pwm_healthy{}, imu_healthy{}, service{}, initialized{};
    std::uint32_t fault{};
};
struct Output {
    Telemetry telemetry{};
    bool invalidate{}, run{}, pwm{};
    std::uint16_t steer_us{}, esc_us{};
    bool service_allowed{}, center_allowed{}, can_begin{};
};

inline bool valid_vehicle(const VehicleCalibrationV1& v) {
    CalibrationContext context{};
    context.current_identity = v.hardware;
    context.identity_attested = v.hardware.bytes != Fingerprint{}.bytes;
    return v.brake_mode == BrakeMode::NeutralOnly &&
        settings::validate({CalibrationKind::Vehicle, 1, v}, context) == Reject::None;
}

inline std::uint16_t interpolate(std::uint16_t zero, std::uint16_t endpoint, int value) {
    return static_cast<std::uint16_t>(zero + (int(endpoint) - int(zero)) * value / 1000);
}
inline bool is_zero(const Command& c) {
    return !c.steering && !c.accelerator && !c.brake && !c.flags;
}

class Control {
public:
    explicit Control(VehicleCalibrationV1 vehicle = {}) :
        vehicle_(vehicle), qualified_(valid_vehicle(vehicle)) {}

    Output step(const Frame& in) {
        safety::CarInput i{};
        i.now_ms = in.now_ms;
        i.initialized = in.initialized;
        i.local_fault = in.fault | (in.stop ? safety::bit(Fault::StopGt) : 0u);
        i.pwm_healthy = in.pwm_healthy;
        // The calibration worker withdraws its attitude estimate during a
        // measurement. Don't destroy the repair session on this expected
        // transition. The service interlock prevents ARM, and telemetry below
        // still reports the actual loss of valid IMU measurements.
        const bool measuring = in.service && state_.core.state != State::Armed;
        if (!measuring) normal_imu_health_ = in.imu_healthy;
        i.imu_healthy = normal_imu_health_;
        i.nc_clear = in.nc_clear;
        i.config_valid = qualified_;
        i.local_cap_pct = qualified_ ? vehicle_.local_cap_pct : 0;
        i.service_inhibited = in.service;
        // A confirmed handshake is not yet a COMMAND stream.
        if (in.link.command_health.valid) {
            i.session = in.link.session;
            i.command_health = in.link.command_health;
            i.received_ms = i.command_health.last_valid_ms;
            i.command_received = i.command_accepted = in.command.has_value();
            i.command = in.command.value_or(Command{});
        }
        // Session consumes DISARM and revokes its tuple before returning.
        // Only the old, still-fresh tuple can close as an orderly disarm.
        if (in.disarm && !in.stop) {
            i.session = state_.session;
            i.command_health = state_.previous_command;
            i.received_ms = in.now_ms;
            i.command_received = i.command_accepted = true;
            i.command = {0, 0, 0, kCommandDisarm};
        }
        const auto result = safety::car_step(state_, i);
        Output out{};
        auto& t = out.telemetry;
        t.state = result.safety.state;
        t.fault_mask = result.safety.fault_mask;
        if (measuring && !in.imu_healthy) {
            t.fault_mask |= safety::bit(Fault::ImuInvalid);
            t.state = State::Failsafe;
        }
        t.firmware_version = 0x00010000u;
        out.invalidate = result.invalidate_session;
        out.run = result.safety.run_allowed;
        out.pwm = !result.inhibit_pwm && t.state == State::Armed && !in.service;
        out.center_allowed = result.bounded_center && !in.service;
        if (qualified_) {
            t.local_accel_cap_pct = vehicle_.local_cap_pct;
            t.validity |= 1u << 6;
        }
        if (out.pwm) {
            const int x = result.command.steering_permille; // radio + left
            out.steer_us = interpolate(vehicle_.servo_center_us,
                x < 0 ? vehicle_.servo_right_us : vehicle_.servo_left_us, x < 0 ? -x : x);
            out.esc_us = interpolate(vehicle_.esc_neutral_us, vehicle_.esc_forward_limit_us,
                result.command.brake_permille ? 0 : result.command.accelerator_permille);
        }
        if (!safety::same_session(service_session_, i.session) || !i.command_health.valid) {
            service_session_ = i.session;
            neutral_ = false;
        }
        if (i.command_received) {
            if (!neutral_) neutral_since_ = in.now_ms;
            neutral_ = is_zero(i.command);
            if (in.service && !neutral_) out.invalidate = true;
        }
        constexpr auto optional_faults = safety::bit(Fault::ConfigInvalid) | safety::bit(Fault::ImuInvalid);
        out.service_allowed = in.initialized && !out.invalidate && !in.stop && !in.disarm &&
            (t.state == State::Disarmed || t.state == State::Failsafe) &&
            !(t.fault_mask & ~optional_faults) && safety::token_session_valid(i.session) &&
            !safety::same_session(state_.rejected_session, i.session) &&
            safety::fresh(i.command_health, in.now_ms, radio::kCommandTimeoutMs) &&
            neutral_ && safety::fresh(in.link.ack_health, in.now_ms, radio::kCommandTimeoutMs, true);
        out.can_begin = out.service_allowed && elapsed_ms(in.now_ms, neutral_since_) >= 500;
        return out;
    }
private:
    VehicleCalibrationV1 vehicle_;
    bool qualified_, normal_imu_health_{}, neutral_{};
    std::uint32_t neutral_since_{};
    SessionIdentity service_session_{};
    safety::CarState state_{};
};
}
