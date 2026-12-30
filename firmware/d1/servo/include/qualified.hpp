#pragma once
#if defined(ARDUINO) || !defined(SERVO_BENCH_HOST_SIMULATION)
#error The qualified bench authority is available only in the host simulation
#endif
#include "passive.hpp"
#include <cstddef>

namespace servo_bench {
struct Envelope {
    bool approved;
    uint16_t normal_lo, normal_hi, bench_lo, bench_hi;
    std::array<uint16_t, 3> preset;
    Ms period;
    bool valid() const {
        const auto c = preset[0], l = preset[1], r = preset[2];
        return approved && normal_lo && normal_lo < bench_lo && bench_lo < bench_hi &&
               bench_hi < normal_hi && period > 0 && period <= 100 && bench_hi < period * 1000 &&
               l >= bench_lo && l <= bench_hi && r >= bench_lo && r <= bench_hi &&
               ((l < c && c < r) || (r < c && c < l));
    }
};
template<class Writer, class Entropy>
class Qualified : private Passive {
public:
    using Passive::epoch;
    using Passive::last;
    using Passive::nc;
    using Passive::safe;
    using Passive::servicing;
    using Passive::stopped;
    Qualified(Envelope envelope, Writer& writer, Entropy& entropy)
        : envelope_(envelope), writer_(writer), entropy_(entropy) {}
    Qualified(const Qualified&) = delete;
    Qualified& operator=(const Qualified&) = delete;
    bool qualified() const { return envelope_.valid(); }
    Phase phase() const { return phase_; }
    Reason blocker() const {
        const auto guard = gates();
        if (guard != Reason::None) return guard;
        if (!qualified()) return Reason::NotQualified;
        if (phase_ == Phase::Idle && (!release_seen_ || in_.hold)) return Reason::Released;
        return Reason::None;
    }
    void observe(Ms now, Inputs in) {
        const auto before = epoch();
        Passive::observe(now, in);
        const auto guard = gates();
        if (before != epoch()) { revoke(); return; }
        if (guard != Reason::None) {
            if (phase_ != Phase::Idle) abort(guard);
            release_seen_ = false;
            return;
        }
        if (expire(now)) return;
        if ((phase_ == Phase::Active && !in.hold) ||
            (phase_ == Phase::Confirmed && pressed_ && !in.hold) ||
            (phase_ == Phase::Prepared && in.hold)) {
            abort(Reason::Released);
            return;
        }
        if (phase_ == Phase::Confirmed && in.hold && !pressed_) {
            pressed_ = true;
            pressed_at_ = now;
        }
        if (phase_ == Phase::Idle && !in.hold) release_seen_ = true;
    }
    void uart_fault() { Passive::uart_fault(); revoke(); }
    void stop() { Passive::stop(); revoke(); }
    void cancel() { Passive::cancel(); revoke(); }
    Code enter() { return in_.isolated ? Passive::enter() : Code::NotIsolated; }
    Code exit() {
        const auto res = Passive::exit();
        if (res == Code::Ok) revoke();
        return res;
    }
    Outcome prepare(Ms now, Preset which) {
        expire(now);
        if (phase_ != Phase::Idle) return {Code::Busy};
        if (!servicing()) return {Code::WrongState};
        if (!qualified()) return {Code::NotQualified};
        if (!in_.isolated) return {Code::NotIsolated};
        if (blocker() != Reason::None) return {Code::NotHealthy};
        const auto index = static_cast<unsigned>(which);
        if (index >= envelope_.preset.size()) return {Code::BadArg};
        // Never evict history and accidentally accept a reused token. Exhaustion
        // is fail-closed; the backend must also supply fresh entropy across boots.
        Token candidate{};
        if (used_count_ == used_.size() || !entropy_.next(candidate) || candidate == Token{}) {
            abort(Reason::Entropy);
            return {Code::IoError};
        }
        for (std::size_t i = 0; i < used_count_; ++i) {
            if (used_[i] == candidate) { abort(Reason::Entropy); return {Code::IoError}; }
        }
        used_[used_count_++] = candidate;
        token_ = candidate;
        preset_ = which;
        stamp_ = now;
        phase_ = Phase::Prepared;
        return {Code::Ok, candidate};
    }
    Code confirm(Ms now, Ms rx, const Token& token) {
        if (expire(now)) return Code::Expired;
        if (phase_ == Phase::Idle) return idle_code();
        if (token != token_) { abort(Reason::BadToken); return Code::BadToken; }
        if (phase_ != Phase::Prepared) return Code::WrongState;
        if (in_.hold || gates() != Reason::None) { abort(Reason::Released); return Code::NotHealthy; }
        if (elapsed(rx, stamp_) >= kPrepareMs || elapsed(now, rx) >= kLeaseMs) {
            abort(Reason::Expired); return Code::Expired;
        }
        stamp_ = rx;
        phase_ = Phase::Confirmed;
        return Code::Ok;
    }
    Code hold(Ms now, Ms rx, const Token& token, uint32_t seq) {
        if (expire(now)) return Code::Expired;
        if (phase_ == Phase::Idle) return idle_code();
        if (phase_ == Phase::Prepared) return Code::WrongState;
        if (token != token_) { abort(Reason::BadToken); return Code::BadToken; }
        if (seq_ == UINT32_MAX || seq != seq_ + 1) { abort(Reason::BadSeq); return Code::BadSeq; }
        if (elapsed(rx, stamp_) >= kLeaseMs || elapsed(now, rx) >= kLeaseMs) {
            abort(Reason::Expired); return Code::Expired;
        }
        if (!in_.hold || !pressed_ || (phase_ == Phase::Confirmed && elapsed(rx, pressed_at_) >= kLeaseMs) ||
            gates() != Reason::None) {
            abort(Reason::Released); return Code::NotHealthy;
        }
        if (phase_ == Phase::Confirmed) first_ = rx;
        seq_ = seq;
        stamp_ = rx;
        phase_ = Phase::Active;
        return Code::Ok;
    }
    // Sole output call site. The simulation supplies a fresh guard snapshot at
    // the commit boundary, not the snapshot used to admit the serial command.
    void opportunity(Ms now, Inputs fresh) {
        observe(now, fresh);
        if (phase_ != Phase::Active) return;
        if (slot_valid_ && elapsed(now, last_slot_) < envelope_.period) return;
        slot_valid_ = true;
        last_slot_ = now; // Never advance by the number of skipped periods.
        const auto us = envelope_.preset[static_cast<unsigned>(preset_)];
        if (!qualified() || us < envelope_.bench_lo || us > envelope_.bench_hi || !writer_.apply(us)) {
            abort(Reason::Writer);
        }
    }
private:
    Reason gates() const {
        if (const auto r = interlock(); r != Reason::None) return r;
        if (!in_.isolated) return Reason::Isolation;
        if (!in_.cutoff) return Reason::Cutoff;
        if (!in_.operator_present) return Reason::Operator;
        return Reason::None;
    }
    Code idle_code() const { return last() == Reason::Expired ? Code::Expired : Code::WrongState; }
    bool expire(Ms now) {
        const bool expired = (phase_ == Phase::Prepared && elapsed(now, stamp_) >= kPrepareMs) ||
            ((phase_ == Phase::Confirmed || phase_ == Phase::Active) && elapsed(now, stamp_) >= kLeaseMs) ||
            (phase_ == Phase::Active && elapsed(now, first_) >= kTotalMs);
        if (expired) abort(Reason::Expired);
        return expired;
    }
    void abort(Reason reason) { mark(reason); revoke(); }
    void revoke() {
        if (phase_ == Phase::Active) writer_.inhibit();
        phase_ = Phase::Idle;
        token_ = {};
        seq_ = 0;
        release_seen_ = pressed_ = slot_valid_ = false;
    }
    const Envelope envelope_;
    Writer& writer_;
    Entropy& entropy_;
    std::array<Token, 64> used_{};
    std::size_t used_count_ = 0;
    Token token_{};
    Preset preset_ = Preset::Center; // No numeric value exists outside an approved envelope.
    Phase phase_ = Phase::Idle;
    Ms stamp_ = 0, first_ = 0, last_slot_ = 0, pressed_at_ = 0;
    uint32_t seq_ = 0;
    bool release_seen_ = false, pressed_ = false, slot_valid_ = false;
};
} // namespace servo_bench
