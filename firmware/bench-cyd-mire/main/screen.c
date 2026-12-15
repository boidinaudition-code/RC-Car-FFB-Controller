#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "pattern.h"

#if !CONFIG_IDF_TARGET_ESP32 || CONFIG_ESP_WIFI_ENABLED || CONFIG_BT_ENABLED
#error Profil exclusivement ESP32 sans radio
#endif

static bool transfer_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *evt, void *ctx) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(ctx, &wake);
    return wake == pdTRUE;
}

void app_main(void) {
    const gpio_num_t bl = GPIO_NUM_21;
    ESP_ERROR_CHECK(gpio_set_direction(bl, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(bl, 0));
    const spi_bus_config_t bus = {.mosi_io_num=13, .miso_io_num=-1, .sclk_io_num=14,
        .quadwp_io_num=-1, .quadhd_io_num=-1};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    if (!done) abort();
    const esp_lcd_panel_io_spi_config_t cfg = {.dc_gpio_num=2, .cs_gpio_num=15, .pclk_hz=10000000,
        .lcd_cmd_bits=8, .lcd_param_bits=8, .trans_queue_depth=1,
        .on_color_trans_done=transfer_done, .user_ctx=done};
    esp_lcd_panel_io_handle_t io;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &io));
    const esp_lcd_panel_dev_config_t panel_cfg = {.reset_gpio_num=-1,
        .rgb_ele_order=LCD_RGB_ELEMENT_ORDER_BGR, .bits_per_pixel=16};
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &panel_cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, false));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
    static DMA_ATTR uint8_t line[320*2];
    for (int y=0; y<240; ++y) {
        for (int x=0; x<320; ++x) {
            uint16_t color = pixel(x,y);
            line[2*x] = color >> 8;
            line[2*x+1] = (uint8_t)color;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0,y,320,y+1,line));
        if (xSemaphoreTake(done, pdMS_TO_TICKS(1000)) != pdTRUE) abort();
    }
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    ESP_ERROR_CHECK(gpio_set_level(bl, 1));
}