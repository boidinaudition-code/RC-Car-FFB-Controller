// g27_input_test.cpp — CTest suite for the G29 HID input decoder.
//
// All test layouts here are SYNTHETIC: they do not represent a real G29 report.
// They are designed to exercise the decoder logic only; physical offsets are
// marked as HYPOTHESIS in the production header.
//
// Tests are structured as independent assert-based cases inside main().
// Each section is labelled so a failure can be traced to a specific scenario.

#include "g27_input.hpp"
#include <array>
#include <cassert>
#include <cstdio>

using namespace rc::g27;

// ── Synthetic test layout ────────────────────────────────────────────────────
// 9 bytes, report ID 0x01.
//   Bits  0..7   : report ID (byte 0 = 0x01)
//   Bits  8..21  : steering  14 bits
//   Bits 22..23  : (padding, not decoded)
//   Bits 24..31  : accelerator 8 bits (inverted)
//   Bits 32..39  : brake        8 bits (inverted)
//   Bits 40..47  : clutch       8 bits (inverted)
//   Bits 48..51  : hat          4 bits
//   Bits 52..63  : wheel buttons 12 bits
//                    bit 8 of wheel_buttons (abs bit 60) = paddle_left
//                    bit 9 of wheel_buttons (abs bit 61) = paddle_right
//   Bits 64..70  : shifter  7 bits
//                    bit 0 = gear1, 1=gear2, 2=gear3, 3=gear4, 4=gear5,
//                    5=gear6, 6=reverse
static InputLayout make_test_layout() {
    Layout base{};
    base.bytes         = 9;
    base.report_id     = 0x01;
    base.has_report_id = true;
    base.steering      = 8;
    base.accelerator   = 24;
    base.brake         = 32;
    base.clutch        = 40;
    base.hat           = 48;
    base.buttons       = 52;
    base.button_count  = 12;

    InputLayout il{};
    il.base               = base;
    il.has_shifter        = true;
    il.shifter_buttons    = 64;
    il.shifter_button_count = 7;
    il.has_paddles        = true;
    il.paddle_left_bit    = 8;   // bit 8 of wheel_buttons (absolute bit 60)
    il.paddle_right_bit   = 9;   // bit 9 of wheel_buttons (absolute bit 61)
    return il;
}

// Build a 9-byte test report from logical values.
// hat: 0..8 (8=centre/neutral)
// btns: 12-bit wheel button mask (bits 8..9 = paddles)
// shft: 7-bit shifter mask (bits 0..5=gears1..6, bit6=reverse)
static std::array<uint8_t, 9> make_report(
    uint16_t steer,   // 0..16383
    uint8_t  gas,     // raw inverted  (255=released, 0=pressed)
    uint8_t  brk,
    uint8_t  clu,
    uint8_t  hat,     // 0..8
    uint16_t btns,    // 12-bit wheel button mask
    uint8_t  shft)    // 7-bit shifter mask
{
    // steering: 14 bits at bits 8..21
    //   byte1 = steer[7:0],  byte2 bits 0..5 = steer[13:8]
    // hat: 4 bits at bits 48..51 = byte6 bits 0..3
    // buttons: 12 bits at bits 52..63
    //   byte6 bits 4..7 = btns[3:0]
    //   byte7           = btns[11:4]
    // shifter: 7 bits at bits 64..70 = byte8 bits 0..6
    std::array<uint8_t, 9> p{};
    p[0] = 0x01;
    p[1] = static_cast<uint8_t>(steer & 0xFFu);
    p[2] = static_cast<uint8_t>((steer >> 8) & 0x3Fu);
    p[3] = gas;
    p[4] = brk;
    p[5] = clu;
    p[6] = static_cast<uint8_t>((hat & 0x0Fu) | ((btns & 0x0Fu) << 4));
    p[7] = static_cast<uint8_t>((btns >> 4) & 0xFFu);
    p[8] = static_cast<uint8_t>(shft & 0x7Fu);
    return p;
}

// ── Helpers ──────────────────────────────────────────────────────────────────
static const InputLayout TEST_LAYOUT = make_test_layout();
static constexpr uint32_t EPOCH1 = 1;
static constexpr uint32_t T0     = 0;

// ── Test cases ───────────────────────────────────────────────────────────────

// 1. Valid report: steering max → +1000
static void test_steering_max() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(16383, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().valid);
    assert(dec.state().steering == 1000);
    assert(dec.state().epoch == EPOCH1);
    std::puts("PASS test_steering_max");
}

// 2. Valid report: steering min → -1000
static void test_steering_min() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(0, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().steering == -1000);
    std::puts("PASS test_steering_min");
}

// 3. Valid report: steering centre (raw=8192 → 0)
static void test_steering_centre() {
    WheelDecoder dec(TEST_LAYOUT);
    // 8192 * 2000 / 16383 = 1000, 1000 - 1000 = 0
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().steering == 0);
    std::puts("PASS test_steering_centre");
}

// 4. Pedals released: raw=255 → normalised=0
static void test_pedals_released() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().accelerator == 0);
    assert(dec.state().brake       == 0);
    assert(dec.state().clutch      == 0);
    std::puts("PASS test_pedals_released");
}

// 5. Pedals fully pressed: raw=0 → normalised=1000
static void test_pedals_pressed() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 0, 0, 0, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().accelerator == 1000);
    assert(dec.state().brake       == 1000);
    assert(dec.state().clutch      == 1000);
    std::puts("PASS test_pedals_pressed");
}

// 6. Hat centre
static void test_hat_centre() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().hat == 8);
    std::puts("PASS test_hat_centre");
}

// 7. Hat direction 0 (north)
static void test_hat_north() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 0, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().hat == 0);
    std::puts("PASS test_hat_north");
}

// 8. Reject truncated report
static void test_reject_truncated() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    // Feed only 8 of 9 bytes
    assert(!dec.feed(EPOCH1, p.data(), p.size() - 1, T0));
    assert(!dec.state().valid);
    std::puts("PASS test_reject_truncated");
}

// 9. Reject null pointer
static void test_reject_null() {
    WheelDecoder dec(TEST_LAYOUT);
    assert(!dec.feed(EPOCH1, nullptr, 9, T0));
    assert(!dec.state().valid);
    std::puts("PASS test_reject_null");
}

// 10. Reject epoch == 0  (transport not initialised)
static void test_reject_epoch_zero() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(!dec.feed(0, p.data(), p.size(), T0));
    assert(!dec.state().valid);
    std::puts("PASS test_reject_epoch_zero");
}

// 11. Reject bad report-ID
static void test_reject_bad_report_id() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    p[0] = 0x02;  // wrong report ID
    assert(!dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(!dec.state().valid);
    std::puts("PASS test_reject_bad_report_id");
}

// 12. Explicit invalidate resets valid flag
static void test_explicit_invalidate() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().valid);
    dec.invalidate();
    assert(!dec.state().valid);
    assert(dec.state().epoch   == 0);
    assert(dec.state().steering == 0);
    std::puts("PASS test_explicit_invalidate");
}

// 13. Freshness: report age <= max_age → fresh
static void test_fresh_within_window() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), 1000));
    assert( dec.fresh(1050, 100));   // 50 ms < 100 ms → fresh
    assert( dec.fresh(1100, 100));   // exactly 100 ms → still fresh (<=)
    std::puts("PASS test_fresh_within_window");
}

// 14. Freshness: report age > max_age → stale
static void test_stale_after_window() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), 1000));
    assert(!dec.fresh(1101, 100));   // 101 ms > 100 ms → stale
    assert(!dec.fresh(2000, 100));   // clearly stale
    std::puts("PASS test_stale_after_window");
}

// 15. Freshness: invalid state is never fresh
static void test_not_fresh_when_invalid() {
    WheelDecoder dec(TEST_LAYOUT);
    assert(!dec.fresh(0,    100));   // never fed
    assert(!dec.fresh(1000, 100));
    std::puts("PASS test_not_fresh_when_invalid");
}

// 16. After invalidate(), fresh() returns false even at t=local_ms
static void test_not_fresh_after_invalidate() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), 500));
    dec.invalidate();
    assert(!dec.fresh(500, 1000));
    std::puts("PASS test_not_fresh_after_invalidate");
}

// 17. Clutch does NOT affect steering or accelerator
static void test_clutch_not_traction() {
    WheelDecoder dec(TEST_LAYOUT);
    // clutch fully pressed (raw=0 → 1000), steering centre, accel released
    auto p = make_report(8192, 255, 255, /*clutch*/0, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().clutch      == 1000);  // clutch is active (diagnostic)
    assert(dec.state().steering    == 0);     // steering unaffected
    assert(dec.state().accelerator == 0);     // accel unaffected
    std::puts("PASS test_clutch_not_traction");
}

// 18. Gear engaged does NOT affect steering or accelerator
static void test_gear_not_traction() {
    WheelDecoder dec(TEST_LAYOUT);
    // gear 3 selected (shifter bit 2), steering/accel neutral
    auto p = make_report(8192, 255, 255, 255, 8, 0, /*gear3*/0x04);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().gear        == 3);
    assert(dec.state().steering    == 0);
    assert(dec.state().accelerator == 0);
    std::puts("PASS test_gear_not_traction");
}

// 19. Gear decoding: gears 1..6
static void test_gear_decoding_1_to_6() {
    WheelDecoder dec(TEST_LAYOUT);
    for (int g = 1; g <= 6; ++g) {
        uint8_t shft = static_cast<uint8_t>(1u << (g - 1));
        auto p = make_report(8192, 255, 255, 255, 8, 0, shft);
        assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
        assert(dec.state().gear == static_cast<int8_t>(g));
    }
    std::puts("PASS test_gear_decoding_1_to_6");
}

// 20. Gear decoding: reverse (bit 6)
static void test_gear_reverse() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, /*reverse*/0x40);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().gear == -1);
    std::puts("PASS test_gear_reverse");
}

// 21. Gear decoding: neutral (no bits set)
static void test_gear_neutral() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().gear == 0);
    std::puts("PASS test_gear_neutral");
}

// 22. Gear: layout without shifter → -128 (unknown)
static void test_gear_no_shifter_layout() {
    InputLayout il = make_test_layout();
    il.has_shifter = false;
    WheelDecoder dec(il);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().gear == -128);
    std::puts("PASS test_gear_no_shifter_layout");
}

// 23. Paddle left
static void test_paddle_left() {
    WheelDecoder dec(TEST_LAYOUT);
    // Set bit 8 of wheel_buttons (paddle_left_bit=8)
    auto p = make_report(8192, 255, 255, 255, 8, /*btns*/0x0100, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert((dec.state().paddles & 0x01u) != 0);  // bit 0 = left paddle
    assert((dec.state().paddles & 0x02u) == 0);
    std::puts("PASS test_paddle_left");
}

// 24. Paddle right
static void test_paddle_right() {
    WheelDecoder dec(TEST_LAYOUT);
    // Set bit 9 of wheel_buttons (paddle_right_bit=9)
    auto p = make_report(8192, 255, 255, 255, 8, /*btns*/0x0200, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert((dec.state().paddles & 0x02u) != 0);  // bit 1 = right paddle
    assert((dec.state().paddles & 0x01u) == 0);
    std::puts("PASS test_paddle_right");
}

// 25. No paddles decoded when has_paddles=false
static void test_paddles_disabled() {
    InputLayout il = make_test_layout();
    il.has_paddles = false;
    WheelDecoder dec(il);
    auto p = make_report(8192, 255, 255, 255, 8, 0x0300, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().paddles == 0);
    std::puts("PASS test_paddles_disabled");
}

// 26. Boundary: steering raw=1 → not min, not max
static void test_steering_near_min() {
    WheelDecoder dec(TEST_LAYOUT);
    auto p = make_report(1, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    // 1 * 2000 / 16383 = 0;  0 - 1000 = -1000  (integer truncation)
    assert(dec.state().steering == -1000);
    std::puts("PASS test_steering_near_min");
}

// 27. Boundary: steering raw=16382 (one below max)
static void test_steering_near_max() {
    WheelDecoder dec(TEST_LAYOUT);
    // 16382 * 2000 / 16383 = 1999 (integer); 1999 - 1000 = 999
    auto p = make_report(16382, 255, 255, 255, 8, 0, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(dec.state().steering == 999);
    std::puts("PASS test_steering_near_max");
}

// 28. DocumentedLayout satisfies valid_input_layout() (structural check only;
//     NOT a proof of physical correctness — DEV-08 required)
static void test_documented_layout_valid() {
    InputLayout il = DocumentedLayout::make_candidate();
    assert(valid_input_layout(il));
    // Provenance string is non-null and non-empty
    const char* prov = DocumentedLayout::provenance();
    assert(prov && prov[0] != '\0');
    std::puts("PASS test_documented_layout_valid");
}

// 29. Invalid layout (overlapping fields) causes feed() to fail safely
static void test_invalid_layout_rejected() {
    InputLayout il = make_test_layout();
    // Corrupt the layout: set shifter_buttons to overlap with hat
    il.shifter_buttons = il.base.hat;  // overlaps hat at bit 48
    WheelDecoder dec(il);
    auto p = make_report(8192, 255, 255, 255, 8, 0, 0);
    assert(!dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert(!dec.state().valid);
    std::puts("PASS test_invalid_layout_rejected");
}

// 30. wheel_buttons bitmask carries raw button bits (independent of axes)
static void test_wheel_buttons_passthrough() {
    WheelDecoder dec(TEST_LAYOUT);
    // Set bit 0 and bit 3 of wheel_buttons (not paddles)
    auto p = make_report(8192, 255, 255, 255, 8, /*btns*/0x0009, 0);
    assert(dec.feed(EPOCH1, p.data(), p.size(), T0));
    assert((dec.state().wheel_buttons & 0x0009u) == 0x0009u);
    assert(dec.state().steering    == 0);
    assert(dec.state().accelerator == 0);
    std::puts("PASS test_wheel_buttons_passthrough");
}

// ── Entry point ──────────────────────────────────────────────────────────────
int main() {
    test_steering_max();
    test_steering_min();
    test_steering_centre();
    test_pedals_released();
    test_pedals_pressed();
    test_hat_centre();
    test_hat_north();
    test_reject_truncated();
    test_reject_null();
    test_reject_epoch_zero();
    test_reject_bad_report_id();
    test_explicit_invalidate();
    test_fresh_within_window();
    test_stale_after_window();
    test_not_fresh_when_invalid();
    test_not_fresh_after_invalidate();
    test_clutch_not_traction();
    test_gear_not_traction();
    test_gear_decoding_1_to_6();
    test_gear_reverse();
    test_gear_neutral();
    test_gear_no_shifter_layout();
    test_paddle_left();
    test_paddle_right();
    test_paddles_disabled();
    test_steering_near_min();
    test_steering_near_max();
    test_documented_layout_valid();
    test_invalid_layout_rejected();
    test_wheel_buttons_passthrough();
    std::puts("ALL g27_input tests passed.");
    return 0;
}
