#include "cyd_ui/canvas.hpp"
namespace rc::cyd_ui {
std::uint32_t hash_stripe(const StripeBuffer& stripe) {
  std::uint32_t h = 2166136261u;
  for (const auto px : stripe) {
    h ^= static_cast<std::uint32_t>(px & 0xffu);
    h *= 16777619u;
    h ^= static_cast<std::uint32_t>(px >> 8);
    h *= 16777619u;
  }
  return h;
}

} // namespace rc::cyd_ui
