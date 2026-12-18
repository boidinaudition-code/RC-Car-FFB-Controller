#pragma once
#include <array>
#include <cstdint>
namespace rc::g27 {
// Seven-byte protocol payloads only; no USB writer or permission to actuate.
using Payload = std::array<std::uint8_t,7>;
constexpr Payload stop_all() { return {0xf3,0,0,0,0,0,0}; }
constexpr Payload autocenter_off() { return {0xf5,0,0,0,0,0,0}; }
constexpr Payload constant_force(int level) {
    // Signed protocol units, not a physical torque or a safety limit.
    if(level==0) return {0x13,0,0,0,0,0,0};
    const int bounded=level < -128 ? -128 : (level > 127 ? 127 : level);
    return {0x11,0x08,static_cast<std::uint8_t>(128+bounded),0x80,0,0,0};
}
constexpr bool range(unsigned degrees, Payload& out) {
    out={};
    if(degrees<40 || degrees>900) return false;
    out={0xf8,0x81,static_cast<std::uint8_t>(degrees&255u),
         static_cast<std::uint8_t>(degrees>>8),0,0,0};
    return true;
}
// Only after independent G29 identity proof in compatibility mode.
// G29 mode selector byte is 0x05 (G27 uses 0x04). Both share the 0xf8/0x0a preamble.
// HYPOTHESIS: verify sequence against DEV-08 physical G29 USB capture.
// Source: documented protocol facts from new-lg4ff/hid-lg4ff.c (GPL, not copied).
constexpr std::array<Payload,2> native_mode() {
    return {{{0xf8,0x0a,0,0,0,0,0},{0xf8,0x09,0x05,0x01,0,0,0}}};
}
}
