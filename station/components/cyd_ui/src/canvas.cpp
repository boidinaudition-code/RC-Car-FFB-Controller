#include "cyd_ui/canvas.hpp"

#include <algorithm>
#include <charconv>

namespace rc::cyd_ui {
namespace {
using Glyph = std::array<std::uint8_t, 9>;
// Police bitmap originale, capitales 5x7, une ligne d'accent et une de cedille.
constexpr Glyph kLetters[] = {
  {0,14,17,17,31,17,17,17}, {0,30,17,17,30,17,17,30}, {0,14,17,16,16,16,17,14},
  {0,30,17,17,17,17,17,30}, {0,31,16,16,30,16,16,31}, {0,31,16,16,30,16,16,16},
  {0,14,17,16,23,17,17,15}, {0,17,17,17,31,17,17,17}, {0,31,4,4,4,4,4,31},
  {0,7,2,2,2,2,18,12}, {0,17,18,20,24,20,18,17}, {0,16,16,16,16,16,16,31},
  {0,17,27,21,21,17,17,17}, {0,17,25,21,19,17,17,17}, {0,14,17,17,17,17,17,14},
  {0,30,17,17,30,16,16,16}, {0,14,17,17,17,21,18,13}, {0,30,17,17,30,20,18,17},
  {0,15,16,16,14,1,1,30}, {0,31,4,4,4,4,4,4}, {0,17,17,17,17,17,17,14},
  {0,17,17,17,17,17,10,4}, {0,17,17,17,21,21,27,17}, {0,17,17,10,4,10,17,17},
  {0,17,17,10,4,4,4,4}, {0,31,1,2,4,8,16,31}
};
constexpr Glyph kDigits[] = {
  {0,14,17,19,21,25,17,14}, {0,4,12,4,4,4,4,14}, {0,14,17,1,2,4,8,31},
  {0,30,1,1,14,1,1,30}, {0,2,6,10,18,31,2,2}, {0,31,16,16,30,1,1,30},
  {0,14,16,16,30,17,17,14}, {0,31,1,2,4,8,8,8}, {0,14,17,17,14,17,17,14},
  {0,14,17,17,15,1,1,14}
};
constexpr Glyph kLower[] = {
  {0,0,0,14,1,15,17,15}, {0,16,16,30,17,17,17,30}, {0,0,0,14,16,16,17,14},
  {0,1,1,15,17,17,17,15}, {0,0,0,14,17,31,16,14}, {0,6,9,8,28,8,8,8},
  {0,0,0,15,17,17,15,1,14}, {0,16,16,30,17,17,17,17}, {0,4,0,12,4,4,4,14},
  {0,2,0,6,2,2,2,18,12}, {0,16,16,18,20,24,20,18}, {0,12,4,4,4,4,4,14},
  {0,0,0,26,21,21,21,21}, {0,0,0,30,17,17,17,17}, {0,0,0,14,17,17,17,14},
  {0,0,0,30,17,17,30,16,16}, {0,0,0,15,17,17,15,1,1}, {0,0,0,22,25,16,16,16},
  {0,0,0,15,16,14,1,30}, {0,8,8,28,8,8,9,6}, {0,0,0,17,17,17,19,13},
  {0,0,0,17,17,17,10,4}, {0,0,0,17,17,21,21,10}, {0,0,0,17,10,4,10,17},
  {0,0,0,17,17,17,15,1,14}, {0,0,0,31,2,4,8,31}
};

Glyph glyph(char32_t c) {
  if (c >= U'a' && c <= U'z') return kLower[c - U'a'];
  if (c >= U'A' && c <= U'Z') return kLetters[c - U'A'];
  if (c >= U'0' && c <= U'9') return kDigits[c - U'0'];
  const auto accent = [](char base, std::uint8_t mark) {
    const bool lower = base >= 'a' && base <= 'z';
    auto g = lower ? kLower[base - 'a'] : kLetters[base - 'A'];
    g[lower && g[1] == 0 ? 1 : 0] = mark;
    return g;
  };
  switch (c) {
    case U'À': return accent('A', 8); case U'à': return accent('a', 8);
    case U'Â': return accent('A', 10); case U'â': return accent('a', 10);
    case U'É': return accent('E', 2); case U'é': return accent('e', 2);
    case U'È': return accent('E', 8); case U'è': return accent('e', 8);
    case U'Ê': return accent('E', 10); case U'ê': return accent('e', 10);
    case U'Ë': return accent('E', 17); case U'ë': return accent('e', 17);
    case U'Î': return accent('I', 10); case U'î': return {0,10,0,12,4,4,4,14};
    case U'Ï': return accent('I', 17); case U'ï': return {0,10,0,12,4,4,4,14};
    case U'Ô': return accent('O', 10); case U'ô': return accent('o', 10);
    case U'Ù': return accent('U', 8); case U'ù': return accent('u', 8);
    case U'Û': return accent('U', 10); case U'û': return accent('u', 10);
    case U'Ç': return {0,14,17,16,16,16,17,14,6};
    case U'ç': return {0,0,0,14,16,16,17,14,6};
    case U' ': return {};
    case U'-': case U'−': case U'—': return {0,0,0,0,14};
    case U'+': return {0,0,0,4,14,4};
    case U'/': return {0,1,1,2,4,8,16,16};
    case U'%': return {0,25,25,2,4,8,19,19};
    case U'.': return {0,0,0,0,0,0,4,4};
    case U',': return {0,0,0,0,0,0,4,4,8};
    case U':': return {0,0,4,4,0,4,4};
    case U'!': return {0,4,4,4,4,4,0,4};
    case U'°': return {0,6,9,6};
    case U'²': return {0,6,1,2,7};
    case U'·': return {0,0,0,0,4};
    case U'\'': case U'’': return {0,4,4,8};
    case U'(': return {0,2,4,8,8,8,4,2};
    case U')': return {0,8,4,2,2,2,4,8};
    case U'[': return {0,14,8,8,8,8,8,14};
    case U']': return {0,14,2,2,2,2,2,14};
    case U'<': return {0,0,2,4,8,4,2};
    case U'>': return {0,0,8,4,2,4,8};
    case U'=': return {0,0,0,14,0,14};
    case U'_': return {0,0,0,0,0,0,0,31};
    case U'|': return {0,4,4,4,4,4,4,4};
    default: return {0,14,17,1,2,4,0,4};
  }
}

char32_t pop_codepoint(std::string_view& text) {
  const auto lead = static_cast<unsigned char>(text.front());
  text.remove_prefix(1);
  if (lead < 0x80) return lead;
  const unsigned n = lead >= 0xc2 && lead <= 0xdf ? 1 :
                     lead >= 0xe0 && lead <= 0xef ? 2 :
                     lead >= 0xf0 && lead <= 0xf4 ? 3 : 0;
  if (n == 0 || text.size() < n) return U'?';
  char32_t result = lead & (0x7fu >> (n + 1));
  for (unsigned i = 0; i < n; ++i) {
    const auto byte = static_cast<unsigned char>(text[i]);
    if ((byte & 0xc0) != 0x80) return U'?';
    result = (result << 6) | (byte & 0x3f);
  }
  text.remove_prefix(n);
  if ((n == 2 && result < 0x800) || (n == 3 && result < 0x10000) ||
      (result >= 0xd800 && result <= 0xdfff) || result > 0x10ffff) return U'?';
  return result;
}

int count_codepoints(std::string_view text) {
  int n = 0;
  while (!text.empty() && n < kWidth) {
    pop_codepoint(text);
    ++n;
  }
  return n;
}

Number set_unknown(std::string_view unit = {}) {
  Number result{};
  auto* last = std::copy(kUnknown.begin(), kUnknown.end(), result.bytes.begin());
  auto* const end = result.bytes.data() + result.bytes.size();
  if (!unit.empty() && unit.size() <= static_cast<std::size_t>(end - last)) {
    last = std::copy(unit.begin(), unit.end(), last);
  }
  result.size = static_cast<std::uint8_t>(last - result.bytes.data());
  return result;
}

} // namespace

Number integer(bool valid, std::int64_t value, std::string_view unit) {
  if (!valid) return set_unknown();
  Number result{};
  auto* const end = result.bytes.data() + result.bytes.size();
  const auto number = std::to_chars(result.bytes.data(), end, value);
  auto* last = number.ptr;
  if (!unit.empty() && unit.size() <= static_cast<std::size_t>(end - last)) {
    last = std::copy(unit.begin(), unit.end(), last);
  }
  result.size = static_cast<std::uint8_t>(last - result.bytes.data());
  return result;
}

Number fixed_tenths(bool valid, std::int64_t tenths, std::string_view unit) {
  if (!valid) return set_unknown();
  Number result{};
  auto* p = result.bytes.data();
  auto* const end = p + result.bytes.size();
  if (tenths < 0) {
    *p++ = '-';
    tenths = -tenths;
  }
  const auto whole = tenths / 10;
  const auto frac = tenths % 10;
  const auto res = std::to_chars(p, end, whole);
  p = res.ptr;
  if (p + 2 <= end) {
    *p++ = '.';
    *p++ = static_cast<char>('0' + frac);
  }
  if (!unit.empty() && unit.size() <= static_cast<std::size_t>(end - p)) {
    p = std::copy(unit.begin(), unit.end(), p);
  }
  result.size = static_cast<std::uint8_t>(p - result.bytes.data());
  return result;
}

Number fixed_hundredths(bool valid, std::int64_t hundredths, std::string_view unit) {
  // Arrondi a 1 decimale (ex: centi-m/s^2 -> m/s^2)
  if (!valid) return set_unknown();
  const std::int64_t tenths = (hundredths >= 0) ? (hundredths + 5) / 10 : (hundredths - 5) / 10;
  return fixed_tenths(true, tenths, unit);
}

Number battery_volts(bool valid, std::uint16_t mv) {
  if (!valid || mv == 0xffffu) return set_unknown(" V");
  const std::int64_t tenths = (static_cast<std::int64_t>(mv) + 50) / 100;
  return fixed_tenths(true, tenths, " V");
}

Number version_str(bool valid, std::uint32_t ver) {
  if (!valid || ver == 0) return set_unknown();
  const unsigned major = (ver >> 24) & 0xffu;
  const unsigned minor = (ver >> 16) & 0xffu;
  const unsigned patch = ver & 0xffffu;
  Number result{};
  auto* p = result.bytes.data();
  auto* const end = p + result.bytes.size();
  p = std::to_chars(p, end, major).ptr;
  if (p < end) *p++ = '.';
  p = std::to_chars(p, end, minor).ptr;
  if (p < end) *p++ = '.';
  p = std::to_chars(p, end, patch).ptr;
  result.size = static_cast<std::uint8_t>(p - result.bytes.data());
  return result;
}

void Canvas::fill(Rect r, Color color) {
  if (r.w <= 0 || r.h <= 0) return;
  const int left = std::max(r.x, clip_.x);
  const int top = std::max({r.y, y_, clip_.y});
  const auto right = std::min<std::int64_t>(std::int64_t(r.x) + r.w, clip_.x + clip_.w);
  const auto bottom = std::min<std::int64_t>(std::int64_t(r.y) + r.h,
                                            std::min(y_ + kStripeRows, clip_.y + clip_.h));
  if (left >= right || top >= bottom) return;
  for (int row = top; row < bottom; ++row) {
    std::fill_n(pixels_.begin() + (row - y_) * kWidth + left, right - left, color);
  }
}

void Canvas::stroke_rect(Rect r, Color color, int thickness) {
  if (r.w <= 0 || r.h <= 0 || thickness <= 0) return;
  fill({r.x, r.y, r.w, thickness}, color);
  fill({r.x, r.y + r.h - thickness, r.w, thickness}, color);
  fill({r.x, r.y, thickness, r.h}, color);
  fill({r.x + r.w - thickness, r.y, thickness, r.h}, color);
}

void Canvas::hline(int x, int y, int w, Color color) {
  fill({x, y, w, 1}, color);
}

void Canvas::vline(int x, int y, int h, Color color) {
  fill({x, y, 1, h}, color);
}

void Canvas::text(Rect box, std::string_view str, Color color, unsigned scale) {
  if (scale == 0 || scale > 8) return;
  const int s = static_cast<int>(scale), height = 9 * s, width = 5 * s;
  if (box.h < height || box.w < width || box.y >= y_ + kStripeRows ||
      std::int64_t(box.y) + height <= y_ || box.y < clip_.y ||
      std::int64_t(box.y) + height > clip_.y + clip_.h) return;
  const auto right = std::min<std::int64_t>(std::int64_t(box.x) + box.w, clip_.x + clip_.w);
  std::int64_t x = box.x;
  for (int i = 0; i < kWidth && !str.empty() && x + width <= right; ++i, x += 6 * s) {
    const auto code = pop_codepoint(str);
    if (x < clip_.x) continue;
    const auto g = glyph(code);
    for (int row = 0; row < 9; ++row) {
      const int y = box.y + row * s;
      if (y >= y_ + kStripeRows || y + s <= y_) continue;
      for (int col = 0; col < 5; ++col) {
        if (g[row] & (16u >> col)) fill({static_cast<int>(x) + col * s, y, s, s}, color);
      }
    }
  }
}

void Canvas::text_right(Rect box, std::string_view str, Color color, unsigned scale) {
  if (scale == 0 || scale > 8) return;
  const int count = count_codepoints(str);
  if (count <= 0) return;
  const int s = static_cast<int>(scale);
  const int text_w = count * 6 * s - s;
  const int start_x = (text_w < box.w) ? (box.x + box.w - text_w) : box.x;
  text({start_x, box.y, box.w - (start_x - box.x), box.h}, str, color, scale);
}

void Canvas::bar(Rect r, std::int32_t value, std::int32_t max_val, Color fill_color,
                 Color bg_color, Color border_color) {
  if (r.w < 4 || r.h < 4) return;
  fill(r, bg_color);
  stroke_rect(r, border_color, 1);
  if (max_val <= 0 || value <= 0) return;
  const std::int32_t clamped = std::min(value, max_val);
  const int inner_w = r.w - 2;
  const int fill_w = static_cast<int>(static_cast<std::int64_t>(clamped) * inner_w / max_val);
  if (fill_w > 0) {
    fill({r.x + 1, r.y + 1, fill_w, r.h - 2}, fill_color);
  }
}

void Canvas::signed_bar(Rect r, std::int32_t value, std::int32_t max_abs, Color pos_color,
                        Color neg_color, Color bg_color, Color border_color) {
  if (r.w < 6 || r.h < 4) return;
  fill(r, bg_color);
  stroke_rect(r, border_color, 1);
  const int mid_x = r.x + r.w / 2;
  if (max_abs > 0 && value != 0) {
    const std::int32_t clamped = std::clamp(value, -max_abs, max_abs);
    const int half_w = (r.w - 2) / 2;
    if (clamped > 0) {
      // Convention du CYD (docs/ecran.md) : les valeurs positives vont vers la gauche.
      const int w = static_cast<int>(static_cast<std::int64_t>(clamped) * half_w / max_abs);
      if (w > 0) fill({mid_x - w, r.y + 1, w, r.h - 2}, pos_color);
    } else {
      const int w = static_cast<int>(static_cast<std::int64_t>(-clamped) * half_w / max_abs);
      if (w > 0) fill({mid_x + 1, r.y + 1, w, r.h - 2}, neg_color);
    }
  }
  vline(mid_x, r.y + 1, r.h - 2, kMuted);
}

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
