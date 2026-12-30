#pragma once
#include "proto_car.hpp"
#include <algorithm>
#include <utility>

namespace rc::pilot {
using namespace contracts;
inline constexpr std::uint32_t kPublicationMs = 15;

struct Inputs {
    std::uint32_t now_ms{}, nc_generation{};
    bool nc_low{}, nc_closed{}, edge_pending{}, overflow{};
    bool initialized{}, imu_healthy{}, lane_healthy{}, configuration_healthy{};
};

struct Run {
    SessionIdentity tuple{};
    std::uint32_t seq{}, rx_ms{}, decision_ms{}, nc_generation{};
    int steering{};
};
struct Delivery {
    Run run{};
    std::uint32_t published_ms{};
    std::uint16_t width_us{};
};

enum class Inhibition { None, Nc, Overflow, Calibration, Health, NoRun, Correlation, RxAge, PublicationAge, Sink };
enum class Apply { Idle, Veto, Refused, Delivered };

// Attestation locale indépendante du décodage, liée aux octets complets relus.
struct Qualification {
    Bytes approved_record{};
    bool steering_lane_attested{};
};

// Un seul propriétaire, comme Session et CarState. L'adaptateur doit présenter
// les défauts éphémères mémorisés et sérialiser le dernier snapshot avec le
// début du sink (non bloquant, non réentrant). Aucun effet différé dans le sink.
class Authority {
public:
    Authority() = default;
    Authority(Bytes record, const CalibrationContext& context, const Qualification& q) {
        if (!q.steering_lane_attested || !record.data || !q.approved_record.data ||
            record.size != q.approved_record.size) return;
        const auto read = settings::CalibrationV1{}.decode_calibration(record, CalibrationKind::Vehicle, context);
        if (!read.value || !std::equal(record.data, record.data + record.size, q.approved_record.data)) return;
        const auto& c = std::get<VehicleCalibrationV1>(read.value->payload);
        if (car::valid_vehicle(c)) endpoints_ = Endpoints{c.servo_left_us, c.servo_center_us, c.servo_right_us};
    }
    Authority(const Authority&) = delete;
    Authority& operator=(const Authority&) = delete;

    bool calibrated() const { return endpoints_.has_value(); }
    Inhibition inhibition(const Inputs& in) const {
        const auto local = local_inhibition(in);
        if (local != Inhibition::None) return local;
        return staged_ || current_ ? Inhibition::None : last_inhibition_;
    }

    std::optional<Command> receive(radio::Session& session, Bytes datagram, std::uint32_t rx_ms, const Inputs& in) {
        // Une décision doit consommer sa boîte avant le prochain paquet.
        if (receipt_) block(Inhibition::Correlation, receipt_->run.tuple);
        const auto before = session.observation(in.now_ms);
        const auto previous_seq = session.status(in.now_ms).rx_seq;
        session.receive_at(datagram, rx_ms, in.now_ms);
        const auto command = session.take_command();
        if (!command) return {};
        const auto after = session.observation(in.now_ms);
        const Run run{after.session, session.status(in.now_ms).rx_seq, rx_ms, in.now_ms, in.nc_generation,
                      command->steering};
        if (!safety::same_session(before.session, run.tuple) || !sequence_newer(run.seq, previous_seq) ||
            !matches_health(run, after.command_health) || elapsed_ms(in.now_ms, rx_ms) >= radio::kCommandTimeoutMs) {
            block(Inhibition::Correlation, run.tuple);
            return {};
        }
        receipt_ = Receipt{&session, run, *command};
        return command;
    }

    safety::CarOutput decide(radio::Session& session, safety::CarState& state, safety::CarInput facts,
                             const Inputs& in) {
        const auto receipt = std::exchange(receipt_, std::nullopt);
        facts.command_received = facts.command_accepted = false;
        facts.command = {};
        facts.received_ms = 0;
        if (!receipt) return safety::car_step(state, facts);
        const auto& r = receipt->run;
        if (receipt->session != &session || r.decision_ms != in.now_ms || facts.now_ms != in.now_ms ||
            !safety::same_session(r.tuple, facts.session) || !matches_health(r, facts.command_health) ||
            !matches_link(session, r, in.now_ms)) {
            block(Inhibition::Correlation, r.tuple);
            return safety::car_step(state, facts);
        }
        facts.command_received = facts.command_accepted = true;
        facts.received_ms = r.rx_ms;
        facts.command = receipt->command;
        const auto before = state.core.state;
        const auto verdict = safety::car_step(state, facts);
        if (verdict.invalidate_session) {
            block(Inhibition::Correlation, r.tuple);
        } else if (facts.command.flags == kCommandRun) {
            const auto local = local_inhibition(in);
            if (local != Inhibition::None) block(local, r.tuple);
            else if (!verdict_ok(verdict, r) || before != State::Armed ||
                     !safety::same_session(state.session, r.tuple) || r.nc_generation != in.nc_generation ||
                     safety::same_session(revoked_tuple_, r.tuple) ||
                     (staged_ && !advances(r, *staged_)) || (current_ && !advances(r, current_->run))) {
                block(Inhibition::Correlation, r.tuple);
            } else if (current_ && !delivered_ && elapsed_ms(in.now_ms, current_->published_ms) >= kPublicationMs) {
                block(Inhibition::PublicationAge, r.tuple);
            } else {
                current_.reset();
                delivered_ = false;
                staged_ = r;
            }
        }
        return verdict;
    }

    // L'appelant invalide aussi Session, applique car_step et purge ses files.
    void revoke(SessionIdentity tuple = {}) { block(Inhibition::NoRun, tuple); }
    bool has_admission() const { return staged_.has_value(); }

    bool monitor(const radio::Session& session, const safety::CarOutput& verdict, const Inputs& in) {
        const auto* r = staged_ ? &*staged_ : current_ ? &current_->run : nullptr;
        if (!r) return !safety::same_session(revoked_tuple_, session.observation(in.now_ms).session);
        auto cause = local_inhibition(in);
        if (cause == Inhibition::None) {
            const auto rx_age = elapsed_ms(in.now_ms, r->rx_ms);
            if (r->nc_generation != in.nc_generation) cause = Inhibition::Nc;
            else if (rx_age >= radio::kCommandTimeoutMs || elapsed_ms(in.now_ms, r->decision_ms) > rx_age)
                cause = Inhibition::RxAge;
            else if (!matches_link(session, *r, in.now_ms) || !verdict_ok(verdict, *r)) cause = Inhibition::Correlation;
            else if (current_ && !delivered_ && elapsed_ms(in.now_ms, current_->published_ms) >= kPublicationMs)
                cause = Inhibition::PublicationAge;
        }
        if (cause == Inhibition::None) return true;
        block(cause, r->tuple);
        return false;
    }

    std::optional<Delivery> publish(const radio::Session& session, const safety::CarOutput& verdict, const Inputs& in) {
        if (!monitor(session, verdict, in) || !staged_) return {};
        const auto r = *std::exchange(staged_, std::nullopt);
        const auto c = *endpoints_; // monitor a vérifié la qualification.
        const auto x = r.steering;
        const auto width = car::interpolate(c.center, x < 0 ? c.right : c.left, x < 0 ? -x : x);
        if (width < std::min(c.left, c.right) || width > std::max(c.left, c.right)) {
            block(Inhibition::Calibration, r.tuple);
            return {};
        }
        current_ = Delivery{r, in.now_ms, width};
        return current_;
    }

    // Observation uniquement, jamais une API de livraison.
    std::optional<Delivery> pending() const { return delivered_ ? std::nullopt : current_; }

    template<class Snapshot, class Sink>
    Apply apply(const radio::Session& session, const safety::CarOutput& verdict, Snapshot&& snapshot, Sink&& sink) {
        if (!current_) return Apply::Idle;
        const auto in = snapshot();
        if (!monitor(session, verdict, in)) return Apply::Veto;
        if (delivered_) return Apply::Idle;
        const auto q = *current_;
        if (!sink(q)) { block(Inhibition::Sink, q.run.tuple); return Apply::Refused; }
        const auto after = snapshot();
        if (!monitor(session, verdict, after)) return Apply::Veto;
        delivered_ = true;
        return Apply::Delivered;
    }

    std::optional<Delivery> feedback(const radio::Session& session, const safety::CarOutput& verdict, const Inputs& in) {
        if (!monitor(session, verdict, in) || !current_ || !delivered_ ||
            elapsed_ms(in.now_ms, current_->published_ms) >= kPublicationMs) return {};
        return current_;
    }

private:
    struct Endpoints { std::uint16_t left, center, right; };
    struct Receipt { const radio::Session* session; Run run; Command command; };
    std::optional<Endpoints> endpoints_{};
    std::optional<Receipt> receipt_{};
    std::optional<Run> staged_{};
    std::optional<Delivery> current_{};
    SessionIdentity revoked_tuple_{};
    bool delivered_{};
    Inhibition last_inhibition_{Inhibition::NoRun};

    void block(Inhibition why, SessionIdentity tuple) {
        if (!safety::token_session_valid(tuple)) {
            if (staged_) tuple = staged_->tuple;
            else if (current_) tuple = current_->run.tuple;
            else if (receipt_) tuple = receipt_->run.tuple;
        }
        if (safety::token_session_valid(tuple)) revoked_tuple_ = tuple;
        receipt_.reset();
        staged_.reset();
        current_.reset();
        delivered_ = false;
        last_inhibition_ = why;
    }
    Inhibition local_inhibition(const Inputs& in) const {
        if (!in.nc_low || !in.nc_closed || in.edge_pending) return Inhibition::Nc;
        if (in.overflow) return Inhibition::Overflow;
        if (!calibrated()) return Inhibition::Calibration;
        if (!in.initialized || !in.imu_healthy || !in.lane_healthy || !in.configuration_healthy) return Inhibition::Health;
        return Inhibition::None;
    }
    static bool matches_health(const Run& r, Health h) {
        return h.valid && h.progressing && h.last_valid_ms == r.rx_ms && h.last_progress_ms == r.rx_ms;
    }
    static bool matches_link(const radio::Session& session, const Run& r, std::uint32_t now) {
        const auto link = session.observation(now);
        return safety::same_session(r.tuple, link.session) && matches_health(r, link.command_health) &&
               session.status(now).rx_seq == r.seq;
    }
    static bool verdict_ok(const safety::CarOutput& v, const Run& r) {
        return v.safety.state == State::Armed && v.safety.run_allowed && !v.safety.blocking_fault_mask &&
               v.command.run_allowed && !v.invalidate_session && !v.awaiting_run && !v.inhibit_pwm &&
               r.steering >= -1000 && r.steering <= 1000 && v.command.steering_permille == r.steering;
    }
    static bool advances(const Run& next, const Run& previous) {
        return safety::same_session(next.tuple, previous.tuple) && next.nc_generation == previous.nc_generation &&
               sequence_newer(next.seq, previous.seq) && elapsed_ms(next.rx_ms, previous.rx_ms) < radio::kCommandTimeoutMs;
    }
};
} // namespace rc::pilot
