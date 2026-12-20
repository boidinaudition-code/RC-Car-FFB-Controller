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
enum Fault : unsigned char { Clear, Reboot, Input, Storage, Deadline, Trial };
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
#ifdef G29_FFB_SUPERVISED_V4
static bool attempted=false;
static unsigned expected_trial{};
#endif
bool latched() { return fault!=Clear || stalled; }
// Caller owns station mutex. An absent wheel is a valid idle state, not a CPU hang.
void observe(const UsbRuntimeSnapshot& u,std::uint32_t now) {
#ifdef G29_FFB_SUPERVISED_V4
  if (fault==Trial && u.pulse.seq==expected_trial &&
#ifdef G29_FFB_DRIVE_V5_3
      (u.pulse.complete() || u.pulse.stopped_before_play()) &&
#else
      u.pulse.complete() &&
#endif
      native(u) && fresh(u,now) && u.usb_epoch==u.pulse.epoch && u.stop_epoch==u.usb_epoch &&
      u.stop_sequence>u.pulse.baseline && !u.ffb_errors && !u.ffb_state && !stalled &&
      !u.hid_dropped && !stop_needed) {
    fault=Clear; attempted=false; // persistent NVS reset lock remains
  }
#endif
#if defined(G29_FFB_SUPERVISED_V2) || defined(G29_FFB_SUPERVISED_V4)
  static StopGuard guard;
  const bool missing=guard.expired(native(u)
#ifdef G29_FFB_SUPERVISED_V4
      && !u.native_init
#endif
      ,u.usb_epoch,u.stop_epoch,u.stop_sequence,now);
#else
  constexpr bool missing=false;
#endif
  const bool bad=link.fault(native(u),fresh(u,now),u.usb_epoch,u.ffb_errors,
                            u.ffb_state>=2 || u.hid_dropped!=0);
#ifdef G29_FFB_SUPERVISED_V4
  if (fault==Trial && (bad || missing || stalled) &&
      (u.ffb_state!=3 || !native(u) || !fresh(u,now) || u.hid_dropped || u.ffb_errors || stalled ||
       u.pulse.epoch!=u.usb_epoch)) stop_needed=true;
#endif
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
#ifdef G29_FFB_SUPERVISED_V4

static bool eligible(const UsbRuntimeSnapshot& u,unsigned now) {
  return native(u) && fresh(u,now) && link.seen && link.epoch==u.usb_epoch &&
      (confirmed(u.usb_epoch,u.stop_epoch,u.stop_sequence) ||
       (u.native_init && u.usb_epoch && u.stop_epoch==u.usb_epoch)) && !u.ffb_state &&
      !u.hid_dropped && !u.ffb_errors && !stalled && !stop_needed && feeds.load()>0 && available;
}
bool permit4(const UsbRuntimeSnapshot& u,unsigned now,int sign) {
  if (attempted || latched() || !eligible(u,now) || (sign && !u.pulse.remaining(now)) ||
      !u.pulse.can_queue(sign)) return false;
  if (sign) {
    attempted=true; expected_trial=u.pulse.seq+1;
    save(Reboot); // persistent reset lock also understood by V1..V3
    if (fault!=Reboot) return false;
    fault=Trial;
  }
  return true;
}
#endif
std::string console(const UsbRuntimeSnapshot& u,std::uint32_t now,bool ack) {
#ifdef G29_FFB_SUPERVISED_V4
  const bool ok=eligible(u,now);
  if (ack && (u.native_live || attempted || u.pulse.active())) return R"({"ack":false})";
#elif defined(G29_FFB_SUPERVISED_V2)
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
  static constexpr const char* labels[]={"none","reset","usb","storage","deadline","trial"};
  char msg[1280];
#ifdef G29_FFB_SUPERVISED_V4
  const auto& p=u.pulse;
#ifdef G29_FFB_DRIVE_V5
  std::snprintf(msg,sizeof(msg),
#ifdef G29_FFB_DRIVE_V5_1
#ifdef G29_FFB_DRIVE_V5_3
    R"({"profile":"G29_FFB_DRIVE_V5_3",)"
#elif defined(G29_FFB_DRIVE_V5_2)
    R"({"profile":"G29_FFB_DRIVE_V5_2",)"
#else
    R"({"profile":"G29_FFB_DRIVE_V5_1",)"
#endif
    R"("limits":[%u,%u,%u,%u],"peak_permille":%u,)"
    R"("checked":%u,"updates":%u,"peak":%u,"reason":"%s","requested_permille":%u,)"
#else
    R"({"profile":"G29_FFB_DRIVE_V5","checked":%u,"updates":%u,"peak":%u,"reason":"%s","cap":%u,)"
#endif
    R"("method":"%s","trial_id":%u,"center_raw":%d,"steer_raw":%d,"sensor_ok":%u,"remaining_ms":%u,)"
    R"("phase":"%s","fault":"%s","healthy":%u,"locked":%s,"output_enabled":%s,"epoch":%u,"stop_epoch":%u,)"
    R"("boot_stop_ok":%u,"stop_ok":%u,"sign":%d,"play_ack":%u,"stop_request_ms":%u,"stop_ack_ms":%u,"stop_ack":%u,)"
    R"("pre":%u,"samples":%u,"post":%u,"max_gap_ms":%u,"origin_raw":%d,"min_delta_raw":%d,"max_delta_raw":%d,)"
    R"("usb_cycles":%u,"station_cycles":%u,"model_cycles":%u,"feeds":%u,"stops":%u,"errors":%u,"state":%u,)"
    R"("twdt_ms":200,"iwdt_ms":300,"rtc_ms":500})",
#ifdef G29_FFB_DRIVE_V5_1
    p.limits.max_for(usb::DriveMode::Spring),p.limits.max_for(usb::DriveMode::SpringOffset),
    p.limits.max_for(usb::DriveMode::Positive),p.limits.max_for(usb::DriveMode::Negative),
    p.drive.peak_permille(p.settings.mode),
#endif
    unsigned(u.usb_epoch && usb::drive5::checked_epoch.load()==u.usb_epoch),
    p.drive.updates,p.drive.peak,p.reason(),
#ifdef G29_FFB_DRIVE_V5_3
    p.sign?p.requested_gain():0u,
#else
    p.sign?p.settings.cap:0u,
#endif
    p.settings.method(),p.seq,p.center,
    u.last_report_bytes.size()==12?u.last_report_bytes[4]+256*u.last_report_bytes[5]:-1,
#else
  std::snprintf(msg,sizeof(msg),R"({"profile":"G29_FFB_SUPERVISED_V4_6","enable_only":%u,"overlay_level":%u,"overlay_ack":%u,"overlay_delay_ms":%u,"native_wait":%u,"native_live":%u,"native_init":%u,"method":"%s","effect":"%s","config_ack":%u,"trial_id":%u,"series":%u,"level":%u,"requested_ms":%u,"center_raw":%d,"steer_raw":%d,"sensor_ok":%u,"remaining_ms":%u,"phase":"%s","fault":"%s","healthy":%u,"locked":%s,"output_enabled":%s,"epoch":%u,"stop_epoch":%u,"boot_stop_ok":%u,"stop_ok":%u,"sign":%d,"play_ack":%u,"stop_request_ms":%u,"stop_ack_ms":%u,"stop_ack":%u,"pre":%u,"samples":%u,"post":%u,"max_gap_ms":%u,"origin_raw":%d,"min_delta_raw":%d,"max_delta_raw":%d,"usb_cycles":%u,"station_cycles":%u,"model_cycles":%u,"feeds":%u,"stops":%u,"errors":%u,"state":%u,"twdt_ms":200,"iwdt_ms":300,"rtc_ms":500})",
    unsigned(p.settings.enable_only),p.settings.overlay,unsigned(p.overlay_ack),p.overlay_delay,unsigned(u.native_wait),unsigned(u.native_live),unsigned(u.native_init),p.settings.method(),p.settings.overlay?"mix":p.settings.spring?"center":"constant",unsigned(p.config_ack),p.seq,p.series,p.settings.level,p.settings.ms,p.center,u.last_report_bytes.size()==12?u.last_report_bytes[4]+256*u.last_report_bytes[5]:-1,
#endif
    unsigned(p.remaining(now) && u.usb_epoch==p.epoch && ok && !latched()),
    p.remaining(now),
    p.name(),labels[stalled?Deadline:fault],unsigned(ok),
    ((p.remaining(now) && ok && !latched()) || p.phase==usb::Pulse4::Before || (p.played && !p.stop_ack))?"false":"true",
    u.native_live || (p.played && !p.stop_ack)?"true":"false",unsigned(u.usb_epoch),u.stop_epoch,
    unsigned(native(u) && confirmed(u.usb_epoch,u.stop_epoch,u.stop_sequence)),
    unsigned(native(u) && confirmed(u.usb_epoch,u.stop_epoch,u.stop_sequence) &&
      (!p.played || (p.stop_ack && p.epoch==u.usb_epoch))),
    p.sign,unsigned(p.play_ack),p.stop_ms,p.ack_ms,unsigned(p.stop_ack),p.pre,p.samples,p.post,p.gap,
    p.origin,p.low,p.high,
#elif defined(G29_FFB_SUPERVISED_V2)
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
