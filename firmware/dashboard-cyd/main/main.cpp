#include "cyd_panel/st7789_panel.hpp"
#include "cyd_ui/render.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "uart_link.hpp"

#include <array>
#include <cstdint>

#if !CONFIG_IDF_TARGET_ESP32
#error "dashboard-cyd requires classic ESP32"
#endif

namespace {
rc::cyd_panel::St7789Panel g_panel;
rc::cyd_ui::StripeBuffer g_stripe{};
rc::cyd_ui::StripeHashes g_hashes{};

std::uint32_t now_ms() {
  return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
}
} // namespace

extern "C" void app_main() {
  g_panel.init();
  const auto pages = rc::cyd_ui::default_pages();
  const auto sink = g_panel.sink();

  constexpr auto kUartPort = UART_NUM_1;
  uart_config_t uart_cfg{};
  uart_cfg.baud_rate = 115200;
  uart_cfg.data_bits = UART_DATA_8_BITS;
  uart_cfg.parity = UART_PARITY_DISABLE;
  uart_cfg.stop_bits = UART_STOP_BITS_1;
  uart_cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  uart_cfg.source_clk = UART_SCLK_DEFAULT;
  ESP_ERROR_CHECK(uart_param_config(kUartPort, &uart_cfg));
  ESP_ERROR_CHECK(uart_set_pin(kUartPort, 27, 22, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
  ESP_ERROR_CHECK(uart_driver_install(kUartPort, 2048, 0, 0, nullptr, 0));

  std::uint64_t epoch{};
  esp_fill_random(&epoch, sizeof(epoch));
  static rc::cyd_app::UartLink link(epoch);

  bool first = true;
  bool was_linked = false;
  std::uint32_t render_counter = 0, last_status = 0, last_rendered_seq = 0;
  bool reported = false, fault_reported = false;

  for (;;) {
    const auto now = now_ms();
    if (link.epoch_expired(now)) {
      do { esp_fill_random(&epoch, sizeof(epoch)); } while (!epoch || epoch == link.cyd_epoch());
      link = rc::cyd_app::UartLink(epoch);
      first = true;
      reported = fault_reported = false;
    }
    if (link.should_send_hello(now)) {
      std::uint8_t out[rc::contracts::kMaxCobsBytes + 1];
      if (const auto len = link.encode_hello({out, sizeof(out)})) {
        uart_write_bytes(kUartPort, out, *len);
      }
    }

    std::array<std::uint8_t, 256> rx_buf{};
    const int n = uart_read_bytes(kUartPort, rx_buf.data(), rx_buf.size(), pdMS_TO_TICKS(15));
    for (int i = 0; i < n; ++i) {
      link.feed_byte(rx_buf[i], now_ms());
    }

    const auto render_now = now_ms();
    const bool linked = link.has_fresh_snapshot(render_now);
    if (linked != was_linked) {
      ESP_LOGI("dashboard-cyd", "Station UART v5 %s", linked ? "connectee" : "perdue");
      was_linked = linked;
    }

    const bool ok = rc::cyd_ui::render_frame_partial(
        link.view(render_now), pages, g_stripe, sink, g_hashes, first);
    if (first) {
      g_panel.set_backlight(true);
      first = false;
    }

    if (linked && ok) ++render_counter;
    const auto rendered = now_ms();
    const bool render_fault = !ok;
    if (linked && link.has_fresh_snapshot(rendered) &&
        (!reported || render_fault != fault_reported ||
         (link.snapshot_seq()!=last_rendered_seq && rendered - last_status >= 200))) {
      std::uint8_t out[rc::contracts::kMaxCobsBytes + 1];
      if (const auto len = link.encode_ui_status(render_counter, ok, {out, sizeof(out)})) {
        uart_write_bytes(kUartPort, out, *len);
        reported = true;
        fault_reported = render_fault;
        last_status = rendered;
        last_rendered_seq = link.snapshot_seq();
      }
    }
  }
}
