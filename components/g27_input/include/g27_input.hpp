#pragma once
// G27 HID decoder with epoch-based freshness and normalized WheelState.
// This component sits ABOVE g27_raw (pure bit extractor) and BELOW the station
// drive path.  It owns normalisation, gear/paddle decoding, and freshness.
//
// Safety constraints:
//  - Clutch, gear and paddles are DIAGNOSTIC ONLY: they must not influence
//    traction or steering commands (enforced by the station, not here).
//  - No FFB, radio, or ARM authority in this translation unit.
//  - No layout is provided by default: the caller must supply one explicitly
//    (qualification gate DEV-08).
//
// Hypotheses:
//  Every field offset marked "HYPOTHESIS" is derived from public documentation
//  (hid-lg4ff.c GPL, not copied; new-lg4ff README; lgff_wheel_adapter) and has
//  NOT been verified against a physical USB capture.  DEV-08 required.

#include "g27_raw.hpp"   // Layout, Raw, valid_layout(), bits(), decode()
#include <cstddef>
#include <cstdint>

namespace rc::g27 {

// ── Extended layout ─────────────────────────────────────────────────────────
// Extends the base Layout with the extra fields the input decoder needs:
// a separate shifter-button block and the bit positions of the two paddles
// within the wheel-button mask.

struct InputLayout {
    Layout   base{};                   // from g27_raw.hpp

    // Shifter button block (4 gear selectors + reverse + padding)
    // HYPOTHESIS: requires DEV-08 physical validation
    uint16_t shifter_buttons{};        // HYPOTHESIS: bit offset of the shifter block
    uint8_t  shifter_button_count{};   // HYPOTHESIS: how many bits in the block (max 8)
    bool     has_shifter{};            // false → gear reported as -128 (unknown)

    // Paddle positions within the wheel-button bitmap (0-indexed)
    // HYPOTHESIS: requires DEV-08 physical validation
    uint8_t  paddle_left_bit{};        // HYPOTHESIS: bit index inside base.buttons
    uint8_t  paddle_right_bit{};       // HYPOTHESIS: bit index inside base.buttons
    bool     has_paddles{};            // false → paddles always 0
};

// ── Documented G27 candidate layout ─────────────────────────────────────────
// Source material: Linux hid-lg4ff.c (GPL, not copied — only public
// protocol facts are reproduced), berarma/new-lg4ff README (audit DEV-05),
// sonik-br/lgff_wheel_adapter.
//
// ALL offsets below are HYPOTHESES: none has been confirmed by a physical
// USB capture.  Call provenance() to embed the disclaimer in log output.

struct DocumentedLayout {
    // Returns a fully-populated InputLayout candidate.
    // The layout satisfies valid_input_layout() and can be passed to
    // WheelDecoder, but must not be used for ARM decisions until DEV-08
    // physical qualification has replaced it with a confirmed layout.
    static InputLayout make_candidate();

    // Human-readable provenance string for diagnostics / log lines.
    static const char* provenance();
};

// ── Normalised wheel state ───────────────────────────────────────────────────
// All axes follow the contracts.md §2 conventions:
//   Direction i16  : -1000..1000, positive = LEFT
//   Pedals u16     : 0..1000, 0 = fully released

struct WheelState {
    // === MVP driving axes ===
    int16_t  steering{};       // -1000..1000, +left; 0=centre  (contracts.md §2)
    uint16_t accelerator{};    // 0..1000, 0=released            (contracts.md §2)
    uint16_t brake{};          // 0..1000, 0=released            (contracts.md §2)

    // === Diagnostic-only fields — MUST NOT command traction or steering ===
    uint16_t clutch{};         // 0..1000, diagnostic only (MVP: not wired to vehicle)
    uint8_t  hat{};            // 0..7 directions, 8=centre/neutral
    uint32_t wheel_buttons{};  // raw bitmask (bit positions per InputLayout::base)
    uint8_t  shifter_buttons{};// raw bitmask: lower N bits of the shifter block
    uint8_t  paddles{};        // bit 0=left paddle, bit 1=right paddle
    int8_t   gear{};           // -1=R, 0=N, 1..6, -128=unknown / layout unqualified
                               // DIAGNOSTIC ONLY — must NOT trigger vehicle reverse

    // === Freshness metadata ===
    uint32_t epoch{};          // USB transport epoch (non-zero when valid)
    uint32_t local_ms{};       // local timestamp of last successful feed()
    bool     valid{};          // false if: epoch==0, stale, invalidated, or decode failed
};

// ── Layout validation ────────────────────────────────────────────────────────

namespace detail {
// Returns true iff [a, a+aw) overlaps [b, b+bw).
inline bool range_overlaps(unsigned a, unsigned aw, unsigned b, unsigned bw) {
    return a < b + bw && b < a + aw;
}
} // namespace detail

// Returns true iff il is internally consistent and can be passed to WheelDecoder.
// Does NOT imply physical qualification (DEV-08).
inline bool valid_input_layout(const InputLayout& il) {
    if (!valid_layout(il.base)) return false;

    if (il.has_shifter) {
        if (il.shifter_button_count == 0 || il.shifter_button_count > 8)
            return false;
        const unsigned min_off = il.base.has_report_id ? 8u : 0u;
        if (il.shifter_buttons < min_off) return false;
        if (unsigned(il.shifter_buttons) + il.shifter_button_count >
            unsigned(il.base.bytes) * 8u)
            return false;
        // Must not overlap any base field.
        const struct { unsigned off, len; } base_fields[] = {
            {il.base.steering,    14u},
            {il.base.accelerator,  8u},
            {il.base.brake,        8u},
            {il.base.clutch,       8u},
            {il.base.hat,          4u},
            {il.base.buttons, unsigned(il.base.button_count)},
        };
        for (auto& f : base_fields)
            if (detail::range_overlaps(
                    il.shifter_buttons, il.shifter_button_count, f.off, f.len))
                return false;
    }

    if (il.has_paddles) {
        if (il.paddle_left_bit  >= il.base.button_count) return false;
        if (il.paddle_right_bit >= il.base.button_count) return false;
        if (il.paddle_left_bit  == il.paddle_right_bit)  return false;
    }

    return true;
}

// ── WheelDecoder ─────────────────────────────────────────────────────────────

class WheelDecoder {
public:
    // layout must be validated externally (DEV-08 gate); no silent default.
    // Passing an invalid layout causes every feed() call to return false.
    explicit WheelDecoder(const InputLayout& layout)
        : layout_(layout) {}

    // Decode one USB HID report into the internal WheelState.
    //
    // Returns false (and leaves state_.valid=false) if:
    //   • data is null or length != layout.base.bytes
    //   • report ID mismatch
    //   • VID/PID not G27 native (0x046D / 0xC29B)
    //   • epoch == 0  (transport not initialised)
    //   • layout does not pass valid_input_layout()
    //   • hat value out of range [0..8]
    //
    // On success state_.valid is set and local_ms/epoch are updated.
    bool feed(uint32_t epoch, const uint8_t* data, size_t len, uint32_t now_ms);

    // Invalidate current state: signals USB disconnect, epoch change, or error.
    // Subsequent fresh() calls return false until feed() succeeds again.
    void invalidate();

    // Current wheel state.  Always check fresh() (or state_.valid) before using
    // any value for control decisions.
    const WheelState& state() const { return state_; }

    // Returns true iff state is valid and (now_ms - state_.local_ms) <= max_age_ms.
    // Handles uint32_t wraparound correctly.
    bool fresh(uint32_t now_ms, uint32_t max_age_ms = 100) const;

private:
    // Normalise 14-bit raw steering → -1000..1000.
    // Formula: (raw / 16383.0 - 0.5) * 2000, integer arithmetic, clamped.
    // HYPOTHESIS: polarity (which direction is positive) requires DEV-08 to confirm.
    static int16_t  normalize_steering(uint16_t raw);

    // Normalise inverted 8-bit pedal: 255=released→0, 0=fully pressed→1000.
    // Formula: (255 - raw) * 1000 / 255
    // HYPOTHESIS: pedal inversion confirmed from hid-lg4ff public docs, DEV-08 to verify.
    static uint16_t normalize_pedal(uint8_t raw);

    // Decode gear position from shifter bitmask.
    // HYPOTHESIS: bit layout (which bit = which gear) requires DEV-08 validation.
    // Returns -128 if has_shifter==false (layout unqualified / no shifter block).
    static int8_t   decode_gear(uint8_t shifter_mask, bool has_shifter);

    InputLayout layout_;
    WheelState  state_{};
};

// ── Inline implementations ───────────────────────────────────────────────────

inline bool WheelDecoder::feed(uint32_t epoch,
                               const uint8_t* data, size_t len,
                               uint32_t now_ms) {
    state_.valid = false;

    // Epoch 0 means the USB transport has not established a session yet.
    if (epoch == 0) return false;

    // Validate layout (cheap check: catches misconfigured callers early).
    if (!valid_input_layout(layout_)) return false;

    // Decode the base raw report (checks VID/PID, length, report ID, hat range).
    Raw raw{};
    if (!decode(0x046d, 0xc29b, layout_.base, data, len, raw)) return false;

    // ── Normalise MVP driving axes ──
    state_.steering    = normalize_steering(raw.steering);
    state_.accelerator = normalize_pedal(raw.accelerator);
    state_.brake       = normalize_pedal(raw.brake);

    // ── Diagnostic-only axes ──
    state_.clutch         = normalize_pedal(raw.clutch);  // diagnostic only
    state_.hat            = raw.hat;
    state_.wheel_buttons  = raw.buttons;

    // ── Paddle decoding (diagnostic, used for navigation) ──
    state_.paddles = 0;
    if (layout_.has_paddles) {
        if ((raw.buttons >> layout_.paddle_left_bit)  & 1u) state_.paddles |= 0x01u;
        if ((raw.buttons >> layout_.paddle_right_bit) & 1u) state_.paddles |= 0x02u;
    }

    // ── Shifter decoding (diagnostic only, no vehicle reverse) ──
    state_.shifter_buttons = 0;
    if (layout_.has_shifter) {
        state_.shifter_buttons = static_cast<uint8_t>(
            bits(data, layout_.shifter_buttons, layout_.shifter_button_count));
    }
    // Gear is diagnostic: not forwarded to traction command path.
    state_.gear = decode_gear(state_.shifter_buttons, layout_.has_shifter);

    // ── Metadata ──
    state_.epoch    = epoch;
    state_.local_ms = now_ms;
    state_.valid    = true;
    return true;
}

inline void WheelDecoder::invalidate() {
    state_      = WheelState{};
    // layout_ is preserved: the caller may feed() again with the same layout.
}

inline bool WheelDecoder::fresh(uint32_t now_ms, uint32_t max_age_ms) const {
    if (!state_.valid) return false;
    // Intentional unsigned wraparound: handles 32-bit ms rollover correctly.
    uint32_t age = now_ms - state_.local_ms;
    return age <= max_age_ms;
}

inline int16_t WheelDecoder::normalize_steering(uint16_t raw) {
    // HYPOTHESIS: physical left/right vs raw value direction — DEV-08 to confirm.
    // Integer equivalent of (raw / 16383.0 - 0.5) * 2000.
    int32_t v = static_cast<int32_t>(raw) * 2000 / 16383 - 1000;
    if (v < -1000) v = -1000;
    if (v >  1000) v =  1000;
    return static_cast<int16_t>(v);
}

inline uint16_t WheelDecoder::normalize_pedal(uint8_t raw) {
    // HYPOTHESIS: inverted pedal confirmed from hid-lg4ff public docs.
    // 255 = released → 0 ; 0 = fully pressed → 1000.
    return static_cast<uint16_t>((255u - uint16_t(raw)) * 1000u / 255u);
}

inline int8_t WheelDecoder::decode_gear(uint8_t shifter_mask, bool has_shifter) {
    // DIAGNOSTIC ONLY — gear position must NOT command vehicle reverse.
    // HYPOTHESIS: bit encoding (gears 1..6, reverse) requires DEV-08 validation.
    if (!has_shifter) return -128;   // layout has no shifter block
    // Bits 0..5 → gears 1..6 ; bit 6 → reverse.
    // HYPOTHESIS: bit assignment — DEV-08 physical validation required.
    for (int g = 0; g < 6; ++g)
        if (shifter_mask & (1u << g)) return static_cast<int8_t>(g + 1);
    if (shifter_mask & (1u << 6)) return -1;  // reverse
    return 0; // neutral
}

// ── DocumentedLayout implementation ─────────────────────────────────────────

inline InputLayout DocumentedLayout::make_candidate() {
    // ALL offsets below are HYPOTHESES derived from public driver documentation.
    // None has been validated by a physical G27 USB capture.  DEV-08 required.
    //
    // Report structure assumed (12 bytes, report ID 0x01):
    //   Byte  0     : report ID (0x01)                          — mandatory prefix
    //   Bits  8..21 : steering, 14 bits LSB-first               HYPOTHESIS
    //   Bits 22..23 : padding / reserved                        HYPOTHESIS
    //   Bits 24..31 : accelerator, 8 bits, inverted             HYPOTHESIS
    //   Bits 32..39 : brake,       8 bits, inverted             HYPOTHESIS
    //   Bits 40..47 : clutch,      8 bits, inverted             HYPOTHESIS
    //   Bits 48..51 : hat switch,  4 bits (0..7 dir, 8=centre)  HYPOTHESIS
    //   Bits 52..75 : wheel button block, 24 bits               HYPOTHESIS
    //                 (11 actual buttons + paddles + reserved — exact mapping HYPOTHESIS)
    //   Bits 76..83 : shifter button block, 8 bits              HYPOTHESIS
    //                 (bits 0..5 = gears 1..6, bit 6 = reverse — HYPOTHESIS)
    //   Bits 84..95 : padding / reserved                        HYPOTHESIS
    //
    // Source references (not copied, only protocol facts):
    //   • Linux drivers/hid/hid-lg4ff.c (GPL-2.0)
    //   • berarma/new-lg4ff (GPL-2.0) — audit DEV-05
    //   • sonik-br/lgff_wheel_adapter

    Layout base{};
    base.bytes         = 12;    // HYPOTHESIS: 1 report-ID + 11 data bytes
    base.report_id     = 0x01;  // HYPOTHESIS: requires DEV-08 physical validation
    base.has_report_id = true;
    base.steering      = 8;     // HYPOTHESIS: requires DEV-08 physical validation
    base.accelerator   = 24;    // HYPOTHESIS: requires DEV-08 physical validation
    base.brake         = 32;    // HYPOTHESIS: requires DEV-08 physical validation
    base.clutch        = 40;    // HYPOTHESIS: requires DEV-08 physical validation
    base.hat           = 48;    // HYPOTHESIS: requires DEV-08 physical validation
    base.buttons       = 52;    // HYPOTHESIS: requires DEV-08 physical validation
    base.button_count  = 24;    // HYPOTHESIS: 24 bits covers bits 52..75

    InputLayout il{};
    il.base = base;

    // Shifter button block
    // HYPOTHESIS: requires DEV-08 physical validation
    il.has_shifter          = true;
    il.shifter_buttons      = 76;  // HYPOTHESIS: requires DEV-08 physical validation
    il.shifter_button_count = 8;   // HYPOTHESIS: 8 bits (4 active + 4 reserved)

    // Paddle positions inside the wheel-button bitmap
    // HYPOTHESIS: requires DEV-08 physical validation
    il.has_paddles      = true;
    il.paddle_left_bit  = 11;  // HYPOTHESIS: bit 11 of wheel_buttons = left paddle
    il.paddle_right_bit = 12;  // HYPOTHESIS: bit 12 of wheel_buttons = right paddle

    return il;
}

inline const char* DocumentedLayout::provenance() {
    return "Hypothetical G27 layout: derived from hid-lg4ff.c (GPL, not copied), "
           "berarma/new-lg4ff README (audit DEV-05), sonik-br/lgff_wheel_adapter. "
           "ALL OFFSETS UNCONFIRMED — DEV-08 physical USB capture required.";
}

} // namespace rc::g27
