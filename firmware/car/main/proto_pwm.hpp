#pragma once
#include "proto_car.hpp"

namespace rc::car {
// The radio task refreshes this mailbox. The output task never replays an old
// command, even if the radio task is wedged or a button opens between frames.
struct Demand {
    std::uint32_t published_ms{}, received_ms{}, nc_edges{};
    std::uint16_t steer_us{}, esc_us{};
    bool armed{}, center_allowed{};
};
struct Pulses {
    std::uint16_t steer_us{}, esc_us{};
    bool emit{}, expired{};
};
class PulseGuard {
    VehicleCalibrationV1 v_;
    bool valid_{}, engaged_{}, expired_{};
    int previous_{};
public:
    explicit PulseGuard(VehicleCalibrationV1 v) :
        v_(v), valid_(valid_vehicle(v)), previous_(v.servo_center_us) {}
    Pulses apply(Demand d, std::uint32_t now, bool nc_clear) {
        if (!valid_) return {};
        if (!d.armed) expired_ = false;
        if (d.armed && (!nc_clear || elapsed_ms(now, d.published_ms) >= 15 ||
                        elapsed_ms(now, d.received_ms) >= radio::kCommandTimeoutMs)) {
            expired_ = true;
        }
        if (d.armed && !expired_) {
            const auto max_esc = interpolate(v_.esc_neutral_us, v_.esc_forward_limit_us,
                                             v_.local_cap_pct * 10);
            if (d.steer_us < std::min(v_.servo_left_us, v_.servo_right_us) ||
                d.steer_us > std::max(v_.servo_left_us, v_.servo_right_us) ||
                d.esc_us < std::min(v_.esc_neutral_us, max_esc) ||
                d.esc_us > std::max(v_.esc_neutral_us, max_esc)) {
                expired_ = true;
            } else {
                engaged_ = true;
                previous_ = d.steer_us;
                return {d.steer_us, d.esc_us, true, false};
            }
        }
        if (!d.armed && !d.center_allowed) engaged_ = false;
        if (!engaged_) return {0, 0, false, expired_};
        // Only a previously armed session can issue a neutralization train.
        // Reduce the last steering offset by at most 4% of that side per frame.
        const int center = v_.servo_center_us;
        const int end = previous_ > center ? std::max(v_.servo_left_us, v_.servo_right_us)
                                           : std::min(v_.servo_left_us, v_.servo_right_us);
        const int span = end > center ? end - center : center - end;
        const int limit = (span + 24) / 25;
        previous_ += std::clamp(center - previous_, -limit, limit);
        if (previous_ == center) engaged_ = false;
        return {static_cast<std::uint16_t>(previous_), v_.esc_neutral_us, true, expired_};
    }
};

struct Feedback {
    Pulses sent{};
    bool healthy{}, nc_clear{};
    std::uint32_t nc_edges{};
};
bool pins_safe();
bool pwm_start(const VehicleCalibrationV1& v);
Feedback pwm_feedback();
void pwm_publish(const Demand& d);
}
