#pragma once

#include "contracts/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace rc::g29 {

inline constexpr std::uint16_t kVendorLogitech = 0x046Du;
inline constexpr std::uint16_t kPidCompat = 0xC294u;
inline constexpr std::uint16_t kBcdCompat = 0x1350u;
inline constexpr std::uint16_t kPidNative = 0xC24Fu;
inline constexpr std::uint16_t kBcdNative = 0x6400u;

inline constexpr std::uint8_t kNativeInterface = 0;
inline constexpr std::uint8_t kEndpointIn = 0x81u;
inline constexpr std::uint8_t kEndpointOut = 0x01u;
inline constexpr std::size_t kNativeReportBytes = 12;
inline constexpr std::size_t kHidDescriptorBytes = 123;
inline constexpr std::uint8_t kDpadNeutral = 8;

struct RawReport {
  std::uint8_t dpad{};                 // bits 0..3 (8 = neutre, 0..7 = directions)
  std::uint32_t buttons_mask{};        // bits 4..28 (25 boutons HID bruts)
  std::uint16_t steering_le16{};       // octets 4..5 (0..65535, qualification 24V requise)
  std::array<std::uint8_t, 3> pedals{}; // octets 6..8 (255 = repos, 0 = enfonce, affectation a confirmer)
  std::array<std::uint8_t, 3> vendor{}; // octets 9..11 (ex: 0x80, 0x80, 0x10)

  bool dpad_is_neutral() const { return dpad == kDpadNeutral; }
  bool dpad_is_valid() const { return dpad <= kDpadNeutral; }
};

struct QualificationFlags {
  bool steering_qualified{false};
  bool pedals_qualified{false};
  bool buttons_qualified{false};
};

// Decode un rapport HID natif G29 (12 octets sans Report ID).
// Retourne std::nullopt si la longueur est invalide (!= 12) ou si bytes == nullptr.
inline std::optional<RawReport> decode_native_report(const std::uint8_t* bytes, std::size_t len) {
  if (!bytes || len != kNativeReportBytes) return std::nullopt;

  RawReport r{};
  const std::uint32_t word0 =
      static_cast<std::uint32_t>(bytes[0]) |
      (static_cast<std::uint32_t>(bytes[1]) << 8) |
      (static_cast<std::uint32_t>(bytes[2]) << 16) |
      (static_cast<std::uint32_t>(bytes[3]) << 24);

  r.dpad = static_cast<std::uint8_t>(word0 & 0x0Fu);
  r.buttons_mask = (word0 >> 4) & 0x01FFFFFFu; // 25 bits (bits 4..28), padding 29..31 ignore
  r.steering_le16 = static_cast<std::uint16_t>(
      static_cast<std::uint16_t>(bytes[4]) |
      (static_cast<std::uint16_t>(bytes[5]) << 8));
  r.pedals = {bytes[6], bytes[7], bytes[8]};
  r.vendor = {bytes[9], bytes[10], bytes[11]};
  return r;
}

// Normalise une pedale G29 (255 = repos, 0 = enfonce) vers 0..1000 permille.
constexpr std::uint16_t pedal_byte_to_permille(std::uint8_t raw_inverted) {
  return static_cast<std::uint16_t>((static_cast<std::uint32_t>(255u - raw_inverted) * 1000u) / 255u);
}

// Convertit un rapport brut en WheelInput sans jamais inventer de qualification.
// Tant que la qualification physique complete n'est pas acquise, valid reste false (pas d'ARM/FFB).
inline contracts::WheelInput to_wheel_input(
    const RawReport& raw,
    std::uint32_t received_ms,
    std::uint32_t input_epoch,
    QualificationFlags qual = {}) {
  contracts::WheelInput out{};
  out.received_ms = received_ms;
  out.input_epoch = input_epoch;
  out.raw_axes_valid = true;
  out.raw_axes = {
      static_cast<std::int32_t>(raw.steering_le16),
      static_cast<std::int32_t>(raw.pedals[0]),
      static_cast<std::int32_t>(raw.pedals[1])
  };
  out.valid = qual.steering_qualified && qual.pedals_qualified && qual.buttons_qualified;
  return out;
}

} // namespace rc::g29
