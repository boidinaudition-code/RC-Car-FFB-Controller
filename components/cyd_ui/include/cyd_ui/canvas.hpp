#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rc::cyd_ui {

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 240;
inline constexpr int kStripeRows = 8;
inline constexpr int kStripeCount = kHeight / kStripeRows;

using Color = std::uint16_t;

constexpr Color rgb565(unsigned r, unsigned g, unsigned b) {
  return static_cast<Color>(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | ((b & 0xf8u) >> 3));
}

// Palette OEM sport (contraste eleve, fond anthracite)
inline constexpr Color kBackground = rgb565(16, 18, 22);   // #101216
inline constexpr Color kPanel      = rgb565(28, 32, 38);   // #1C2026
inline constexpr Color kPanelAlt   = rgb565(38, 43, 52);   // #262B34
inline constexpr Color kBorder     = rgb565(58, 65, 78);   // #3A414E
inline constexpr Color kWhite      = rgb565(243, 245, 247); // #F3F5F7
inline constexpr Color kMuted      = rgb565(160, 169, 181); // #A0A9B5
inline constexpr Color kCyan       = rgb565(80, 212, 237);  // #50D4ED
inline constexpr Color kGreen      = rgb565(82, 211, 145);  // #52D391
inline constexpr Color kAmber      = rgb565(255, 190, 96);  // #FFBE60
inline constexpr Color kRed        = rgb565(255, 104, 110); // #FF686E

inline constexpr std::string_view kUnknown = "--";

struct Rect {
  int x{};
  int y{};
  int w{};
  int h{};
};

inline constexpr Rect kScreen{0, 0, kWidth, kHeight};
inline constexpr Rect kHeader{0, 0, kWidth, 28};
inline constexpr Rect kBody{0, 29, kWidth, 187};
inline constexpr Rect kFooter{0, 217, kWidth, 23};

using StripeBuffer = std::array<Color, kWidth * kStripeRows>;

struct Number {
  std::array<char, 32> bytes{};
  std::uint8_t size{};
  std::string_view view() const { return {bytes.data(), size}; }
};

// Formatage deterministe sans allocation dynamique.
Number integer(bool valid, std::int64_t value, std::string_view unit = {});
Number fixed_tenths(bool valid, std::int64_t tenths, std::string_view unit = {});
Number fixed_hundredths(bool valid, std::int64_t hundredths, std::string_view unit = {});
Number battery_volts(bool valid, std::uint16_t mv);
Number version_str(bool valid, std::uint32_t ver);

class Canvas {
public:
  Canvas(StripeBuffer& pixels, int y, Rect clip)
      : pixels_(pixels), y_(y), clip_(clip) {}
  Canvas(const Canvas&) = delete;
  Canvas& operator=(const Canvas&) = delete;

  void fill(Rect r, Color color);
  void stroke_rect(Rect r, Color color, int thickness = 1);
  void hline(int x, int y, int w, Color color);
  void vline(int x, int y, int h, Color color);

  // Ligne UTF-8 a chasse fixe, glyphes complets, echelle entiere 1..8.
  void text(Rect box, std::string_view str, Color color, unsigned scale = 1);
  void text_right(Rect box, std::string_view str, Color color, unsigned scale = 1);

  // Barre unidirectionnelle 0..max_val
  void bar(Rect r, std::int32_t value, std::int32_t max_val, Color fill_color,
           Color bg_color = kPanelAlt, Color border_color = kBorder);

  // Barre signee centree -max_abs..+max_abs
  void signed_bar(Rect r, std::int32_t value, std::int32_t max_abs, Color pos_color,
                  Color neg_color, Color bg_color = kPanelAlt, Color border_color = kBorder);

  int stripe_y() const { return y_; }
  Rect clip() const { return clip_; }

private:
  StripeBuffer& pixels_;
  int y_;
  Rect clip_;
};

// Calcule un hash FNV-1a 32 bits d'une bande pour le rafraichissement partiel.
std::uint32_t hash_stripe(const StripeBuffer& stripe);

} // namespace rc::cyd_ui
