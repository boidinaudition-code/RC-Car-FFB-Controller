#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace rc::cyd_ui {
inline constexpr int kWidth=320, kHeight=240, kStripeRows=8;
inline constexpr int kStripeCount=kHeight/kStripeRows;
using Color=std::uint16_t;
using StripeBuffer=std::array<Color,kWidth*kStripeRows>;
constexpr Color rgb565(unsigned r,unsigned g,unsigned b) {
  return static_cast<Color>(((r&248u)<<8)|((g&252u)<<3)|(b>>3));
}
std::uint32_t hash_stripe(const StripeBuffer& stripe);
} // namespace rc::cyd_ui
