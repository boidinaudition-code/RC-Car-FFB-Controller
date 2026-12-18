#pragma once

#include "cyd_ui/render.hpp"
#include <cstddef>

namespace rc::cyd_panel {

class St7789Panel {
public:
  St7789Panel() = default;
  St7789Panel(const St7789Panel&) = delete;
  St7789Panel& operator=(const St7789Panel&) = delete;

  void init();
  void set_backlight(bool on);
  bool write_stripe(int y, const rc::cyd_ui::Color* pixels, std::size_t count);

  rc::cyd_ui::StripeSink sink();

private:
  static bool write_cb(void* ctx, int y, const rc::cyd_ui::Color* pixels, std::size_t count);
  void* panel_{};
  void* done_{};
  bool display_on_{};
};

} // namespace rc::cyd_panel
