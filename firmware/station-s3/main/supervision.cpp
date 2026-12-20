#include "supervision.hpp"
#include "ffb_model/model.hpp"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <cstdio>

#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_ESP_INT_WDT || !CONFIG_ESP_TASK_WDT_INIT || !CONFIG_ESP_TASK_WDT_EN
#error "Supervised station requires S3 IWDT and TWDT"
#endif
#if CONFIG_ESP_INT_WDT_TIMEOUT_MS != 300 || CONFIG_FREERTOS_HZ < 100
#error "Use the supervised station sdkconfig defaults"
#endif

extern "C" void station_rtc_start(void);
extern "C" void station_rtc_feed(void);

namespace rc::supervised {
namespace {
using usb::UsbRuntimeSnapshot;
nvs_handle_t nv{};
bool available=false;
enum Fault : unsigned char { Clear, Reboot, Input, Storage, Deadline };
Fault fault=Clear;
Link link;
std::uint32_t now_ms() { return static_cast<std::uint32_t>(esp_timer_get_time()/1000); }
void save(Fault code) {
  fault=code;
  if (!available || nvs_set_u8(nv,"fault",code)!=ESP_OK || nvs_commit(nv)!=ESP_OK) {
    available=false;
    fault=Storage;
  }
}
bool native(const UsbRuntimeSnapshot& u) {
  return u.state==usb::UsbHostState::NativeReady && u.interface_claimed &&
      u.device.vid==0x046d && u.device.pid==0xc24f && u.device.bcd_device==0x6401;
}
bool fresh(const UsbRuntimeSnapshot& u,std::uint32_t now) {
  return u.last_report_valid && u.last_report_bytes.size()==12 && now-u.last_report_ms<200;
}
void passive_model(void*) {
  ffb::Model model;
  auto deadline=xTaskGetTickCount();
  for (;;) {
    // Exercise the real disarmed computation. No synthetic telemetry or USB output.
    ffb::Input input{};
    input.now_ms=now_ms();
    input.allowed=false;
    const auto out=model.step(input);
    if (out.command_permille!=0 || !out.stop_requested) {
      stop_needed=true;
      stalled=true;
      vTaskSuspend(nullptr);
    } else ++model_cycles;
    vTaskDelayUntil(&deadline,pdMS_TO_TICKS(10));
  }
}
void monitor(void*) {
  esp_task_wdt_user_handle_t user=nullptr;
  ESP_ERROR_CHECK(esp_task_wdt_add_user("station_progress",&user));
  Progress progress;
  progress.last=now_ms();
  station_rtc_start();
  for (;;) {
    const auto now=now_ms();
    if (progress.overdue(now) && !stalled.exchange(true)) stop_needed=true;
    if (!stalled && progress.advance(usb_cycles.load(),station_cycles.load(),model_cycles.load(),now)) {
      ESP_ERROR_CHECK(esp_task_wdt_reset_user(user));
      station_rtc_feed();
      ++feeds;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
}
void start(bool storage) {
  available=storage && nvs_open("rc_supervise",NVS_READWRITE,&nv)==ESP_OK;
  std::uint8_t code=0;
  auto err=available?nvs_get_u8(nv,"fault",&code):ESP_FAIL;
  if ((err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) || code>Deadline) {
    available=false; fault=Storage;
  } else {
    fault=static_cast<Fault>(code);
    const auto cause=esp_reset_reason();
    if (cause!=ESP_RST_POWERON && fault==Clear) save(Reboot);
  }
  esp_task_wdt_config_t cfg{};
  cfg.timeout_ms=200;
  cfg.idle_core_mask=(1u<<portNUM_PROCESSORS)-1;
  cfg.trigger_panic=true;
  ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&cfg));
  ESP_ERROR_CHECK(xTaskCreate(passive_model,"ffb_zero",4096,nullptr,4,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
  ESP_ERROR_CHECK(xTaskCreate(monitor,"ffb_watch",4096,nullptr,6,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
}
bool latched() { return fault!=Clear || stalled; }
// Caller owns station mutex. An absent wheel is a valid idle state, not a CPU hang.
void observe(const UsbRuntimeSnapshot& u,std::uint32_t now) {
  const bool bad=link.fault(native(u),fresh(u,now),u.usb_epoch,u.ffb_errors,
                            u.ffb_state>=2 || u.hid_dropped!=0);
  if (fault==Clear && (bad || stalled)) {
    stop_needed=true;
    save(stalled?Deadline:Input);
  }
}
std::string console(const UsbRuntimeSnapshot& u,std::uint32_t now,bool ack) {
  const bool ok=native(u) && fresh(u,now) && u.stop_sequence && !u.ffb_state &&
      !u.hid_dropped && !u.ffb_errors && !stalled && feeds.load()>0;
  if (ack) {
    if (!ok || !available) return R"({"ack":false,"output_enabled":false})";
    if (fault!=Clear) save(Clear);
    return fault==Clear?R"({"ack":true,"output_enabled":false})":R"({"ack":false,"output_enabled":false})";
  }
  static constexpr const char* labels[]={"none","reset","usb","storage","deadline"};
  char msg[512];
  std::snprintf(msg,sizeof(msg),R"({"profile":"G29_FFB_SUPERVISED_V1","output_enabled":false,"locked":true,"fault":"%s","reset":%u,"healthy":%u,"usb_cycles":%u,"station_cycles":%u,"model_cycles":%u,"feeds":%u,"stops":%u,"errors":%u,"state":%u,"twdt_ms":200,"iwdt_ms":300,"rtc_ms":500})",
      labels[stalled?Deadline:fault],unsigned(esp_reset_reason()),unsigned(ok),
      usb_cycles.load(),station_cycles.load(),model_cycles.load(),feeds.load(),
      unsigned(u.stop_sequence),unsigned(u.ffb_errors),unsigned(u.ffb_state));
  return msg;
}
}
