#include "g29_input/g29_input.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using namespace rc::g29;

int main() {
  // 1. Longueurs invalides et pointeur nul
  {
    const std::array<std::uint8_t, 11> short_rep{};
    const std::array<std::uint8_t, 13> long_rep{};
    assert(!decode_native_report(nullptr, 12).has_value());
    assert(!decode_native_report(short_rep.data(), short_rep.size()).has_value());
    assert(!decode_native_report(long_rep.data(), long_rep.size()).has_value());
    assert(!decode_native_report(short_rep.data(), 0).has_value());
  }

  // 2. Rapport reel au repos observe lors des essais physiques du 2026-12-18 :
  // "080000000000ffffff808010"
  {
    const std::array<std::uint8_t, 12> idle{
        0x08, 0x00, 0x00, 0x00,
        0x00, 0x00,
        0xFF, 0xFF, 0xFF,
        0x80, 0x80, 0x10};
    const auto rep = decode_native_report(idle.data(), idle.size());
    assert(rep.has_value());
    assert(rep->dpad == kDpadNeutral);
    assert(rep->dpad_is_neutral());
    assert(rep->dpad_is_valid());
    assert(rep->buttons_mask == 0u);
    assert(rep->steering_le16 == 0u);
    assert((rep->pedals == std::array<std::uint8_t, 3>{255, 255, 255}));
    assert((rep->vendor == std::array<std::uint8_t, 3>{0x80, 0x80, 0x10}));

    // Sans qualification physique, valid DOIT rester false (pas d'ARM ni FFB)
    const auto wi = to_wheel_input(*rep, 1000, 1);
    assert(wi.raw_axes_valid);
    assert(!wi.valid);
  }

  // 3. Boutons (25 bits : bits 4..28), D-pad, padding bits 29..31 ignore, direction LE16, pedales inversees
  {
    // word0 = dpad(2) | (button0 << 4) | (button24 << 28) | (padding 0x7 << 29)
    const std::uint32_t w0 = 2u | (1u << 4) | (1u << 28) | (0x7u << 29);
    const std::array<std::uint8_t, 12> active{
        static_cast<std::uint8_t>(w0 & 0xFFu),
        static_cast<std::uint8_t>((w0 >> 8) & 0xFFu),
        static_cast<std::uint8_t>((w0 >> 16) & 0xFFu),
        static_cast<std::uint8_t>((w0 >> 24) & 0xFFu),
        0x34, 0x12, // steering LE16 = 0x1234
        0x00, 0x80, 0xFF, // pedale 0 enfoncee (0 -> 1000), pedale 1 mi-course (128), pedale 2 repos (255 -> 0)
        0x80, 0x80, 0x10};
    const auto rep = decode_native_report(active.data(), active.size());
    assert(rep.has_value());
    assert(rep->dpad == 2);
    assert(!rep->dpad_is_neutral());
    assert(rep->buttons_mask == ((1u << 0) | (1u << 24))); // padding bits 29..31 bien masques
    assert(rep->steering_le16 == 0x1234u);
    assert(pedal_byte_to_permille(rep->pedals[0]) == 1000u);
    assert(pedal_byte_to_permille(rep->pedals[2]) == 0u);
    assert(pedal_byte_to_permille(rep->pedals[1]) > 490u && pedal_byte_to_permille(rep->pedals[1]) < 510u);

    // Qualification partielle -> valid reste false
    assert(!to_wheel_input(*rep, 2000, 1, {true, false, true}).valid);
    // Qualification complete -> valid true
    assert(to_wheel_input(*rep, 2000, 1, {true, true, true}).valid);
  }

  return 0;
}
