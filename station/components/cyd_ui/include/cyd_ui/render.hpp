#pragma once

#include "cyd_ui/canvas.hpp"
#include "contracts/types.hpp"
#include "wire/notice_route.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace rc::cyd_ui {

struct SnapshotView {
  const contracts::UiModel* snapshot{};
  const contracts::Diag* diag{};
  std::optional<wire::DatedNotice> notice{};
  bool is_demo{};
  std::uint32_t cyd_version{};
};

struct StripeSink {
  void* context{};
  bool (*write)(void*, int y, const Color*, std::size_t count){};
  bool (*result_deadline)(void*, std::uint32_t deadline_ms, bool active){};
  bool (*notice_deadline)(void*, std::optional<std::uint64_t>){};
};

using StripeHashes = std::array<std::uint32_t, kStripeCount>;
using Pages=void (*)(const contracts::Dashboard&, int, StripeBuffer&);
// Pages integrees du tableau de bord sportif 320x240.
Pages default_pages();

// Rendu complet de toutes les bandes.
bool render_frame(SnapshotView input, const Pages& pages, StripeBuffer& stripe, StripeSink sink);

// Rendu partiel : ne transmet que les bandes dont le hash a change (force_full pour tout redessiner).
bool render_frame_partial(SnapshotView input, const Pages& pages, StripeBuffer& stripe,
                          StripeSink sink, StripeHashes& prev_hashes, bool force_full = false);

} // namespace rc::cyd_ui
