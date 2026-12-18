#include "cyd_panel/st7789_panel.hpp"
#include "cyd_ui/render.hpp"
#include "demo_source.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <array>
#include <cstdint>

#if !CONFIG_IDF_TARGET_ESP32
#error "dashboard-cyd-demo requires classic ESP32"
#endif

namespace {
rc::cyd_panel::St7789Panel g_panel;
rc::cyd_ui::StripeBuffer g_stripe{};
rc::cyd_ui::StripeHashes g_hashes{};
rc::cyd_demo::DemoSource g_demo;

std::uint32_t now_ms() {
  return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
}
} // namespace

extern "C" void app_main() {
  // Mode demonstration autonome : aucun UART station, aucun radio, aucun tactile, aucun CYD_OK.
  uart_config_t uart_cfg{};
  uart_cfg.baud_rate = 115200;
  uart_cfg.data_bits = UART_DATA_8_BITS;
  uart_cfg.parity = UART_PARITY_DISABLE;
  uart_cfg.stop_bits = UART_STOP_BITS_1;
  uart_cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  uart_cfg.source_clk = UART_SCLK_DEFAULT;
  ESP_ERROR_CHECK(uart_param_config(UART_NUM_0, &uart_cfg));
  ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 512, 0, 0, nullptr, 0));

  g_panel.init();
  const auto pages = rc::cyd_ui::default_pages();
  const auto sink = g_panel.sink();

  std::array<char, 64> cmd_buf{};
  std::size_t cmd_len = 0;
  bool first = true;

  ESP_LOGI("cyd-demo", "CYD DEMO started (USB serial commands: page 1..5, imu, auto on/off, scenario <...>)");

  for (;;) {
    std::uint8_t byte{};
    while (uart_read_bytes(UART_NUM_0, &byte, 1, 0) == 1) {
      if (byte == '\n' || byte == '\r') {
        if (cmd_len > 0) {
          g_demo.handle_command(std::string_view(cmd_buf.data(), cmd_len), now_ms());
          cmd_len = 0;
        }
      } else if (cmd_len < cmd_buf.size()) {
        cmd_buf[cmd_len++] = static_cast<char>(byte);
      }
    }

    g_demo.step(now_ms());
    rc::cyd_ui::render_frame_partial(g_demo.view(), pages, g_stripe, sink, g_hashes, first);
    if (first) {
      g_panel.set_backlight(true);
      first = false;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
