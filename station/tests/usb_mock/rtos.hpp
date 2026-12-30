#pragma once
#include "usb/usb_host.h"
#include <cassert>
#include <cstring>

// Le seul appel de tâche exécuté dans le test est le client USB de la station.
using QueueHandle_t=void*;
using SemaphoreHandle_t=void*;
constexpr int pdTRUE=1, pdPASS=1, portMAX_DELAY=-1;
constexpr int ESP_FAIL=-1, ESP_ERR_NO_MEM=-2, ESP_INTR_FLAG_LEVEL1=1;
#define ESP_ERROR_CHECK(expr) assert((expr)==ESP_OK)
#define CONFIG_ESP_CONSOLE_UART_DEFAULT 1
#define CONFIG_ESP_CONSOLE_SECONDARY_NONE 1
struct usb_host_config_t { bool skip_phy_setup; int intr_flags; };
inline int usb_host_install(const usb_host_config_t*) { return ESP_OK; }
inline int usb_host_lib_handle_events(int,std::uint32_t*) { assert(false); return -1; }
inline int dummy;
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return &dummy; }
inline int xSemaphoreTake(SemaphoreHandle_t,int) { return pdTRUE; }
inline void xSemaphoreGive(SemaphoreHandle_t) {}
inline void (*station_task)(void*);
inline int xTaskCreate(void (*f)(void*),const char* name,int,void*,int,void*) {
  if (!std::strcmp(name,"usb_station")) station_task=f;
  else assert(!std::strcmp(name,"usb_library"));
  return pdPASS;
}
void vTaskDelay(unsigned);
std::int64_t esp_timer_get_time();

// Déclarations destinées à l'ancien mode de diagnostic, éliminé à l'édition de liens.
enum { UART_NUM_0=0, UART_DATA_8_BITS, UART_PARITY_DISABLE, UART_STOP_BITS_1,
       UART_HW_FLOWCTRL_DISABLE, UART_SCLK_DEFAULT, UART_FIFO_OVF, UART_BUFFER_FULL,
       UART_BREAK, UART_PARITY_ERR, UART_FRAME_ERR, MALLOC_CAP_INTERNAL, ESP_LOG_NONE };
struct uart_config_t { int baud_rate, data_bits, parity, stop_bits, flow_ctrl, source_clk; };
struct uart_event_t { int type; };
struct esp_app_desc_t { unsigned char app_elf_sha256[32]; };
constexpr int ESP_IDF_VERSION_MAJOR=5, ESP_IDF_VERSION_MINOR=4, ESP_IDF_VERSION_PATCH=2;
inline unsigned pdMS_TO_TICKS(unsigned ms) { return ms; }
QueueHandle_t xQueueCreate(int,std::size_t);
int xQueueSend(QueueHandle_t,const void*,int);
int xQueueReceive(QueueHandle_t,void*,int);
void xQueueReset(QueueHandle_t);
inline void vTaskSuspend(void*) { assert(false); }
int uxTaskGetStackHighWaterMark(void*);
int uart_driver_install(int,int,int,int,void*,int);
int uart_param_config(int,const uart_config_t*);
int uart_flush_input(int);
int uart_read_bytes(int,std::uint8_t*,std::size_t,int);
int uart_write_bytes(int,const char*,std::size_t);
void esp_log_level_set(const char*,int);
int heap_caps_get_free_size(int);
const esp_app_desc_t* esp_app_get_description();
int esp_reset_reason();
