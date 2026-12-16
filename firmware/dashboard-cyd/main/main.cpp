#include "board_profile.hpp"
#include "display/render.hpp"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <cstdint>
#include <cstdlib>

#if !CONFIG_IDF_TARGET_ESP32
#error CYD requires classic ESP32
#endif

namespace {
constexpr gpio_num_t kBacklight = GPIO_NUM_21;
constexpr int kWidth = 320, kHeight = 240;
DMA_ATTR std::uint8_t line[kWidth * rc::display::kStripeRows * 2];
rc::display::StripeBuffer stripe{};
bool transfer_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* ctx) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(ctx), &wake);
    return wake == pdTRUE;
}
}

namespace rc::display {
void render_preview_stripe(StripeBuffer& pixels, int y, unsigned page) {
    pixels.fill(kBackground);
    Canvas c(pixels, y, {0,0,kWidth,kHeight});
    constexpr const char* titles[] = {"Conduite", "Réglages rapides", "FFB avancé", "Télémétrie", "Système"};
    constexpr const char* rows[][6] = {
        {"Gain FFB", "Profil actif", "Force FFB", "Accélérateur", "Frein", "Direction"},
        {"Gain FFB", "Profil actif", "Luminosité", "Expo direction", "Progressivité accél.", "Plage volant"},
        {"Recentrage", "Amortissement", "Effort latéral", "Lacet", "Bosses", "Gain global"},
        {"Accélération latérale", "Lacet", "Qualité radio", "Latence RTT", "Tension batterie", "État IMU"},
        {"Calibration volant", "Calibration pédales", "Calibration IMU", "Qualification ESC", "Diagnostic", "Version station"}
    };
    if (page >= 5) return;
    c.fill({0,0,kWidth,27},kPanel);
    c.text({8,5,304,18},titles[page],kCyan,2);
    c.text({8,33,304,9},"APERÇU BANC - STATION INDISPONIBLE",kAmber);
    for (int i=0;i<6;++i) {
        const int top=50+i*26;
        c.fill({8,top,304,23},kPanel);
        c.text({14,top+7,230,9},rows[page][i],kWhite);
        c.text({260,top+7,45,9},"--",kMuted);
    }
    c.fill({0,216,kWidth,24},kPanel);
    c.text({8,223,160,9},"Aperçu automatique",kMuted);
    for (unsigned i=0;i<5;++i)
        c.fill({218+int(i)*18,224,12,5},i==page?kCyan:kMuted);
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
    bus.max_transfer_sz = sizeof(line);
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
    // Standalone preview only: no synthetic snapshot, UART, radio or commands.
    unsigned page = 0;
    for (;;) {
        for (int y=0; y<kHeight; y+=rc::display::kStripeRows) {
            rc::display::render_preview_stripe(stripe,y,page);
            for (std::size_t i=0;i<stripe.size();++i) {
                line[2*i]=static_cast<std::uint8_t>(stripe[i]>>8);
                line[2*i+1]=static_cast<std::uint8_t>(stripe[i]);
            }
            ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel,0,y,kWidth,y+rc::display::kStripeRows,line));
            if (xSemaphoreTake(done,pdMS_TO_TICKS(1000))!=pdTRUE) std::abort();
        }
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel,true));
        ESP_ERROR_CHECK(gpio_set_level(kBacklight,1));
        ESP_LOGI("dashboard","Preview page %u/5; station unavailable",page+1);
        vTaskDelay(pdMS_TO_TICKS(5000));
        page=(page+1)%5;
    }
}
