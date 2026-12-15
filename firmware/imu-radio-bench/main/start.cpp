#include "radio/esp_now_backend.hpp"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include <cstdio>
#ifdef BENCH_LOCAL_PAIRING
#include <bench_pairing_local.hpp>
#endif
#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG || CONFIG_FREERTOS_HZ != 1000
#error "ESP32-S3 USB Serial/JTAG + tick 1 ms required"
#endif
void run_role(rc::radio::EspNowBackend&);
extern "C" void app_main() {
  rc::radio::LocalPairing pair{};
#ifdef BENCH_LOCAL_PAIRING
  load_bench_pairing(pair);
#endif
  if(!rc::radio::valid_pairing(pair)) { puts("bench link=unavailable pairing=missing sample=none"); return; }
  wifi_init_config_t wifi=WIFI_INIT_CONFIG_DEFAULT(); wifi.nvs_enable=false;
  if(esp_netif_init()!=ESP_OK || esp_event_loop_create_default()!=ESP_OK || esp_wifi_init(&wifi)!=ESP_OK ||
     esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK || esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK ||
     esp_wifi_start()!=ESP_OK || esp_wifi_set_channel(pair.channel,WIFI_SECOND_CHAN_NONE)!=ESP_OK) {
    puts("bench link=unavailable wifi=error sample=none"); return;
  }
  auto* radio=rc::radio::EspNowBackend::start_local(pair);
  if(radio) run_role(*radio); else puts("bench link=unavailable peer=error sample=none");
}