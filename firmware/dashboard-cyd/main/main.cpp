#include "board_profile.hpp"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <cstdint>
#include <cstdlib>

#if !CONFIG_IDF_TARGET_ESP32
#error CYD requires classic ESP32
#endif

namespace {
constexpr gpio_num_t kBacklight = GPIO_NUM_21;
constexpr int kWidth = 320, kHeight = 240;
DMA_ATTR std::uint8_t line[kWidth * 2];
bool transfer_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* ctx) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(ctx), &wake);
    return wake == pdTRUE;
}
}

extern "C" void app_main() {
    // Same provisional ST7789/BGR profile as bench-cyd-mire.
    // No station link, radio, touch, actuator or CYD_OK is initialized here.
    ESP_ERROR_CHECK(gpio_set_direction(kBacklight, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(kBacklight, 0));
    spi_bus_config_t bus{};
    bus.mosi_io_num = 13;
    bus.miso_io_num = -1;
    bus.sclk_io_num = 14;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    const auto done = xSemaphoreCreateBinary();
    if (!done) std::abort();
    esp_lcd_panel_io_spi_config_t cfg{};
    cfg.dc_gpio_num = 2;
    cfg.cs_gpio_num = 15;
    cfg.pclk_hz = 10000000;
    cfg.lcd_cmd_bits = 8;
    cfg.lcd_param_bits = 8;
    cfg.trans_queue_depth = 1;
    cfg.on_color_trans_done = transfer_done;
    cfg.user_ctx = done;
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
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
    // Neutral startup image: white border and RGB reference bars.
    // No displayed vehicle state or authorization before a real snapshot.
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            std::uint16_t color = 0;
            if (x == 0 || x == kWidth-1 || y == 0 || y == kHeight-1) color = 0xffff;
            else if (y >= 100 && y < 140) {
                if (x >= 40 && x < 110) color = 0xf800;
                else if (x >= 125 && x < 195) color = 0x07e0;
                else if (x >= 210 && x < 280) color = 0x001f;
            }
            line[2*x] = static_cast<std::uint8_t>(color >> 8);
            line[2*x+1] = static_cast<std::uint8_t>(color);
        }
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, y, kWidth, y+1, line));
        if (xSemaphoreTake(done, pdMS_TO_TICKS(1000)) != pdTRUE) std::abort();
    }
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    ESP_ERROR_CHECK(gpio_set_level(kBacklight, 1));
    ESP_LOGI("dashboard", "LCD initialized; station unavailable, UART not started");
}
