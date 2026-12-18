// Tests for UsbFfbWriter — native host build (no ESP-IDF required).
#include <cassert>
#include <cstdio>
#include <cstring>

#include "g27_ffb.hpp"       // for rc::g27::Payload and helpers
#include "usb_ffb_writer.hpp"

using namespace rc;          // expose rc::g27 and rc::station

// ---------------------------------------------------------------------------
// Minimal test harness
// ---------------------------------------------------------------------------
static int g_pass = 0, g_fail = 0;

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::fprintf(stderr, "FAIL  %s:%d  %s\n", __FILE__, __LINE__, #expr); \
            ++g_fail; \
        } else { \
            ++g_pass; \
        } \
    } while(0)

// ---------------------------------------------------------------------------
// Fake USB backend
// ---------------------------------------------------------------------------
struct FakeUsb {
    int           call_count{};
    g27::Payload  last_payload{};
    bool          accept{true}; // set false to simulate full USB queue

    static bool send(const g27::Payload& p, void* ctx) {
        auto* self = static_cast<FakeUsb*>(ctx);
        ++self->call_count;
        self->last_payload = p;
        return self->accept;
    }
};

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

// 1. send_stop_all without authorization must always pass.
static void test_stop_all_no_auth() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    // No set_authorized call → authorized_ == false
    w.send_stop_all(0);
    CHECK(usb.call_count == 1);
    CHECK(usb.last_payload == g27::stop_all());
    CHECK(!w.stopped()); // stop was accepted immediately
}

// 2. send_constant_force without authorization must be rejected.
static void test_constant_force_no_auth() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    bool ok = w.send_constant_force(50, 0);
    CHECK(!ok);
    CHECK(usb.call_count == 0);
    CHECK(w.dropped() == 0); // rejected before enqueue, not counted as dropped
}

// 3. send_constant_force with authorization must pass.
static void test_constant_force_with_auth() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);
    bool ok = w.send_constant_force(64, 0);
    CHECK(ok);
    // Entry is queued; flush via tick.
    w.tick(0);
    CHECK(usb.call_count == 1);
    CHECK(usb.last_payload == g27::constant_force(64));
}

// 4. Queue saturation: ordinary commands are dropped; stop_all still passes.
static void test_queue_saturation_stop_passes() {
    FakeUsb usb;
    usb.accept = false; // USB never accepts — commands pile up
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);

    // Fill the queue completely.
    for (size_t i = 0; i < rc::station::UsbFfbWriter::kQueueSize; ++i) {
        bool ok = w.send_constant_force(10, 0);
        CHECK(ok);
    }
    // One more must be dropped.
    bool overflow = w.send_constant_force(10, 0);
    CHECK(!overflow);
    CHECK(w.dropped() == 1);

    // stop_all must still be dispatched regardless.
    usb.accept = true;
    usb.call_count = 0;
    w.send_stop_all(0);
    CHECK(usb.call_count == 1);
    CHECK(usb.last_payload == g27::stop_all());
    CHECK(!w.stopped());
}

// 5. Stale commands (age > kMaxAgeMs) are discarded by flush_stale.
static void test_stale_commands_discarded() {
    FakeUsb usb;
    usb.accept = false; // prevent dispatch so entries age in the queue
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);

    w.send_constant_force(20, 0);       // queued at t=0
    w.send_constant_force(30, 10);      // queued at t=10

    // Tick at t = 10 + kMaxAgeMs + 1: both entries exceed the max age.
    // (entry at t=10 has age 51 > 50; entry at t=0 has age 61 > 50.)
    usb.accept = true;
    const uint32_t stale_t = 10u + rc::station::UsbFfbWriter::kMaxAgeMs + 1u;
    w.tick(stale_t);

    // Callback must not have been called (entries were flushed before dispatch).
    CHECK(usb.call_count == 0);
    CHECK(w.dropped() == 2);
}

// 6. set_authorized(false) stops new forces but not stop_all.
static void test_revoke_auth() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);
    CHECK(w.send_constant_force(10, 0));

    w.set_authorized(false);
    CHECK(!w.send_constant_force(10, 0)); // rejected

    // stop_all must still work.
    usb.call_count = 0;
    w.send_stop_all(0);
    CHECK(usb.call_count == 1);
    CHECK(usb.last_payload == g27::stop_all());
}

// 7. FIFO order is preserved in the ordinary queue.
static void test_fifo_order() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);

    w.send_constant_force(1, 0);
    w.send_constant_force(2, 0);
    w.send_constant_force(3, 0);

    w.tick(0);
    CHECK(usb.last_payload == g27::constant_force(1));
    w.tick(0);
    CHECK(usb.last_payload == g27::constant_force(2));
    w.tick(0);
    CHECK(usb.last_payload == g27::constant_force(3));
}

// 8. Callback is called with the exact expected payload.
static void test_callback_payload() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);

    // autocenter_off
    w.send_autocenter_off(0);
    w.tick(0);
    CHECK(usb.last_payload == g27::autocenter_off());

    // range
    g27::Payload expected_range{};
    g27::range(900, expected_range);
    w.send_range(900, 0);
    w.tick(0);
    CHECK(usb.last_payload == expected_range);
}

// 9. stop_pending retried on tick when callback initially refuses.
static void test_stop_retried_on_tick() {
    FakeUsb usb;
    usb.accept = false;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);

    w.send_stop_all(0);
    CHECK(usb.call_count == 1);  // attempted once
    CHECK(w.stopped());          // still pending

    // Retry via tick — callback still refuses.
    w.tick(0);
    CHECK(usb.call_count == 2);
    CHECK(w.stopped());

    // Now accept.
    usb.accept = true;
    w.tick(0);
    CHECK(!w.stopped());
    CHECK(usb.last_payload == g27::stop_all());
}

// 10. Queue is cleared when stop_all is called.
static void test_queue_cleared_on_stop() {
    FakeUsb usb;
    rc::station::UsbFfbWriter w(FakeUsb::send, &usb);
    w.set_authorized(true);

    w.send_constant_force(50, 0);
    w.send_constant_force(60, 0);

    // stop_all clears the queue.
    w.send_stop_all(0);

    // Drain remaining ticks — no force commands should be sent.
    int force_calls = 0;
    for (int i = 0; i < 4; ++i) {
        const int before = usb.call_count;
        w.tick(0);
        if (usb.call_count > before &&
            usb.last_payload != g27::stop_all()) {
            ++force_calls;
        }
    }
    CHECK(force_calls == 0);
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------
int main() {
    test_stop_all_no_auth();
    test_constant_force_no_auth();
    test_constant_force_with_auth();
    test_queue_saturation_stop_passes();
    test_stale_commands_discarded();
    test_revoke_auth();
    test_fifo_order();
    test_callback_payload();
    test_stop_retried_on_tick();
    test_queue_cleared_on_stop();

    std::printf("usb_ffb_writer: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
