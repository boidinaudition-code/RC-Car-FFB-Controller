#include "usb_ffb_writer.hpp"

namespace rc::station {

UsbFfbWriter::UsbFfbWriter(FfbSendCallback send_cb, void* ctx)
    : send_cb_{send_cb}, ctx_{ctx}
{}

void UsbFfbWriter::set_authorized(bool authorized) {
    authorized_ = authorized;
}

// ---------------------------------------------------------------------------
// Priority STOP — always accepted, never gated on authorization.
// ---------------------------------------------------------------------------
void UsbFfbWriter::send_stop_all(uint32_t /*now_ms*/) {
    // Clear the ordinary queue so no stale force follows the stop.
    for (auto& e : queue_) { e.valid = false; }
    head_  = 0;
    count_ = 0;

    // Record the pending stop flag before attempting the send so that tick()
    // will retry if the callback cannot accept the packet right now.
    stop_pending_ = true;

    // Attempt immediate dispatch; tick() will retry until it succeeds.
    if (send_cb_) {
        if (send_cb_(g27::stop_all(), ctx_)) {
            stop_pending_ = false;
        }
    }
}

// ---------------------------------------------------------------------------
// Constant force — gated on authorization.
// ---------------------------------------------------------------------------
bool UsbFfbWriter::send_constant_force(int level, uint32_t now_ms) {
    if (!authorized_) { return false; }
    return enqueue(g27::constant_force(level), now_ms);
}

// ---------------------------------------------------------------------------
// Initialization helpers — gated on authorization.
// ---------------------------------------------------------------------------
bool UsbFfbWriter::send_autocenter_off(uint32_t now_ms) {
    if (!authorized_) { return false; }
    return enqueue(g27::autocenter_off(), now_ms);
}

bool UsbFfbWriter::send_range(unsigned degrees, uint32_t now_ms) {
    if (!authorized_) { return false; }
    g27::Payload p{};
    if (!g27::range(degrees, p)) { return false; }
    return enqueue(p, now_ms);
}

// ---------------------------------------------------------------------------
// Maintenance tick.
// ---------------------------------------------------------------------------
void UsbFfbWriter::tick(uint32_t now_ms) {
    // Retry a pending stop first — highest priority.
    if (stop_pending_) {
        if (send_cb_ && send_cb_(g27::stop_all(), ctx_)) {
            stop_pending_ = false;
        }
        // While a stop is pending, do not drain the ordinary queue.
        return;
    }

    // Discard stale ordinary commands before dispatching.
    flush_stale(now_ms);

    // Drain ordinary queue one entry per tick (non-blocking callback).
    if (count_ > 0) {
        Entry& front = queue_[head_];
        if (front.valid && send_cb_ && send_cb_(front.payload, ctx_)) {
            front.valid = false;
            head_ = (head_ + 1) % kQueueSize;
            --count_;
        }
    }
}

// ---------------------------------------------------------------------------
// Private helpers.
// ---------------------------------------------------------------------------
bool UsbFfbWriter::enqueue(const g27::Payload& p, uint32_t now_ms) {
    if (count_ >= kQueueSize) {
        ++dropped_;
        return false;
    }
    const size_t tail = (head_ + count_) % kQueueSize;
    queue_[tail] = { p, now_ms, true };
    ++count_;
    return true;
}

void UsbFfbWriter::flush_stale(uint32_t now_ms) {
    // Walk the logical queue from head; remove entries that are too old.
    // We iterate up to count_ steps; any removed slot shifts everything.
    size_t remaining = count_;
    size_t read_idx  = head_;

    // Rebuild in-place: compact valid entries to the front.
    size_t write_pos = 0; // number of kept entries so far
    for (size_t i = 0; i < remaining; ++i) {
        const size_t src = (head_ + i) % kQueueSize;
        Entry& e = queue_[src];
        if (!e.valid) { continue; }
        const uint32_t age = now_ms - e.queued_ms;
        if (age > kMaxAgeMs) {
            ++dropped_;
            e.valid = false;
            continue;
        }
        // Keep this entry; move it to the compacted position if needed.
        const size_t dst = (head_ + write_pos) % kQueueSize;
        if (dst != src) {
            queue_[dst] = e;
            e.valid = false;
        }
        ++write_pos;
    }
    (void)read_idx;
    count_ = write_pos;
}

} // namespace rc::station
