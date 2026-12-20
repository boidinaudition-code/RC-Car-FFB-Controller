#include "supervision.hpp"
#include "ffb_model/model.hpp"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <cstdio>
#ifdef G29_FFB_SUPERVISED_V2
#include "esp_attr.h"
#if defined(G29_FFB_SUPERVISED_V3) && CONFIG_SPIRAM_MEMTEST
#error "V3 requires a fresh sdkconfig without PSRAM boot memtest"
#endif
#include <cstring>
#endif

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
#ifdef G29_FFB_SUPERVISED_V2
constexpr const char* names[]={"none","model","usb","station","monitor","irq","rtc"};
struct Trace { unsigned magic,kind,start,delay; };
RTC_NOINIT_ATTR volatile Trace retained;
Trace previous{};
std::atomic<unsigned> began{};
constexpr unsigned magic=0x53563241;
void inject(Target t) {
  const unsigned now=now_ms();
  retained.kind=unsigned(t);
  retained.start=now;
  retained.delay=0;
  retained.magic=magic;
  began.store(now);
  if (t==Target::Rtc) return;
  if (t==Target::Irq) {
    portDISABLE_INTERRUPTS();
    for (;;) asm volatile("nop");
  }
  for (;;) vTaskSuspend(nullptr);
}
bool ready(const UsbRuntimeSnapshot& u,unsigned now) {
  return requested.load()==Target::None && native(u) && fresh(u,now) &&
    confirmed(u.usb_epoch,u.stop_epoch,u.stop_sequence) && !u.ffb_state &&
    !u.hid_dropped && !u.ffb_errors && !stalled && feeds.load()>0;
}
#endif
void passive_model(void*) {
  ffb::Model model;
  auto deadline=xTaskGetTickCount();
  for (;;) {
#ifdef G29_FFB_SUPERVISED_V2
    checkpoint(Target::Model);
#endif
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
#ifdef G29_FFB_SUPERVISED_V2
    checkpoint(Target::Monitor);
#endif
    const auto now=now_ms();
    if (progress.overdue(now) && !stalled.exchange(true)) {
      stop_needed=true;
#ifdef G29_FFB_SUPERVISED_V2
      const unsigned start=began.load();
      if (start) retained.delay=now-start;
#endif
    }
    if (!stalled && progress.advance(usb_cycles.load(),station_cycles.load(),model_cycles.load(),now)) {
      ESP_ERROR_CHECK(esp_task_wdt_reset_user(user));
#ifdef G29_FFB_SUPERVISED_V3
      if (requested.load()==Target::Rtc) {
        if (!began.load()) {
          station_rtc_feed();
          inject(Target::Rtc);
        }
      } else
#endif
      {
        station_rtc_feed();
        ++feeds;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
}
void start(bool storage) {
#ifdef G29_FFB_SUPERVISED_V2
  if (esp_reset_reason()!=ESP_RST_POWERON && retained.magic==magic && retained.kind<=6)
    previous={magic,retained.kind,retained.start,retained.delay};
  retained.magic=0;
  inject_hook=inject;
#endif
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
#ifdef G29_FFB_SUPERVISED_V2
  static StopGuard guard;
  const bool missing=guard.expired(native(u),u.usb_epoch,u.stop_epoch,u.stop_sequence,now);
#else
  constexpr bool missing=false;
#endif
  const bool bad=link.fault(native(u),fresh(u,now),u.usb_epoch,u.ffb_errors,
                            u.ffb_state>=2 || u.hid_dropped!=0);
  if (fault==Clear && (bad || missing || stalled)) {
    stop_needed=true;
    save(stalled?Deadline:Input);
  }
}
#ifdef G29_FFB_SUPERVISED_V2
std::string run(const UsbRuntimeSnapshot& u,std::uint32_t now,const char* args) {
#ifdef G29_FFB_SUPERVISED_V3
  const bool on=!std::strcmp(args,"led 24V_OFF");
  if (on || !std::strcmp(args,"off 24V_OFF")) {
    if (!ready(u,now) || latched() || !available || !link.seen || link.epoch!=u.usb_epoch ||
        led_request.load() || led_result.load()==4) return R"({"queued":false})";
    led_epoch=u.usb_epoch;
    led_result=4;
    led_request=on?1:2;
    return R"({"led_queued":true,"output_enabled":false})";
  }
  if (led_request.load() || led_result.load()==4) return R"({"queued":false})";
  constexpr unsigned limit=6;
#else
  constexpr unsigned limit=5;
#endif
  const char* commands[]={"","model 24V_OFF","usb 24V_OFF","station 24V_OFF","monitor 24V_OFF","irq 24V_OFF","rtc 24V_OFF"};
  for (unsigned j=1;j<=limit;++j) {
    if (std::strcmp(args,commands[j]) || !ready(u,now) || latched() || !available ||
        !link.seen || link.epoch!=u.usb_epoch) continue;
    save(Reboot);
    if (fault!=Reboot) break;
    requested.store(static_cast<Target>(j));
    return R"({"queued":true,"output_enabled":false})";
  }
  return R"({"queued":false,"output_enabled":false})";
}
#endif
std::string console(const UsbRuntimeSnapshot& u,std::uint32_t now,bool ack) {
#ifdef G29_FFB_SUPERVISED_V2
  const bool ok=ready(u,now) && link.seen && link.epoch==u.usb_epoch;
#else
  const bool ok=native(u) && fresh(u,now) && u.stop_sequence && !u.ffb_state &&
      !u.hid_dropped && !u.ffb_errors && !stalled && feeds.load()>0;
#endif
  if (ack) {
    if (!ok || !available) return R"({"ack":false,"output_enabled":false})";
    if (fault!=Clear) save(Clear);
    return fault==Clear?R"({"ack":true,"output_enabled":false})":R"({"ack":false,"output_enabled":false})";
  }
  static constexpr const char* labels[]={"none","reset","usb","storage","deadline"};
  char msg[768];
#ifdef G29_FFB_SUPERVISED_V2
#ifdef G29_FFB_SUPERVISED_V3
  std::snprintf(msg,sizeof(msg),R"({"profile":"G29_FFB_SUPERVISED_V3","led":%u,)"
#else
  std::snprintf(msg,sizeof(msg),R"({"profile":"G29_FFB_SUPERVISED_V2",)"
#endif
      R"("output_enabled":false,"locked":true,"fault":"%s","reset":%u,"healthy":%u,"epoch":%u,"stop_epoch":%u,"boot_stops":%u,"stop_ok":%u,"previous":"%s","inject_ms":%u,"detect_ms":%u,"usb_cycles":%u,"station_cycles":%u,"model_cycles":%u,"feeds":%u,"stops":%u,"errors":%u,"state":%u,"twdt_ms":200,"iwdt_ms":300,"rtc_ms":500})",
#ifdef G29_FFB_SUPERVISED_V3
      native(u) && u.usb_epoch==led_epoch.load()?led_result.load():0u,
#endif
      labels[stalled?Deadline:fault],unsigned(esp_reset_reason()),unsigned(ok),
      unsigned(u.usb_epoch),u.stop_epoch,u.boot_count,
      unsigned(native(u) && confirmed(u.usb_epoch,u.stop_epoch,u.stop_sequence)),
      names[previous.kind],previous.start,previous.delay,
#else
  std::snprintf(msg,sizeof(msg),R"({"profile":"G29_FFB_SUPERVISED_V1","output_enabled":false,"locked":true,"fault":"%s","reset":%u,"healthy":%u,"usb_cycles":%u,"station_cycles":%u,"model_cycles":%u,"feeds":%u,"stops":%u,"errors":%u,"state":%u,"twdt_ms":200,"iwdt_ms":300,"rtc_ms":500})",
      labels[stalled?Deadline:fault],unsigned(esp_reset_reason()),unsigned(ok),
#endif
      usb_cycles.load(),station_cycles.load(),model_cycles.load(),feeds.load(),
      unsigned(u.stop_sequence),unsigned(u.ffb_errors),unsigned(u.ffb_state));
  return msg;
}
}
