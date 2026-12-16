#include "board_profile.hpp"
#include "display/render.hpp"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "wire/codec.hpp"
#include "esp_timer.h"
#include "esp_random.h"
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
bool station_connected=false; // bench transport only, never CYD_OK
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
    c.text({8,33,304,9},station_connected?"BANC UART - STATION RECUE":"BANC UART - STATION INDISPONIBLE",station_connected?kCyan:kAmber);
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
    // No radio, touch, actuator or CYD_OK is initialized here.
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
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, false, true));
    // Isolated UART bench: HELLO and validated v5 SNAPSHOT only.
    // Preview pages are not production snapshots; never send UI_STATUS/CYD_OK.
    using namespace rc::contracts;
    constexpr auto port=UART_NUM_1;
    uart_config_t uart_cfg{};
    uart_cfg.baud_rate=115200; uart_cfg.data_bits=UART_DATA_8_BITS;
    uart_cfg.parity=UART_PARITY_DISABLE; uart_cfg.stop_bits=UART_STOP_BITS_1;
    uart_cfg.flow_ctrl=UART_HW_FLOWCTRL_DISABLE; uart_cfg.source_clk=UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(port,&uart_cfg));
    ESP_ERROR_CHECK(uart_set_pin(port,27,22,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(port,2048,0,0,nullptr,0));
    std::uint64_t epoch{}; esp_fill_random(&epoch,sizeof(epoch)); if(!epoch) epoch=1;
    rc::wire::Codec codec; rc::wire::UartReceiver rx;
    std::uint64_t boot=0; std::uint32_t seq=0,last_rx=0,last_hello=0,last_page=0;
    bool seen=false, first=true;
    unsigned page=0;
    const auto now_ms=[](){return static_cast<std::uint32_t>(esp_timer_get_time()/1000);};
    for (;;) {
        const auto now=now_ms();
        if(first || elapsed_ms(now,last_hello)>=200) {
            last_hello=now;
            UartFrame hello{{UartType::Hello,0,epoch,0},std::monostate{}};
            std::uint8_t out[kMaxCobsBytes+1];
            auto encoded=codec.encode_uart(hello,Direction::CydToStation,{out,sizeof(out)});
            if(encoded.value) uart_write_bytes(port,out,*encoded.value);
        }
        std::uint8_t bytes[256];
        const int n=uart_read_bytes(port,bytes,sizeof(bytes),pdMS_TO_TICKS(10));
        for(int i=0;i<n;++i) {
            auto r=rx.feed(bytes[i],Direction::StationToCyd);
            if(!r || !r->value) continue;
            const auto& h=r->value->header;
            if(h.type!=UartType::Snapshot || h.cyd_epoch!=epoch) continue;
            if(seen && h.station_boot==boot && !sequence_newer(h.seq,seq)) continue;
            boot=h.station_boot; seq=h.seq; last_rx=now_ms(); seen=true;
        }
        const bool fresh=seen && elapsed_ms(now_ms(),last_rx)<500;
        bool redraw=first || fresh!=station_connected;
        if(fresh!=station_connected) ESP_LOGI("dashboard","Station UART %s",fresh?"received":"timeout");
        station_connected=fresh;
        if(first) last_page=now;
        else if(elapsed_ms(now,last_page)>=5000) { page=(page+1)%5; last_page=now; redraw=true; }
        first=false;
        if(!redraw) continue;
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
        ESP_LOGI("dashboard","Preview page %u/5",page+1);
    }
}
