#include "contracts/types.hpp"
#include "ffb_model/preview.hpp"
#include "station_core/station_core.hpp"
#include "usb_runtime.hpp"
#ifdef G29_FFB_SUPERVISED_V1
#include "supervision.hpp"
#endif
#include "wire/codec.hpp"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <array>
#ifdef G29_FFB_DRIVE_V5
#include "drive_console.hpp"
#endif
#include <cstdint>
#include <cstdio>
#include <string>
#include <cstring>
#ifdef RC_FFB_PREFLIGHT
#include "../../../components/g27_raw/include/g27_ffb.hpp"
#endif

namespace {

using namespace rc::contracts;
using namespace rc::station;
using namespace rc::usb;
using namespace rc::wire;

constexpr const char* kTag = "station_s3";
constexpr uart_port_t kUartPort = UART_NUM_1;
constexpr int kTxGpio = 17;
constexpr int kRxGpio = 18;
constexpr int kUartBaud = 115200;


std::uint32_t now_ms() { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); }

void init_uart() {
  uart_config_t cfg{};
  cfg.baud_rate = kUartBaud;
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_DISABLE;
  cfg.stop_bits = UART_STOP_BITS_1;
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  cfg.source_clk = UART_SCLK_DEFAULT;
  ESP_ERROR_CHECK(uart_driver_install(kUartPort, 512, 512, 0, nullptr, 0));
  ESP_ERROR_CHECK(uart_param_config(kUartPort, &cfg));
  ESP_ERROR_CHECK(uart_set_pin(kUartPort, kTxGpio, kRxGpio, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

struct AppContext {
  UsbRuntimeService usb;
  StationApp app;
  explicit AppContext(std::uint64_t boot) : app(boot, 0) {}
  SemaphoreHandle_t mutex = nullptr;
  bool writing=false, storage_ok=false;
  std::uint32_t last_command_ms=0;
  nvs_handle_t nvs{};
};

constexpr const char* kBenchKey="g29_6401_v1";
bool read_record(nvs_handle_t handle, BenchRecord& data) {
  size_t size=data.size();
  return nvs_get_blob(handle,kBenchKey,data.data(),&size)==ESP_OK && size==data.size();
}

// Only this worker writes. Never hold the station lock across a flash operation.
void storage_task(void* arg) {
  auto& ctx=*static_cast<AppContext*>(arg);
  std::uint32_t seen=0, changed=0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    xSemaphoreTake(ctx.mutex,portMAX_DELAY);
    const auto& params=ctx.app.params();
    const auto rev=params.param_revision();
    const auto now=now_ms();
    if (seen!=rev) { seen=rev; changed=now; }
    if (!params.is_dirty() || params.is_editing() || now-changed<750 ||
        now-ctx.last_command_ms<1000 || ctx.usb.snapshot().ffb_state!=0) {
      xSemaphoreGive(ctx.mutex);
      continue;
    }
    const auto data=params.record();
    ctx.writing=true;
    xSemaphoreGive(ctx.mutex);
    BenchRecord check{};
    const bool ok=nvs_set_blob(ctx.nvs,kBenchKey,data.data(),data.size())==ESP_OK &&
        nvs_commit(ctx.nvs)==ESP_OK && read_record(ctx.nvs,check) && check==data;
    xSemaphoreTake(ctx.mutex,portMAX_DELAY);
    ctx.writing=false;
    ctx.storage_ok=ok;
    if (ok) ctx.app.saved(rev);
    else { ctx.app.save_failed(); ESP_LOGE(kTag,"NVS verification failed"); }
    xSemaphoreGive(ctx.mutex);
    if (!ok) vTaskDelay(pdMS_TO_TICKS(5000));
  }
}

void console_task(void* arg) {
#ifdef G29_FFB_DRIVE_V5
  DriveConsole drive;
#endif
  auto* ctx = static_cast<AppContext*>(arg);
  std::array<char, 128> line{};
#ifdef G29_FFB_SUPERVISED_V4
  unsigned line_start=0;
#endif
  std::size_t pos = 0;
  while (true) {
#ifdef G29_FFB_DRIVE_V5
    if (drive.lease.expired(now_ms())) {
      drive.lease.cancel(); ctx->usb.request_ffb_bench(0);
      std::puts(R"({"drive":"expired"})");
    }
#endif
    const int c = fgetc(stdin);
    if (c == EOF) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    if (c == '\n' || c == '\r') {
      if (pos > 0) {
        line[pos] = '\0';
        bool req_switch = false;
        std::string reply;
#ifdef G29_FFB_DRIVE_V5
        const std::string_view cmd(line.data(),pos);
        if (!drive.lease.idle() || cmd.substr(0,5)=="drive" || cmd=="STOP" ||
            cmd=="ffb_stop" || cmd=="pulse_prepare") {
          xSemaphoreTake(ctx->mutex,portMAX_DELAY);
          reply=drive.command(*ctx,cmd,line_start,now_ms,esp_fill_random);
          xSemaphoreGive(ctx->mutex);
          if (!reply.empty()) { std::puts(reply.c_str()); std::fflush(stdout); }
          pos=0; continue;
        }
#endif
        if (std::strcmp(line.data(),"ffb_sim")==0) {
          xSemaphoreTake(ctx->mutex,portMAX_DELAY);
          const auto& params=ctx->app.params();
          auto value=[&](ParamId id){ return static_cast<std::uint8_t>(params.get(id)); };
          const unsigned profile=value(ParamId::ProfileId)+1;
          const ProfileSettings settings{value(ParamId::GainPct),value(ParamId::CenterPct),
              value(ParamId::DampingPct),value(ParamId::LateralPct),value(ParamId::YawPct),value(ParamId::RoadPct)};
          xSemaphoreGive(ctx->mutex);
          const auto sim=rc::ffb::preview(settings);
          const auto& a=sim.peaks;
          std::printf(R"({"simulation":true,"profile":%u,"valid":%d,"raw_peak_permille":{"center":%d,"damping":%d,"lateral":%d,"yaw":%d,"road":%d},"peak_permille":%d,"cap_permille":%d,"imu_stop":%d})" "\n",
              profile,int(sim.valid),a[0],a[1],a[2],a[3],a[4],sim.peak,sim.cap,int(sim.stale_stop));
          pos=0;
          continue;
        }
        if (ctx->mutex) xSemaphoreTake(ctx->mutex, portMAX_DELAY);
#ifdef RC_FFB_PREFLIGHT
        int ffb_cmd=kFfbBenchNoRequest;
#if defined(G29_FFB_SUPERVISED_V4) && !defined(G29_FFB_DRIVE_V5)
        if (!std::strcmp(line.data(),"native_once CONFIRM")) {
          const bool ok=!rc::supervised::latched() && ctx->storage_ok && !ctx->writing &&
            ctx->app.cyd_ok(now_ms()) && ctx->app.ui_mode()==0 && !ctx->app.params().is_dirty() &&
            ctx->app.params().calibration().valid() && ctx->usb.arm_native();
          xSemaphoreGive(ctx->mutex);
          std::puts(ok?"NATIVE ONCE | USB 20 s | ressort possible 60 s | ffb_stop":"NATIVE REFUSED");
          pos=0; continue;
        }
        unsigned pct=0;
        if (Pulse4::preview(line.data(),pct)) {
          xSemaphoreGive(ctx->mutex);
          std::printf(R"({"sent":false,"pct":%u,"config":"FE0D%02X%02X%02X0000","enable":"14000000000000"})" "\n",
                      pct,Pulse4::slope(pct),Pulse4::slope(pct),Pulse4::gain(pct));
          pos=0; continue;
        }
        if (!std::strcmp(line.data(),"center off")) std::strcpy(line.data(),"ffb_stop");
        Pulse4::Settings settings{};
        const int sign=Pulse4::parse(line.data(),settings);
        if (sign==9 && !std::strncmp(line.data(),"mix",3)) {
          xSemaphoreGive(ctx->mutex);
          std::puts(R"({"queued":false,"syntax":"mix S p+ N T [linux|new]","limit":"S + 100*N/127 <= 5, T=60..150 step 10"})");
          pos=0; continue;
        }
        if (sign==9 && !std::strncmp(line.data(),"center ",7)) {
          xSemaphoreGive(ctx->mutex);
          std::puts(R"({"queued":false,"syntax":"center on | center 1..5 30..150 ms step 10 | center native 24V_OFF"})");
          pos=0; continue;
        }
        if (sign==9 && (std::strncmp(line.data(),"p+",2)==0 || std::strncmp(line.data(),"p-",2)==0)) {
          xSemaphoreGive(ctx->mutex);
          std::puts(R"({"queued":false,"syntax":"p+ 1..6 30..150 [linux|new], step 10 ms"})");
          pos=0; continue;
        }
        if (sign!=9 || !std::strncmp(line.data(),"pulse_",6)) {
          const auto u=ctx->usb.snapshot();
          const auto spring=ctx->app.spring();
          const bool valid_raw=u.last_report_valid && u.last_report_bytes.size()==12;
          const int raw=valid_raw?u.last_report_bytes[4]+256*u.last_report_bytes[5]:-1;
          const int delta=raw-spring.center;
          const bool off_center=sign==0 && valid_raw && (delta< -200 || delta>200);
          const bool typed_after_ready=!sign || (u.pulse.remaining(line_start) && u.pulse.remaining(now_ms()));
          const bool permitted=!u.native_live || (u.native_init && !settings.spring && settings.level==1 && settings.ms==60);
          const bool native_ok=!settings.enable_only || (!u.native_live && u.boot_count==1 &&
              u.stop_sequence && u.pulse.first_ready());
          const bool accepted=native_ok && permitted && typed_after_ready && !off_center && sign!=9 && !ctx->app.waiting_stop() && ctx->storage_ok && !ctx->writing &&
            !ctx->app.params().is_dirty() && ctx->app.ui_mode()==0 && ctx->app.cyd_ok(now_ms()) && spring.valid() && ctx->app.params().calibration().valid() &&
            ctx->app.qualification().steering_qualified &&
            rc::supervised::permit4(u,now_ms(),sign) && ctx->usb.queue4(sign,u.usb_epoch,spring.center,settings);
          if (!accepted && (u.pulse.checking() || u.pulse.phase==Pulse4::Ready)) ctx->usb.request_ffb_bench(0);
          xSemaphoreGive(ctx->mutex);
          if (!native_ok)
            std::puts(R"({"queued":false,"reason":"first_normal_ready_required"})");
          else if (off_center)
            std::printf(R"({"queued":false,"reason":"off_center","steer_raw":%d,"center_raw":%d,"delta_raw":%d,"move":"%s"})" "\n",
                        raw,spring.center,delta,delta<0?"right":"left");
          else if (!accepted && !sign)
            std::puts(R"({"queued":false,"reason":"check_status_cyd_or_inputs"})");
          else std::puts(accepted?R"({"queued":true})":R"({"queued":false})");
          pos=0;
          continue;
        }
#endif
#ifdef G29_FFB_SUPERVISED_V1
#ifdef G29_FFB_SUPERVISED_V2
        if (std::strncmp(line.data(),"sv_run ",7)==0) {
          reply=rc::supervised::run(ctx->usb.snapshot(),now_ms(),line.data()+7);
          xSemaphoreGive(ctx->mutex);
          std::printf("%s\n",reply.c_str());
          std::fflush(stdout);
          pos=0;
          continue;
        }
#endif
        if (std::strcmp(line.data(),"sv_status")==0 || std::strcmp(line.data(),"ffb_status")==0 ||
            std::strcmp(line.data(),"sv_ack")==0) {
#ifdef G29_FFB_DRIVE_V5_3
          const auto snap=ctx->usb.snapshot();
          const auto stamp=now_ms();
          const bool ack=std::strcmp(line.data(),"sv_ack")==0;
          reply=rc::supervised::console(snap,stamp,ack);
          if (!ack && !reply.empty() && reply.back()=='}') {
            const auto& cal=ctx->app.params().calibration();
            const center53::Axis axis{cal.left,cal.right};
            const auto& bytes=snap.last_report_bytes;
            const int raw=bytes.size()==12?int(bytes[4])+256*bytes[5]:-1;
            reply.pop_back();
            reply+=",\"qualified\":"+std::to_string(DriveConsole::station(*ctx,stamp))+
                   ",\"angle10\":"+std::to_string(axis.angle10(int(cal.center),raw))+
                   ",\"axis_center\":"+std::to_string(cal.center)+"}";
          }
#else
          reply=rc::supervised::console(ctx->usb.snapshot(),now_ms(),std::strcmp(line.data(),"sv_ack")==0);
#endif
          if (ctx->mutex) xSemaphoreGive(ctx->mutex);
          std::printf("%s\n",reply.c_str());
          pos=0;
          continue;
        }
#endif
        if (std::strcmp(line.data(),"ffb_prepare")==0) ffb_cmd=kFfbBenchPrepare;
        else if (std::strcmp(line.data(),"ffb_stop")==0) ffb_cmd=0;
        else if (std::strcmp(line.data(),"ffb_center +")==0) ffb_cmd=kFfbBenchCenterPositive;
        else if (std::strcmp(line.data(),"ffb_center -")==0) ffb_cmd=kFfbBenchCenterNegative;
        else if (std::strncmp(line.data(),"ffb_test ",9)==0) {
          const char* p=line.data()+9;
          const bool neg=*p=='-';
          if (neg) ++p;
          if (*p>='1' && *p<='0'+kFfbBenchMaxLevel && p[1]=='\0')
            ffb_cmd=(neg?-1:1)*(*p-'0');
        }
#ifdef RC_G29_WATCHDOG
#ifdef G29_RAMP24_V2
        if (std::strcmp(line.data(),"ramp_trace")==0) {
          const auto usb=ctx->usb.snapshot();
          const auto& w=usb.wd_trace;
          const auto& cap=w.capture;
          reply="{\"origin_raw\":"+std::to_string(w.origin)+",\"ms_raw\":[";
          bool first=true;
          for (unsigned i=0;i<cap.points.size();++i) {
            if (!first) reply+=",";
            first=false;
            if (!cap.sent || !(cap.valid&(1ULL<<i))) { reply+="null"; continue; }
            const auto& p=cap.points[i];
            reply+="["+std::to_string(i<10?-int(p.ms):int(p.ms))+","+std::to_string(p.raw)+"]";
          }
          reply+="]}";
        } else
#endif
#ifdef G29_RAMP_QUAL
        if (std::strcmp(line.data(),"ramp_status")==0 || std::strcmp(line.data(),"ffb_status")==0) {
#else
        if (std::strcmp(line.data(),"wd_status")==0) {
#endif
          const auto usb=ctx->usb.snapshot();
          const auto& w=usb.wd_trace;
#ifdef G29_RAMP24_V2
          const auto& cap=w.capture;
          const unsigned gap=cap.sent?std::max(cap.gap,120u-unsigned(cap.last-cap.start)):0;
          char msg[512];
          std::snprintf(msg,sizeof(msg),R"({"profile":"G29_RAMP24_V2","result":"%s","fixed_ack":%u,"ramp_ack":%u,"stop_request_ms":%u,"stop_ack_ms":%u,"cleanup_ack":%u,"pre":%u,"samples":%u,"post":%u,"max_gap_ms":%u,"min_delta_raw":%d,"max_delta_raw":%d,"state":%u,"stops":%u,"errors":%u})",
              w.result,unsigned(w.fixed_ack),unsigned(w.ramp_ack),w.elapsed,w.stop_ms,
              unsigned(w.cleanup_ack),cap.before,cap.during,cap.after,gap,cap.low,cap.high,
              unsigned(usb.ffb_state),unsigned(usb.stop_sequence),unsigned(usb.ffb_errors));
#elif defined(G29_RAMP24)
          char msg[384];
          std::snprintf(msg,sizeof(msg),R"({"profile":"G29_RAMP24","result":"%s","fixed_ack":%u,"ramp_ack":%u,"stop_request_ms":%u,"stop_ack_ms":%u,"cleanup_ack":%u,"samples":%u,"peak_delta_raw":%d,"state":%u,"stops":%u,"errors":%u})",
              w.result,unsigned(w.fixed_ack),unsigned(w.ramp_ack),w.elapsed,w.stop_ms,
              unsigned(w.cleanup_ack),w.samples,w.peak,unsigned(usb.ffb_state),
              unsigned(usb.stop_sequence),unsigned(usb.ffb_errors));
#elif defined(G29_RAMP_QUAL)
          char msg[320];
          std::snprintf(msg,sizeof(msg),R"({"profile":"G29_RAMP_QUAL","result":"%s","fixed_ack":%u,"ramp_ack":%u,"elapsed_ms":%u,"stop_ack":%u,"cleanup_ack":%u,"state":%u,"stops":%u,"errors":%u})",
              w.result,unsigned(w.fixed_ack),unsigned(w.ramp_ack),w.elapsed,unsigned(w.stop_ack),
              unsigned(w.cleanup_ack),unsigned(usb.ffb_state),unsigned(usb.stop_sequence),unsigned(usb.ffb_errors));
#elif defined(RC_G29_LED_SILENCE)
          char msg[320];
          std::snprintf(msg,sizeof(msg),R"({"profile":"led_sof","result":"%s","target_ms":%u,"fixed_ack":%u,"led_ack":%u,"timer_ack":%u,"suspended":%u,"elapsed_ms":%u,"used":%u,"stops":%u})",
              w.result,w.cycles*2u,unsigned(w.fixed_ack),unsigned(w.led_ack),unsigned(w.watchdog_ack),
              unsigned(w.suspended),w.elapsed,unsigned(w.used),usb.stop_sequence);
#elif defined(RC_G29_WD24)
          char msg[448];
          std::snprintf(msg,sizeof(msg),R"({"profile":"wd24","target_ms":%u,"window_ms":%u,"result":"%s","cycles":%u,"wd_ack":%u,"elapsed_ms":%u,"stop_acks":%u,"max_gap_ms":%u,"start_epoch":%u,"epoch":%u,"return_epoch":%u,"stop_epoch":%u,"samples":%u,"peak_delta_raw":%u,"state":%u,"stops":%u,"cleanup_ack":%u})",
              w.cycles*2u,kWdObserveMs,w.result,w.cycles,unsigned(w.watchdog_ack),w.elapsed,w.stop_acks,w.max_gap_ms,
              w.epoch,unsigned(usb.usb_epoch),w.return_epoch,w.stop_epoch,w.samples,w.peak_delta,
              usb.ffb_state,usb.stop_sequence,unsigned(w.cleanup_ack));
#else
          char msg[320];
          std::snprintf(msg,sizeof(msg),R"({"result":"%s","cycles":%u,"fixed_ack":%u,"wd_ack":%u,"elapsed_ms":%u,"cleanup_ack":%u,"start_epoch":%u,"epoch":%u,"state":%u,"stops":%u,"stop_acks":%u,"max_gap_ms":%u})",
              w.result,w.cycles,unsigned(w.fixed_ack),unsigned(w.watchdog_ack),w.elapsed,
              unsigned(w.cleanup_ack),w.epoch,unsigned(usb.usb_epoch),usb.ffb_state,usb.stop_sequence,w.stop_acks,w.max_gap_ms);
#endif
          reply=msg;
#ifdef G29_RAMP_QUAL
        } else if (ramp_command(line.data())!=kFfbBenchNoRequest) {
          const auto usb=ctx->usb.snapshot();
#ifdef G29_RAMP24
          const bool prepare=ramp_command(line.data())==kRampCheck;
          const bool ok=usb.stop_sequence && !usb.ffb_errors &&
              (prepare ? (!usb.wd_trace.cycles && !usb.ffb_state) :
                         (usb.wd_trace.ready && usb.ffb_state==1)) &&
#else
          const bool ok=!usb.wd_trace.cycles && usb.stop_sequence && !usb.ffb_state &&
#endif
              !ctx->writing && !ctx->app.waiting_stop() && ctx->app.ui_mode()==0 &&
              ctx->usb.request_ffb_bench(ramp_command(line.data()));
#elif defined(RC_G29_LED_SILENCE)
        } else if (led_command(line.data())!=kFfbBenchNoRequest) {
          const auto usb=ctx->usb.snapshot();
          const bool ok=!usb.wd_trace.used && usb.stop_sequence && !usb.ffb_state &&
              !ctx->writing && !ctx->app.waiting_stop() && ctx->app.ui_mode()==0 &&
              ctx->usb.request_ffb_bench(led_command(line.data()));
#elif defined(RC_G29_WD24)
        } else if (wd24_command(line.data())!=kFfbBenchNoRequest) {
          const auto usb=ctx->usb.snapshot();
          const bool ok=!usb.wd_trace.cycles && usb.stop_sequence && !usb.ffb_state &&
              !ctx->writing && !ctx->app.waiting_stop() && ctx->app.ui_mode()==0 &&
              ctx->app.qualification().report_fresh && ctx->usb.request_ffb_bench(wd24_command(line.data()));
#else
        } else if (std::strcmp(line.data(),"wd_refresh 100 24V_OFF")==0 ||
                   std::strcmp(line.data(),"wd_probe 50 24V_OFF")==0 ||
                   std::strcmp(line.data(),"wd_probe 100 24V_OFF")==0) {
          const auto usb=ctx->usb.snapshot();
          const bool ok=!usb.wd_trace.cycles && usb.stop_sequence && !usb.ffb_state &&
              !ctx->writing && !ctx->app.waiting_stop() && ctx->app.ui_mode()==0 &&
              ctx->usb.request_ffb_bench(line[3]=='r'?kWdRefresh:(line[9]=='5'?kWdShort:kWdLong));
#endif
          reply=ok?R"({"queued":true})":R"({"queued":false})";
        } else
#endif
        if (ffb_cmd==kFfbBenchCenterPositive || ffb_cmd==kFfbBenchCenterNegative) {
          reply=R"({"queued":false,"error":"polarity_unqualified"})";
        } else if (ffb_cmd!=kFfbBenchNoRequest && !ffb_bench_command_valid(ffb_cmd)) {
          reply=R"({"queued":false,"error":"independent_cutoff_unqualified"})";
        } else if (ffb_cmd!=kFfbBenchNoRequest || std::strncmp(line.data(),"ffb_test ",9)==0) {
          const bool ok=ffb_cmd!=kFfbBenchNoRequest &&
              (ffb_cmd==0 || (!ctx->app.waiting_stop() && ctx->storage_ok && !ctx->writing && !ctx->app.params().is_dirty() &&
               ctx->app.ui_mode()==0 && ctx->app.qualification().steering_qualified)) &&
              ctx->usb.request_ffb_bench(ffb_cmd,ctx->app.spring());
          if (ok) ctx->last_command_ms=now_ms();
          reply=ok?"{\"queued\":true}":"{\"queued\":false}";
        } else if (std::strcmp(line.data(),"ffb_status")==0) {
          const auto u=ctx->usb.snapshot();
          char b[384];
          std::snprintf(b,sizeof(b),"{\"profile\":\"ffb_preflight\",\"output_enabled\":%s,\"ffb_state\":%u,\"ffb_completed\":%u,\"ffb_errors\":%u,\"vid\":%u,\"pid\":%u,\"bcd\":%u,\"out_ep\":%u,\"out_mps\":%u,\"fresh\":%s,\"hid_dropped\":%lu}",
              u.ffb_state==3?"true":"false",u.ffb_state,u.ffb_completed,u.ffb_errors,
              unsigned(u.device.vid),unsigned(u.device.pid),unsigned(u.device.bcd_device),
              unsigned(u.device.out_ep),unsigned(u.device.out_mps),
              ctx->app.qualification().report_fresh?"true":"false",
              static_cast<unsigned long>(u.hid_dropped));
          reply=b;
        } else if (std::strcmp(line.data(),"ffb_preview")==0) {
          // Existing encoder candidates only: never submitted to USB.
          const auto stop=rc::g27::constant_force(0);
          const auto pos=rc::g27::constant_force(1);
          const auto neg=rc::g27::constant_force(-1);
          reply="{\"dry_run\":true";
          const auto append=[&](const char* key,const rc::g27::Payload& p) {
            reply+=",\""; reply+=key; reply+="\":\"";
            for (auto v:p) { char b[3]; std::snprintf(b,sizeof(b),"%02X",unsigned(v)); reply+=b; }
            reply+="\"";
          };
          append("stop",stop); append("positive",pos); append("negative",neg); reply+="}";
        } else
#endif
        {
#ifdef RC_FFB_PREFLIGHT
          if (std::strcmp(line.data(),"steer_display_off")==0)
            ctx->usb.request_ffb_bench(0);
#endif
          reply = ctx->app.handle_console_command(line.data(), ctx->usb, &req_switch);
        }
        if (ctx->mutex) xSemaphoreGive(ctx->mutex);
        if (req_switch) {
          const auto r = ctx->usb.request_manual_mode_switch();
          std::printf("{\"cmd\":\"switch_mode\",\"ok\":%s,\"reason\":\"%s\"}\n",
                      r.accepted ? "true" : "false", r.reason);
        } else if (!reply.empty()) {
          std::printf("%s\n", reply.c_str());
        }
        pos = 0;
      }
#ifdef G29_FFB_SUPERVISED_V4
    } else if (c<32 || c>126 || pos+1>=line.size()) {
      // Reject malformed lines, including embedded NUL or a truncated suffix.
#ifdef G29_FFB_DRIVE_V5
      if (!drive.lease.idle()) {
        drive.lease.cancel(); ctx->usb.request_ffb_bench(0);
        std::puts(R"({"drive":"refused"})");
      }
#endif
      line[0]='!'; pos=1;
#endif
    } else if (pos + 1 < line.size()) {
#ifdef G29_FFB_SUPERVISED_V4
      if (!pos) line_start=now_ms();
#endif
      line[pos++] = static_cast<char>(c);
    }
  }
}

} // namespace

extern "C" void app_main() {
#ifdef G29_FFB_SUPERVISED_V3
  std::puts("SV3_APP");
#endif
  init_uart();
  std::uint64_t boot{};
  esp_fill_random(&boot, sizeof(boot));
  if (!boot) boot=1;
  static AppContext ctx(boot);
  std::uint64_t epoch=0;
  std::uint32_t last_hello=0;
  ctx.mutex = xSemaphoreCreateMutex();
  ESP_ERROR_CHECK(ctx.mutex ? ESP_OK : ESP_ERR_NO_MEM);
  // Never erase a partition as an automatic recovery action.
  const bool storage=nvs_flash_init()==ESP_OK &&
      nvs_open("rc_station",NVS_READWRITE,&ctx.nvs)==ESP_OK;
  if (storage) {
    BenchRecord data{};
    size_t size=0;
    const auto found=nvs_get_blob(ctx.nvs,kBenchKey,nullptr,&size);
#ifdef G29_FFB_DRIVE_V5_3
    // A missing record must not silently select the historical center.
    ctx.storage_ok=
#else
    ctx.storage_ok=found==ESP_ERR_NVS_NOT_FOUND ||
#endif
        (found==ESP_OK && read_record(ctx.nvs,data) && ctx.app.restore(data));
    if (!ctx.storage_ok)
      ESP_LOGW(kTag,"Invalid station settings, using defaults");
  }
  ESP_ERROR_CHECK(ctx.usb.start() ? ESP_OK : ESP_FAIL);
  const bool worker=storage && xTaskCreate(storage_task,"station_store",4096,&ctx,2,nullptr)==pdPASS;
  if (!worker) {
    ctx.storage_ok=false;
    ESP_LOGE(kTag,"Station storage unavailable");
  }
#ifdef G29_FFB_SUPERVISED_V1
  rc::supervised::start(ctx.storage_ok);
#endif
  xTaskCreate(console_task, "station_console",
#if defined(G29_RAMP24_V2) || defined(G29_FFB_DRIVE_V5)
              10240,
#else
              6144,
#endif
               &ctx, 4, nullptr);

  Codec codec;
  UartReceiver rx;
  std::uint32_t seq = 1;
  std::array<std::uint8_t, kMaxCobsBytes + 1> tx_buf{};
  std::array<std::uint8_t, 128> rx_buf{};

#ifdef G29_FFB_DRIVE_V5_3
  ESP_LOGI(kTag, "G29_FFB_DRIVE_V5_3 centered native spring bench");
#elif defined(G29_FFB_DRIVE_V5_2)
  ESP_LOGI(kTag, "G29_FFB_DRIVE_V5_2 bench");
#elif defined(G29_FFB_DRIVE_V5_1)
  ESP_LOGI(kTag, "G29_FFB_DRIVE_V5_1 bench");
#elif defined(G29_FFB_DRIVE_V5)
  ESP_LOGI(kTag, "G29_FFB_DRIVE_V5 bench");
#elif defined(G29_FFB_SUPERVISED_V4)
  ESP_LOGI(kTag, "G29_FFB_SUPERVISED_V4_6 bench");
#elif defined(G29_FFB_SUPERVISED_V3)
  ESP_LOGI(kTag, "G29_FFB_SUPERVISED_V3 started (bench-only)");
#else
  ESP_LOGI(kTag, "station-s3 V1 started (TX=%d RX=%d baud=%d, bench-only)",
           kTxGpio, kRxGpio, kUartBaud);
#endif

  while (true) {
#ifdef G29_FFB_SUPERVISED_V2
    rc::supervised::checkpoint(rc::supervised::Target::Station);
    rc::supervised::checkpoint(rc::supervised::Target::Irq);
#endif
    const auto usb_snap = ctx.usb.snapshot_and_drain();
    const std::uint32_t ms = now_ms();

#ifdef G29_FFB_SUPERVISED_V3
    static unsigned reported{};
    if (usb_snap.boot_count!=reported && usb_snap.stop_epoch &&
        usb_snap.usb_epoch==usb_snap.stop_epoch && usb_snap.stop_sequence) {
      reported=usb_snap.boot_count;
      std::printf("SV3_STOP epoch=%u app_ms=%u\n",usb_snap.stop_epoch,unsigned(ms));
    }
#endif
    if (ctx.mutex) xSemaphoreTake(ctx.mutex, portMAX_DELAY);
    ctx.app.step(ms, usb_snap);
#ifdef G29_FFB_SUPERVISED_V1
    rc::supervised::observe(usb_snap,ms);
#ifdef G29_FFB_SUPERVISED_V4
    if ((usb_snap.native_wait || usb_snap.native_live) &&
        (!ctx.app.cyd_ok(ms) || ctx.app.ui_mode()!=0 || !ctx.storage_ok || ctx.writing ||
         ctx.app.params().is_dirty() || ctx.app.waiting_stop() ||
         (rc::supervised::latched() && !usb_snap.pulse.sign && !usb_snap.pulse.active())))
      ctx.usb.request_ffb_bench(0);
    static unsigned last_rejects=0;
    if (last_rejects!=usb_snap.prepare_rejects) {
      last_rejects=usb_snap.prepare_rejects;
      std::printf(R"({"prepare":false,"reason":"%s"})" "\n",usb_snap.prepare_reason);
    }
    static bool repeat=false;
    const bool again=usb_snap.pulse.follow() && usb_snap.pulse.remaining(ms)>0 && !rc::supervised::latched();
    if (again && !repeat) std::printf("NEXT %u ms | p+ ou p- niveau ms [linux|new]\n",usb_snap.pulse.remaining(ms));
    if (!again && repeat && usb_snap.pulse.phase==Pulse4::Done) std::puts("Fin de fenetre | pulse_prepare");
    repeat=again;
    static auto last_phase=Pulse4::Idle;
    static unsigned hint_ms=0;
    const auto& trial_status=usb_snap.pulse;
    if (last_phase!=trial_status.phase || (trial_status.checking() && ms-hint_ms>=1000)) {
      hint_ms=ms;
      last_phase=usb_snap.pulse.phase;
      if (last_phase==Pulse4::Done || (last_phase==Pulse4::Abort && trial_status.played)) {
#ifdef G29_FFB_DRIVE_V5_1
        const auto& t=trial_status;
        std::printf(R"({"trial_id":%u,"method":"%s","phase":"%s","epoch":%u,"requested_permille":%u,)"
#ifdef G29_FFB_DRIVE_V5_2
            R"("k":%u,"damping":%u,"friction":%u,)"
#endif
#ifdef G29_FFB_DRIVE_V5_3
            R"("step_raw":%u,"step_dt_ms":%u,"step_limit_raw":%u,)"
#endif
            R"("peak":%u,"peak_permille":%u,"updates":%u,"play_ack":%u,"stop_ack":%u,)"
            R"("stop_request_ms":%u,"stop_ack_ms":%u,"samples":%u,"max_gap_ms":%u,"origin_raw":%d,)"
            R"("min_delta_raw":%d,"max_delta_raw":%d,"errors":%u,"reason":"%s","limits":[%u,%u,%u,%u]})" "\n",
            t.seq,t.settings.method(),t.name(),t.epoch,
#ifdef G29_FFB_DRIVE_V5_3
            t.requested_gain(),
#else
            t.settings.cap,
#endif
#ifdef G29_FFB_DRIVE_V5_2
            t.settings.tune.k,t.settings.tune.damping,t.settings.tune.friction,
#endif
#ifdef G29_FFB_DRIVE_V5_3
            t.drive.native.step.peak_raw,t.drive.native.step.peak_ms,t.drive.native.step.peak_limit,
#endif
            t.drive.peak,t.drive.peak_permille(t.settings.mode),t.drive.updates,unsigned(t.play_ack),unsigned(t.stop_ack),
            t.stop_ms,t.ack_ms,t.samples,t.gap,t.origin,t.low,t.high,unsigned(usb_snap.ffb_errors),t.reason(),
            t.limits.max_for(DriveMode::Spring),t.limits.max_for(DriveMode::SpringOffset),
            t.limits.max_for(DriveMode::Positive),t.limits.max_for(DriveMode::Negative));
#elif defined(G29_FFB_DRIVE_V5)
        std::printf(R"({"trial_id":%u,"method":"%s","min_delta_raw":%d,"max_delta_raw":%d,"stop_ack":%u,"stop_request_ms":%u,"stop_ack_ms":%u,"updates":%u,"peak":%u,"reason":"%s"})" "\n",
            trial_status.seq,trial_status.settings.method(),trial_status.low,trial_status.high,
            unsigned(trial_status.stop_ack),trial_status.stop_ms,trial_status.ack_ms,
            trial_status.drive.updates,trial_status.drive.peak,trial_status.reason());
#else
        if (trial_status.overlay_ack) {
          const auto& b=trial_status.overlay_bytes;
          std::printf(R"({"overlay_tx":"%02X%02X%02X%02X%02X%02X%02X","delay_ms":%u})" "\n",
            unsigned(b[0]),unsigned(b[1]),unsigned(b[2]),unsigned(b[3]),unsigned(b[4]),unsigned(b[5]),unsigned(b[6]),trial_status.overlay_delay);
        }
        if (trial_status.play_ack) {
          const auto& b=trial_status.play_bytes;
          std::printf(R"({"method":"%s","play_tx":"%02X%02X%02X%02X%02X%02X%02X"})" "\n",
            trial_status.settings.method(),unsigned(b[0]),unsigned(b[1]),unsigned(b[2]),unsigned(b[3]),unsigned(b[4]),unsigned(b[5]),unsigned(b[6]));
        }
        std::printf(R"({"trial_id":%u,"min_delta_raw":%d,"max_delta_raw":%d,"stop_ack":%u,"stop_ack_ms":%u})" "\n",
            trial_status.seq,trial_status.low,trial_status.high,unsigned(trial_status.stop_ack),trial_status.ack_ms);
#endif
      }
#ifndef G29_FFB_DRIVE_V5
      if (last_phase==Pulse4::Ready && usb_snap.native_live)
        std::puts("READY NATIVE | p+ 1 60 linux ou new | limite globale 60 s | ffb_stop");
      else if (last_phase==Pulse4::Ready) std::printf("READY %u s | p+ ou p- niveau ms [linux|new] | center on | mix S p+ N T [linux|new] | ffb_stop pour annuler\n",Pulse4::ready_ms/1000);
#endif
#ifndef G29_FFB_DRIVE_V5_3
      if (last_phase==Pulse4::Abort && trial_status.can_prepare())
        std::puts("Apres STOP et recentrage, relancer pulse_prepare si aucun defaut.");
#endif
      // Do not block the station on console I/O during the pulse.
      if (last_phase==Pulse4::Left || last_phase==Pulse4::Right || last_phase==Pulse4::Center ||
          last_phase==Pulse4::Ready || last_phase==Pulse4::Done || last_phase==Pulse4::Abort)
        std::printf(R"({"phase":"%s","delta_raw":%d,"remaining_ms":%u,"reason":"%s"})" "\n",
                    trial_status.name(),trial_status.raw-trial_status.center,
                    trial_status.checking()?trial_status.step_remaining(ms):trial_status.remaining(ms),
                    trial_status.reason());
    }
    if ((usb_snap.pulse.active() || usb_snap.pulse.follow()) && (!ctx.app.cyd_ok(ms) || ctx.app.ui_mode()!=0 || !ctx.storage_ok || ctx.writing ||
        ctx.app.params().is_dirty() || ctx.app.waiting_stop() || !ctx.app.qualification().steering_qualified))
      ctx.usb.request_ffb_bench(0);
#endif
#endif
    if (ctx.app.take_calibration_stop()) ctx.usb.request_ffb_bench(0);
    if (!worker) ctx.app.save_failed();
    // Actual HID observations at rest, only during passive calibration.
    static std::uint32_t poll=0;
    if (ctx.app.ui_mode()==2 && ms-poll>=25) {
      ctx.usb.request_get_report();
      poll=ms;
    }

    if (epoch && elapsed_ms(ms,last_hello)<1000 && ctx.app.should_emit_snapshot(ms)) {
      auto snap = ctx.app.build_snapshot(ms);
#ifdef G29_FFB_SUPERVISED_V1
      if (rc::supervised::latched() && snap.reason!=Reason::Usb && usb_snap.ffb_state!=3) snap.reason=Reason::FfbLocked;
#endif
      const UartFrame frame{{UartType::Snapshot, boot, epoch, seq}, snap};
      const auto enc = codec.encode_uart(frame, Direction::StationToCyd, {tx_buf.data(), tx_buf.size()});
      if (enc.value.has_value()) {
        uart_write_bytes(kUartPort, tx_buf.data(), *enc.value);
        ctx.app.mark_snapshot_sent(ms);
        ++seq;
      } else {
        ++ctx.app.stats().uart_tx_errors;
      }
    }

    if (epoch && elapsed_ms(ms,last_hello)<1000 && ctx.app.should_emit_diag(ms)) {
      const auto diag = ctx.app.build_diag(seq > 1 ? seq - 1 : 1);
      const UartFrame frame{{UartType::Diag, boot, epoch, seq}, diag};
      const auto enc = codec.encode_uart(frame, Direction::StationToCyd, {tx_buf.data(), tx_buf.size()});
      if (enc.value.has_value()) {
        uart_write_bytes(kUartPort, tx_buf.data(), *enc.value);
        ctx.app.mark_diag_sent(ms);
        ++seq;
      } else {
        ++ctx.app.stats().uart_tx_errors;
      }
    }
    if (ctx.mutex) xSemaphoreGive(ctx.mutex);

    const int len = uart_read_bytes(kUartPort, rx_buf.data(), rx_buf.size(), pdMS_TO_TICKS(10));
    if (len > 0) {
      if (ctx.mutex) xSemaphoreTake(ctx.mutex, portMAX_DELAY);
      for (int i = 0; i < len; ++i) {
        const auto maybe_dec = rx.feed(rx_buf[static_cast<std::size_t>(i)], Direction::CydToStation);
        if (maybe_dec.has_value()) {
          if (maybe_dec->value && maybe_dec->value->header.type == UartType::Hello) {
            const auto next=maybe_dec->value->header.cyd_epoch;
            if (next && next!=epoch) {
              epoch=next; seq=1;
              ctx.app.set_cyd_epoch(epoch);
              ESP_LOGI(kTag, "CYD HELLO received");
            }
            if (next) last_hello=ms;
          } else if (maybe_dec->value.has_value() && maybe_dec->value->header.type == UartType::UiStatus) {
            if (const auto* ui = std::get_if<UiStatus>(&maybe_dec->value->payload)) {
              ctx.app.on_ui_status(*ui, maybe_dec->value->header.station_boot, maybe_dec->value->header.cyd_epoch, ms);
            }
          } else if (maybe_dec->error != Reject::None) {
            ++ctx.app.stats().uart_rx_errors;
          }
        }
      }
      if (ctx.mutex) xSemaphoreGive(ctx.mutex);
    }

#ifdef G29_FFB_SUPERVISED_V1
    ++rc::supervised::station_cycles;
#endif
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
