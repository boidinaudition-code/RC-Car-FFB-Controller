#pragma once
#include <array>
#include <cstdint>
#include <functional>
// Include path provided by build system (see CMakeLists.txt INCLUDE_DIRS).
#include "g27_ffb.hpp"

namespace rc::station {

// Callback for real USB send (injected, non-blocking).
// Returns true if the packet was accepted by the USB queue.
using FfbSendCallback = bool(*)(const g27::Payload&, void* ctx);

// Non-blocking USB FFB writer with absolute STOP priority.
//
// Safety invariants:
//   - Forces are never emitted without explicit authorization.
//   - stop_all() is ALWAYS accepted regardless of authorization or queue state.
//   - Stale commands (age > kMaxAgeMs) are discarded before transmission.
//   - Queue saturation increments dropped_ but never blocks stop_all.
class UsbFfbWriter {
public:
    static constexpr size_t   kQueueSize = 4;
    static constexpr uint32_t kMaxAgeMs  = 50; // commands older than this are discarded

    explicit UsbFfbWriter(FfbSendCallback send_cb, void* ctx = nullptr);

    // Volatile authorization: must be renewed every armed cycle.
    // Without authorization only stop_all() is accepted.
    void set_authorized(bool authorized);

    // Send a constant force (blocked if not authorized).
    // level: -128..127 (Logitech protocol units, not physical torque).
    bool send_constant_force(int level, uint32_t now_ms);

    // Priority stop — ALWAYS accepted, bypasses the ordinary queue.
    // Clears all pending queue entries.
    void send_stop_all(uint32_t now_ms);

    // Initialization commands (also gated on authorization).
    bool send_autocenter_off(uint32_t now_ms);
    bool send_range(unsigned degrees, uint32_t now_ms);

    // Maintenance tick: drain queue, discard stale entries.
    void tick(uint32_t now_ms);

    // State accessors.
    bool     authorized() const { return authorized_; }
    bool     stopped()    const { return stop_pending_; }
    uint32_t dropped()    const { return dropped_; }

private:
    struct Entry {
        g27::Payload payload{};
        uint32_t     queued_ms{};
        bool         valid{};
    };

    FfbSendCallback send_cb_{};
    void*           ctx_{};
    bool            authorized_{};
    bool            stop_pending_{};
    std::array<Entry, kQueueSize> queue_{};
    size_t   head_{};
    size_t   count_{};
    uint32_t dropped_{};

    // Enqueue a payload. Returns false and increments dropped_ when full.
    bool enqueue(const g27::Payload& p, uint32_t now_ms);

    // Remove entries whose age exceeds kMaxAgeMs.
    void flush_stale(uint32_t now_ms);
};

} // namespace rc::station
