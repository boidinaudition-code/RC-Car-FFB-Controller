#pragma once
#include "proto_car.hpp"

namespace d1 {
// Single owner, outside the radio callback. Prime with step() before RX and
// call step() immediately after each receive(). Backend owns transport readiness
// (including handshake sends); tx_available gates only periodic telemetry.
class Controller {
public:
    explicit Controller(rc::radio::Backend& backend) : session_(rc::radio::Role::Car, backend) {
        session_.inhibit_driving(true);
    }
    Controller(const Controller&) = delete;
    Controller& operator=(const Controller&) = delete;

    void receive(rc::contracts::Bytes b, std::uint32_t received_ms, std::uint32_t now_ms) {
        now_ms_ = now_ms;
        if (nc_clear_ && !guard_failed_) session_.receive_at(b, received_ms, now_ms);
    }

    void step(std::uint32_t now_ms, bool nc_clear, bool tx_available) {
        using namespace rc::contracts;
        now_ms_ = now_ms;
        session_.tick(now_ms);
        const bool nc_opened = nc_clear_ && !nc_clear;
        nc_clear_ = nc_clear;

        rc::car::Frame in{now_ms, session_.observation(now_ms), session_.take_command(),
                          session_.take_received_stop(), session_.take_disarm()};
        const bool lost = session_.take_stop();
        // Never forward service requests or qualify absent PWM/IMU hardware.
        (void)session_.take_service();
        in.nc_clear = nc_clear;
        in.initialized = true;
        if (guard_failed_) in.fault = rc::safety::bit(Fault::InternalFault);
        output_ = control_.step(in);

        const auto state = output_.telemetry.state;
        guard_failed_ |= output_.pwm || output_.run || output_.center_allowed ||
            output_.steer_us || output_.esc_us || state == State::Armed || state == State::ArmPending;
        output_.pwm = output_.run = output_.center_allowed = false;
        output_.steer_us = output_.esc_us = 0;
        output_.service_allowed = output_.can_begin = false;
        if (guard_failed_) {
            output_.telemetry.state = State::Failsafe;
            output_.telemetry.fault_mask |= rc::safety::bit(Fault::InternalFault);
        }
        if (output_.invalidate || nc_opened || guard_failed_) invalidate();
        output_.invalidate |= lost || in.stop || in.disarm;
        session_.set_outputs_safe(nc_clear && !guard_failed_);
        session_.set_local_telemetry(output_.telemetry);

        if (output_.invalidate || !in.link.session.valid || !in.link.command_health.valid) {
            last_telemetry_ms_ = now_ms;
        } else if (tx_available && elapsed_ms(now_ms, last_telemetry_ms_) >= rc::radio::kNominalPeriodMs) {
            if (!session_.send_telemetry(now_ms)) invalidate();
            last_telemetry_ms_ = now_ms;
        }
    }

    void invalidate() {
        session_.invalidate();
        output_.invalidate = true;
    }
    bool linked() const { return session_.observation(now_ms_).session.valid; }
    bool healthy() const {
        const auto link = session_.observation(now_ms_);
        return link.session.valid &&
            rc::safety::fresh(link.command_health, now_ms_, rc::radio::kCommandTimeoutMs) &&
            rc::safety::fresh(link.ack_health, now_ms_, rc::radio::kCommandTimeoutMs, true);
    }
    const rc::car::Output& output() const { return output_; }

private:
    rc::radio::Session session_;
    rc::car::Control control_{}; // Default vehicle record is unqualified.
    rc::car::Output output_{};
    std::uint32_t now_ms_{}, last_telemetry_ms_{};
    bool nc_clear_{}, guard_failed_{};
};
} // namespace d1
