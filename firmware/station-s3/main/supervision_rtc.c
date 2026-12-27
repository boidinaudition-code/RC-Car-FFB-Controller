#include "soc/rtc.h"
#include "esp_private/rtc_clk.h"
#include "hal/wdt_hal.h"

// ESP-IDF 5.4.2 / ESP32-S3. This profile owns the RTC WDT after app startup.
static wdt_hal_context_t rtc;
void station_rtc_start(void) {
    wdt_hal_init(&rtc,WDT_RWDT,0,false);
    const uint32_t ticks=(uint32_t)(500ULL*rtc_clk_slow_freq_get_hz()/1000ULL);
    wdt_hal_write_protect_disable(&rtc);
    wdt_hal_config_stage(&rtc,WDT_STAGE0,ticks,WDT_STAGE_ACTION_RESET_SYSTEM);
    wdt_hal_config_stage(&rtc,WDT_STAGE1,ticks,WDT_STAGE_ACTION_RESET_RTC);
    wdt_hal_enable(&rtc);
    wdt_hal_feed(&rtc);
    wdt_hal_write_protect_enable(&rtc);
}
void station_rtc_feed(void) {
    wdt_hal_write_protect_disable(&rtc);
    wdt_hal_feed(&rtc);
    wdt_hal_write_protect_enable(&rtc);
}
