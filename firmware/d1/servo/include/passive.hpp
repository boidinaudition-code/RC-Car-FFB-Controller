#pragma once
#include "model.hpp"

namespace servo_bench {
// This type has no output port, token source, calibration or active phase.
class Passive {
public:
    static constexpr bool qualified() { return false; }
    static constexpr Phase phase() { return Phase::Idle; }

    void observe(Ms now, Inputs in) {
        const bool event = nc_.observe(now, in.nc);
        if (event) mark(in.nc.open ? Reason::NcOpen : Reason::NcEvent);
        if (in_.healthy && !in.healthy) mark(Reason::Unhealthy);
        in_ = in;
    }
    void uart_fault() { mark(Reason::Uart); }
    void stop() { stopped_ = true; mark(Reason::Stop); }
    void cancel() { mark(Reason::Cancel); }
    Code enter() {
        if (servicing_) return Code::WrongState;
        if (!safe()) return Code::NotHealthy;
        servicing_ = true;
        return Code::Ok;
    }
    Code exit() {
        if (!servicing_) return Code::WrongState;
        servicing_ = false;
        mark(Reason::Exit);
        return Code::Ok;
    }
    Outcome prepare(Ms, Preset) { return {Code::NotQualified}; }
    Code confirm(Ms, Ms, const Token&) { return Code::NotQualified; }
    Code hold(Ms, Ms, const Token&, uint32_t) { return Code::NotQualified; }
    const NcMonitor& nc() const { return nc_; }
    bool servicing() const { return servicing_; }
    bool stopped() const { return stopped_; }
    bool safe() const { return interlock() == Reason::None; }
    uint32_t epoch() const { return epoch_; }
    Reason last() const { return last_; }
    Reason blocker() const {
        const auto r = interlock();
        return r == Reason::None ? Reason::NotQualified : r;
    }
protected:
    Reason interlock() const {
        if (stopped_) return Reason::Stop;
        if (nc_.open) return Reason::NcOpen;
        if (!nc_.stable) return Reason::NcSettling;
        if (!in_.healthy) return Reason::Unhealthy;
        return Reason::None;
    }
    void mark(Reason reason) { last_ = reason; ++epoch_; }
    Inputs in_{};
private:
    NcMonitor nc_;
    Reason last_ = Reason::None;
    uint32_t epoch_ = 0;
    bool servicing_ = false, stopped_ = false;
};
} // namespace servo_bench
