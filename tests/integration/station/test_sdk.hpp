#pragma once
// Synthetic clock and SDK boundary only. No peripherals or persistent state.
#include "esp_now.h"
#include <cassert>
#include <cstring>
#include <vector>

namespace sim {
struct Done {};
inline unsigned ms=100, nvs_calls{}, stores{}, watchdog{}, rtc{}, reports{};
inline bool usb{}, wdt_started{}, rtc_started{}, banner{};
inline std::vector<unsigned> masks;
}
#define ESP_ERROR_CHECK(expr) assert((expr)==ESP_OK)
#define ESP_LOGE(tag,...) ESP_LOGI(tag,__VA_ARGS__)
#define ESP_LOGI(tag,...) test_log(tag,__VA_ARGS__)
inline void test_log(const char*,const char* format,...) {
  if (std::strstr(format,"RC_D1_RADIO_BENCH")) sim::banner=true;
}
constexpr int ESP_FAIL=-1, ESP_ERR_NO_MEM=-2;
using nvs_handle_t=unsigned;
constexpr int NVS_READWRITE=1;
inline int nvs_flash_init() { ++sim::nvs_calls; return ESP_OK; }
inline int nvs_open(const char*,int,nvs_handle_t*) { ++sim::nvs_calls; return ESP_OK; }
inline int nvs_get_blob(nvs_handle_t,const char*,void*,size_t*) { ++sim::nvs_calls; return ESP_FAIL; }
inline int nvs_set_blob(nvs_handle_t,const char*,const void*,size_t) { ++sim::nvs_calls; return ESP_FAIL; }
inline int nvs_commit(nvs_handle_t) { ++sim::nvs_calls; return ESP_FAIL; }
inline unsigned esp_random() { return 7; }

using TickType_t=unsigned;
using SemaphoreHandle_t=void*;
using QueueHandle_t=void*;
constexpr int configTICK_RATE_HZ=1000, portNUM_PROCESSORS=2, pdTRUE=1, pdPASS=1, portMAX_DELAY=-1;
inline TickType_t pdMS_TO_TICKS(unsigned ms) { return ms; }
inline TickType_t xTaskGetTickCount() { return sim::ms; }
inline void vTaskDelay(unsigned) { assert(false); }
int xTaskDelayUntil(TickType_t*,unsigned);
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return &sim::ms; }
inline void xSemaphoreTake(SemaphoreHandle_t,int) {}
inline void xSemaphoreGive(SemaphoreHandle_t) {}
inline int xTaskCreate(void (*)(void*),const char* name,int,void*,int,void*) {
  if (!std::strcmp(name,"station_store")) ++sim::stores;
  else { assert(!std::strcmp(name,"setup_report")); ++sim::reports; }
  return pdPASS;
}
inline QueueHandle_t xQueueCreate(int n,size_t size) {
  assert(n==1 && size==2*sizeof(unsigned)); return &sim::masks;
}
inline void vQueueDelete(QueueHandle_t) { assert(false); }
inline int xQueueReceive(QueueHandle_t,void*,int) { assert(false); return 0; }
inline void xQueueOverwrite(QueueHandle_t,const void* p) {
  unsigned r[2]; std::memcpy(r,p,sizeof(r)); assert(r[0]==sim::ms); sim::masks.push_back(r[1]);
}
struct esp_task_wdt_config_t { unsigned timeout_ms, idle_core_mask; bool trigger_panic; };
inline int esp_task_wdt_reconfigure(const esp_task_wdt_config_t* c) {
  assert(c->timeout_ms==200 && c->idle_core_mask==3 && c->trigger_panic);
  sim::wdt_started=true; return ESP_OK;
}
inline int esp_task_wdt_add(void*) { assert(sim::wdt_started); return ESP_OK; }
inline int esp_task_wdt_reset() { ++sim::watchdog; return ESP_OK; }

using uart_port_t=int;
enum { UART_NUM_1=1, UART_DATA_8_BITS, UART_PARITY_DISABLE, UART_STOP_BITS_1,
       UART_HW_FLOWCTRL_DISABLE, UART_SCLK_DEFAULT, UART_PIN_NO_CHANGE };
struct uart_config_t { int baud_rate, data_bits, parity, stop_bits, flow_ctrl, source_clk; };
inline int uart_driver_install(int port,int,int,int,void*,int) { assert(port==UART_NUM_1); return ESP_OK; }
inline int uart_param_config(int,const uart_config_t* c) { assert(c->baud_rate==115200); return ESP_OK; }
inline int uart_set_pin(int,int tx,int rx,int,int) { assert(tx==17 && rx==18); return ESP_OK; }
inline int uart_get_tx_buffer_free_size(int,size_t* n) { *n=512; return ESP_OK; }
int uart_read_bytes(int,std::uint8_t*,size_t,int);
int uart_write_bytes(int,const std::uint8_t*,size_t);
