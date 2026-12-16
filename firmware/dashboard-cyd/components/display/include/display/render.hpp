#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include "contracts/types.hpp"
#include "wire/notice_route.hpp"

namespace rc::display {

inline constexpr int kWidth = 320, kHeight = 240, kStripeRows = 8;
using Color = std::uint16_t;
constexpr Color rgb565(unsigned r, unsigned g, unsigned b) {
  return static_cast<Color>(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | ((b & 0xf8u) >> 3));
}
inline constexpr Color kBackground = rgb565(16, 18, 22), kPanel = rgb565(28, 32, 38),
    kWhite = rgb565(243, 245, 247), kMuted = rgb565(160, 169, 181),
    kCyan = rgb565(80, 212, 237), kGreen = rgb565(82, 211, 145),
    kAmber = rgb565(255, 190, 96), kRed = rgb565(255, 104, 110);
inline constexpr std::string_view kUnknown = "--";

struct Rect { int x, y, w, h; };
inline constexpr Rect kBody{0, 29, kWidth, 187};
using StripeBuffer = std::array<Color, kWidth * kStripeRows>;

struct Number {
  std::array<char, 32> bytes{};
  std::uint8_t size{};
  std::string_view view() const { return {bytes.data(), size}; }
};
// L'unité n'est affichée que si la valeur est valide. Ne jamais tronquer le nombre.
Number integer(bool valid, std::int64_t value, std::string_view unit = {});

struct SnapshotView {
  // DEV-17 fournit le SNAPSHOT validé et frais (ou nullptr), et uniquement le
  // DIAG compatible, frais et corrélé. Les deux restent stables jusqu'au retour.
  const contracts::UiModel* snapshot{};
  const contracts::Diag* diag{};
  std::optional<wire::DatedNotice> notice{};
};
enum class UiMode : std::uint8_t { View, Edit, Subpage, Confirm, Fault };
struct View {
  const contracts::UiModel& snapshot;
  const contracts::Diag* const diag;
  contracts::Page page() const;
  UiMode mode() const { return static_cast<UiMode>(snapshot.ui_mode); }
};

struct StripeSink {
  void* context{};
  // Consommer ou copier avant de retourner (pas de rétention DMA). RGB565
  // natif, x=0, largeur 320, y inclusif, lignes en ordre croissant.
  bool (*write)(void*, int y, const Color*, std::size_t count){};
  // Optional display-lease v1 capability, see DEV-19-T05-lease-v1.md.
  // Must independently erase result body AND footer by deadline, suppress late
  // result stripes; no Runtime polling or packet required. nullptr fails closed.
  // Ordinary frame writes must retire a previous result lease without reviving it.
  // active=false retires/erases an old result before an ordinary/STOP frame.
  bool (*result_deadline)(void*, std::uint32_t deadline_ms, bool active){};
  // Independent pixel owner of (10,160,300,18), same clock as probe t0.
  // Accept a deadline only if visible and partially written notice pixels will
  // be erased by that time without another frame, including on write failure.
  // On replacement, refusal or nullopt: erase old pixels before disarming or
  // extending their deadline. Never publish expired stripes. Unsupported by
  // default (including target); return false if retirement is not guaranteed.
  bool (*notice_deadline)(void*, std::optional<std::uint64_t>){};
};
class Canvas;
// Appelé par bande : fonction pure de View, sans état mutable ni I/O.
using PageRenderer = void (*)(Canvas&, const View&);
// Index Page - 1 : Drive, Quick, Ffb, Telemetry, System. nullptr = indisponible.
using Pages = std::array<PageRenderer, 5>;
// true iff toutes les bandes ont été acceptées, PAS un UiStatus ni une preuve
// de disponibilité. Même entrée et mêmes pages => mêmes pixels.
bool render_frame(SnapshotView, const Pages&, StripeBuffer&, StripeSink);

class Canvas {
public:
  Canvas(const Canvas&) = delete;
  Canvas& operator=(const Canvas&) = delete;
  void fill(Rect, Color);
  // Ligne UTF-8 à chasse fixe, glyphes complets, échelle entière 1..8.
  // Coupure au dernier glyphe entier ; fenêtre et corps de page clipsés.
  void text(Rect, std::string_view, Color, unsigned scale = 1);

private:
  friend void render_preview_stripe(StripeBuffer&, int, unsigned);
  friend bool render_frame(SnapshotView, const Pages&, StripeBuffer&, StripeSink);
  Canvas(StripeBuffer& pixels, int y, Rect clip) : pixels_(pixels), y_(y), clip_(clip) {}
  StripeBuffer& pixels_;
  int y_;
  Rect clip_;
};

} // namespace rc::display
