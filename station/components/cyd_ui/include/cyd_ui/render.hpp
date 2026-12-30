#pragma once

#include "cyd_ui/canvas.hpp"
#include "contracts/types.hpp"
#include "wire/notice_route.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace rc::cyd_ui {

enum class UiMode : std::uint8_t { View = 0, Edit = 1, Subpage = 2, Confirm = 3, Fault = 4 };

struct SnapshotView {
  const contracts::UiModel* snapshot{};
  const contracts::Diag* diag{};
  std::optional<wire::DatedNotice> notice{};
  bool is_demo{};
  std::uint32_t cyd_version{};
};

struct View {
  const contracts::UiModel& snapshot;
  const contracts::Diag* const diag;
  bool is_demo{};
  std::uint32_t cyd_version{};

  contracts::Page page() const;
  UiMode mode() const { return static_cast<UiMode>(snapshot.ui_mode); }
};

struct StripeSink {
  void* context{};
  bool (*write)(void*, int y, const Color*, std::size_t count){};
  bool (*result_deadline)(void*, std::uint32_t deadline_ms, bool active){};
  bool (*notice_deadline)(void*, std::optional<std::uint64_t>){};
};

using StripeHashes = std::array<std::uint32_t, kStripeCount>;
using PageRenderer = void (*)(Canvas&, const View&);
using Pages = std::array<PageRenderer, 5>;

// Pages integrees du tableau de bord sportif 320x240.
Pages default_pages();

// Rendu complet de toutes les bandes.
bool render_frame(SnapshotView input, const Pages& pages, StripeBuffer& stripe, StripeSink sink);

// Rendu partiel : ne transmet que les bandes dont le hash a change (force_full pour tout redessiner).
bool render_frame_partial(SnapshotView input, const Pages& pages, StripeBuffer& stripe,
                          StripeSink sink, StripeHashes& prev_hashes, bool force_full = false);

} // namespace rc::cyd_ui
