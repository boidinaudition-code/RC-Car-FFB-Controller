#include "soc/rtc.h"
#include "esp_private/rtc_clk.h"
#include "hal/wdt_hal.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void probe_rtc(void) {
    wdt_hal_context_t rtc;
    wdt_hal_init(&rtc, WDT_RWDT, 0, false);
    const uint32_t ticks = (uint32_t)(750ULL * rtc_clk_slow_freq_get_hz() / 1000ULL);
    wdt_hal_write_protect_disable(&rtc);
    wdt_hal_config_stage(&rtc, WDT_STAGE0, ticks, WDT_STAGE_ACTION_RESET_SYSTEM);
    wdt_hal_config_stage(&rtc, WDT_STAGE1, ticks, WDT_STAGE_ACTION_RESET_RTC);
    wdt_hal_enable(&rtc);
    wdt_hal_feed(&rtc);
    wdt_hal_write_protect_enable(&rtc);
    vTaskDelay(pdMS_TO_TICKS(3500));
}

void probe_irq(void) {
    // Bounded even if debugger has disabled the interrupt watchdog.
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&mux);
    esp_rom_delay_us(1200000);
    portEXIT_CRITICAL(&mux);
}
