#pragma once

#include "contracts/types.hpp"
#include "cyd_ui/render.hpp"

#include <cstdint>
#include <string_view>

namespace rc::cyd_demo {

enum class Scenario : std::uint8_t {
  AutoTour = 0,
  Drive,
  QuickEdit,
  FfbView,
  Telemetry,
  System,
  ImuWizard,
  Degraded,
  Failsafe,
  Stop
};

class DemoSource {
public:
  DemoSource();

  void step(std::uint32_t now_ms);
  bool handle_command(std::string_view line, std::uint32_t now_ms);

  cyd_ui::SnapshotView view() const;
  Scenario scenario() const { return scenario_; }
  bool auto_tour() const { return auto_tour_; }

private:
  void apply_scenario(Scenario s, std::uint32_t now_ms);

  contracts::Snapshot snap_{};
  contracts::Diag diag_{};
  std::optional<wire::DatedNotice> notice_{};
  Scenario scenario_{Scenario::AutoTour};
  bool auto_tour_{true};
  std::uint32_t start_ms_{};
  std::uint32_t scenario_since_ms_{};
  std::uint8_t tour_idx_{};
};

} // namespace rc::cyd_demo
