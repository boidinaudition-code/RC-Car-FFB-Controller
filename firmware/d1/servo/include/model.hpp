#pragma once
#include <array>
#include <cstdint>

namespace servo_bench {
using Ms = uint32_t;
constexpr Ms elapsed(Ms now, Ms then) { return now - then; }
constexpr Ms kPrepareMs = 10000, kLeaseMs = 250, kTotalMs = 5000;
using Token = std::array<uint8_t, 16>;
enum class Preset : uint8_t { Center, Left, Right };
enum class Phase : uint8_t { Idle, Prepared, Confirmed, Active };
enum class Code : uint8_t {
    Ok, BadSyntax, BadLength, BadArg, UnknownCmd, WrongState, NotIsolated,
    NotQualified, NotHealthy, Busy, BadToken, BadSeq, Expired, Unsupported, IoError
};
enum class Reason : uint8_t {
    None, NotQualified, NcOpen, NcSettling, NcEvent, Unhealthy, Uart, Stop,
    Cancel, Exit, Expired, BadToken, BadSeq, Isolation, Cutoff, Operator, Released, Writer, Entropy
};
struct Outcome { Code code; Token token{}; };
struct NcSample { bool open; uint32_t generation; };
struct Inputs {
    NcSample nc{true, 0};
    bool healthy = false;
    bool isolated = false, cutoff = false, operator_present = false, hold = false;
};
class NcMonitor {
public:
    // Opening generation comes from the capture backend, not from debounce.
    bool observe(Ms now, NcSample sample) {
        const bool changed = generation != sample.generation;
        const bool event = changed || (sample.open && (!seen || !open));
        if (sample.open || event || !closing_) {
            since_ = now;
            stable = false;
        }
        closing_ = !sample.open;
        if (closing_ && elapsed(now, since_) >= 30) stable = true;
        open = sample.open;
        generation = sample.generation;
        if (event || open) seen = true;
        return event;
    }
    bool open = true, stable = false, seen = false;
    uint32_t generation = 0;
private:
    bool closing_ = false;
    Ms since_ = 0;
};
} // namespace servo_bench
