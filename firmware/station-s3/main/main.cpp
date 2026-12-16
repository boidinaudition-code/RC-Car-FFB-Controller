#include "board_profile.hpp"
#include "wire/codec.hpp"
#include "driver/uart.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

using namespace rc::contracts;
namespace {
constexpr auto port = UART_NUM_1;
std::uint32_t now_ms() { return static_cast<std::uint32_t>(esp_timer_get_time()/1000); }
}
extern "C" void app_main() {
    // Isolated bench: no USB host, radio, FFB, arming or actuator.
    uart_config_t cfg{};
    cfg.baud_rate=115200; cfg.data_bits=UART_DATA_8_BITS;
    cfg.parity=UART_PARITY_DISABLE; cfg.stop_bits=UART_STOP_BITS_1;
    cfg.flow_ctrl=UART_HW_FLOWCTRL_DISABLE; cfg.source_clk=UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(port,&cfg));
    ESP_ERROR_CHECK(uart_set_pin(port,17,18,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(port,2048,0,0,nullptr,0));
    std::uint64_t boot{}; esp_fill_random(&boot,sizeof(boot)); if(!boot) boot=1;
    rc::wire::Codec codec; rc::wire::UartReceiver rx;
    std::uint64_t epoch=0; std::uint32_t seq=0,last_hello=0,last_tx=0;
    bool linked=false;
    for (;;) {
        std::uint8_t bytes[128];
        const int n=uart_read_bytes(port,bytes,sizeof(bytes),pdMS_TO_TICKS(10));
        for(int i=0;i<n;++i) {
            auto r=rx.feed(bytes[i],Direction::CydToStation);
            if(!r || !r->value || r->value->header.type!=UartType::Hello) continue;
            const auto e=r->value->header.cyd_epoch;
            if(e!=epoch) { epoch=e; seq=0; }
            last_hello=now_ms();
        }
        const auto now=now_ms();
        const bool fresh=epoch && elapsed_ms(now,last_hello)<1000;
        if(fresh!=linked) { linked=fresh; ESP_LOGI("station","CYD HELLO %s",linked?"received":"timeout"); }
        if(fresh && elapsed_ms(now,last_tx)>=50) {
            last_tx=now;
            Snapshot s{}; s.wheel_range_deg=270;
            // Boot state, no valid telemetry or settings claimed by bench UI.
            UartFrame frame{{UartType::Snapshot,boot,epoch,++seq},s};
            std::uint8_t out[kMaxCobsBytes+1];
            auto encoded=codec.encode_uart(frame,Direction::StationToCyd,{out,sizeof(out)});
            if(encoded.value) uart_write_bytes(port,out,*encoded.value);
            else ESP_LOGE("station","snapshot rejected: %u",static_cast<unsigned>(encoded.error));
        }
    }
}
