#include "cyd_panel/st7789_panel.hpp"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <cstdint>
#include <cstdlib>

#if !CONFIG_IDF_TARGET_ESP32
#error "CYD ST7789 panel requires classic ESP32"
#endif

namespace rc::cyd_panel {
namespace {

constexpr gpio_num_t kBacklight = GPIO_NUM_21;
DMA_ATTR std::uint8_t s_dma_line[rc::cyd_ui::kWidth * rc::cyd_ui::kStripeRows * 2]{};

bool transfer_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* ctx) {
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(ctx), &wake);
  return wake == pdTRUE;
}

} // namespace

void St7789Panel::init() {
  ESP_ERROR_CHECK(gpio_set_direction(kBacklight, GPIO_MODE_OUTPUT));
  ESP_ERROR_CHECK(gpio_set_level(kBacklight, 0));

  spi_bus_config_t bus{};
  bus.mosi_io_num = 13;
  bus.miso_io_num = -1;
  bus.sclk_io_num = 14;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = sizeof(s_dma_line);
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

  const auto done = xSemaphoreCreateBinary();
  if (!done) std::abort();
  done_ = done;

  esp_lcd_panel_io_spi_config_t cfg{};
  cfg.dc_gpio_num = 2;
  cfg.cs_gpio_num = 15;
  cfg.pclk_hz = 10000000;
  cfg.lcd_cmd_bits = 8;
  cfg.lcd_param_bits = 8;
  cfg.trans_queue_depth = 1;
  cfg.on_color_trans_done = transfer_done;
  cfg.user_ctx = done_;

  esp_lcd_panel_io_handle_t io{};
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &io));

  esp_lcd_panel_dev_config_t panel_cfg{};
  panel_cfg.reset_gpio_num = -1;
  panel_cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
  panel_cfg.bits_per_pixel = 16;

  esp_lcd_panel_handle_t panel{};
  ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &panel_cfg, &panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, false));
  ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, true));
  // Demi-tour du CYD monté en paysage. Le tampon reste en 320 × 240.
  ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
  panel_ = panel;
}

void St7789Panel::set_backlight(bool on) {
  if (on && !display_on_ && panel_) {
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(static_cast<esp_lcd_panel_handle_t>(panel_), true));
    display_on_ = true;
  }
  ESP_ERROR_CHECK(gpio_set_level(kBacklight, on ? 1 : 0));
}

bool St7789Panel::write_stripe(int y, const rc::cyd_ui::Color* pixels, std::size_t count) {
  if (!panel_ || !done_ || count != rc::cyd_ui::kWidth * rc::cyd_ui::kStripeRows) return false;
  for (std::size_t i = 0; i < count; ++i) {
    s_dma_line[2 * i] = static_cast<std::uint8_t>(pixels[i] >> 8);
    s_dma_line[2 * i + 1] = static_cast<std::uint8_t>(pixels[i]);
  }
  auto panel = static_cast<esp_lcd_panel_handle_t>(panel_);
  ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, y, rc::cyd_ui::kWidth,
                                            y + rc::cyd_ui::kStripeRows, s_dma_line));
  return xSemaphoreTake(static_cast<SemaphoreHandle_t>(done_), pdMS_TO_TICKS(1000)) == pdTRUE;
}

bool St7789Panel::write_cb(void* ctx, int y, const rc::cyd_ui::Color* pixels, std::size_t count) {
  return static_cast<St7789Panel*>(ctx)->write_stripe(y, pixels, count);
}

rc::cyd_ui::StripeSink St7789Panel::sink() {
  rc::cyd_ui::StripeSink s{};
  s.context = this;
  s.write = &St7789Panel::write_cb;
  return s;
}

} // namespace rc::cyd_panel
