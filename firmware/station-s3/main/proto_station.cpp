#include "contracts/types.hpp"
#include "proto_control.hpp"
#include "proto_ffb.hpp"
#include "radio/prototype.hpp"
#if !defined(RC_CONTROLS_QUALIFIED) && !defined(RC_FFB_QUALIFIED)
#include "radio/setup_probe.hpp"
#endif
#include "esp_task_wdt.h"

extern "C" void station_rtc_start(void);
extern "C" void station_rtc_feed(void);
#include "station_core/station_core.hpp"
#include "usb_runtime.hpp"
#include "wire/codec.hpp"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#ifdef RC_D1_RADIO_BENCH
#include "d1_bench.hpp"
#include "sdkconfig.h"
#if defined(RC_CONTROLS_QUALIFIED) || defined(RC_FFB_QUALIFIED) || defined(RC_ISOLATED_IMU_BENCH)
#error "RC_D1_RADIO_BENCH is an isolated profile without driving or FFB qualifications"
#endif
#if defined(CONFIG_ESP_WIFI_NVS_ENABLED) || defined(CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE) || \
    defined(CONFIG_ESP_PHY_INIT_DATA_IN_PARTITION)
#error "RC_D1_RADIO_BENCH requires Wi-Fi and PHY without persistence; use a fresh SDKCONFIG"
#endif
#else
#include "nvs.h"
#include "nvs_flash.h"
#endif
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <cstring>

namespace {

using namespace rc::contracts;
using namespace rc::station;
using namespace rc::usb;
using namespace rc::wire;
using namespace rc::prototype;

#ifdef RC_D1_RADIO_BENCH
constexpr bool kD1Bench=true;
static_assert(!Ffb::qualified, "No USB force lease on the D1 radio bench");
#else
constexpr bool kD1Bench=false;
#endif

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
  bool writing=false, storage_ok=false, failed=false, inhibited=false, record_seen=false;
  std::uint32_t last_command_ms=0;
#ifndef RC_D1_RADIO_BENCH
  nvs_handle_t nvs{};
#endif
};

#ifndef RC_D1_RADIO_BENCH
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
    if ((!ctx.record_seen && !ctx.app.calibrated_here()) || ctx.inhibited || !params.is_dirty() || params.is_editing() || now-changed<750 ||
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
    ctx.failed=!ok;
    if (ok) ctx.record_seen=true;
    ctx.storage_ok=ok;
    if (ok) ctx.app.saved(rev);
    else { ctx.app.save_failed(); ESP_LOGE(kTag,"NVS verification failed"); }
    xSemaphoreGive(ctx.mutex);
    if (!ok) vTaskDelay(pdMS_TO_TICKS(5000));
  }
}
#endif

class Panel {
 public:
  Display display{};
  explicit Panel(std::uint64_t boot) : boot_(boot) {}
  bool read(StationApp& app, unsigned ms) {
    std::array<std::uint8_t,256> data{};
    const int n=uart_read_bytes(kUartPort,data.data(),data.size(),0);
    bool interrupted=false;
    for (int k=0;k<n;++k) {
      auto r=rx_.feed(data[k],Direction::CydToStation);
      if (!r || !r->value) continue;
      const auto& frame=*r->value;
      const auto& h=frame.header;
      if (h.type==UartType::Hello && display.hello(h.cyd_epoch)) {
        app.set_cyd_epoch(display.epoch);
        seq_=1;
        interrupted=true;
      }
      if (auto* u=std::get_if<UiStatus>(&frame.payload)) {
        if (display.status(h,*u,boot_,ms)) {
          if (!app.on_ui_status(*u,boot_,h.cyd_epoch,ms) || u->render_fault) {
            display.health={}; interrupted=true;
          }
        }
      }
    }
    return interrupted;
  }
  void send(StationApp& app,const Snapshot& snap,unsigned ms) {
    if (!display.epoch) return;
    const bool priority=app.should_emit_snapshot(ms);
    if (!priority && (!app.should_emit_diag(ms) || seq_==1)) return;
    UartFrame frame{{priority?UartType::Snapshot:UartType::Diag,boot_,display.epoch,seq_},{}};
    if (priority) frame.payload=snap;
    else frame.payload=app.build_diag(last_snapshot_);
    std::array<std::uint8_t,kMaxCobsBytes+1> data{};
    auto packet=codec_.encode_uart(frame,Direction::StationToCyd,{data.data(),data.size()});
    std::size_t free=0;
    if (!packet.value || uart_get_tx_buffer_free_size(kUartPort,&free)!=ESP_OK ||
        free<*packet.value+64 || uart_write_bytes(kUartPort,data.data(),*packet.value)!=int(*packet.value)) {
      ++app.stats().uart_tx_errors; return;
    }
    if (priority) {
      display.sent(seq_,ms); last_snapshot_=seq_; app.mark_snapshot_sent(ms);
    } else app.mark_diag_sent(ms);
    ++seq_;
  }
 private:
  std::uint64_t boot_;
  Codec codec_{};
  UartReceiver rx_{};
  unsigned seq_{1},last_snapshot_{};
};

int pedal(unsigned raw,int rest,int full) {
  return std::clamp(1000*(rest-int(raw))/(rest-full),0,1000);
}
void sample(Frame& f,const UsbRuntimeSnapshot& u,const StationApp& app) {
  const auto& c=app.params().calibration();
  if (!c.valid() || !u.hid_batch_valid || u.hid_dropped || !u.last_report_valid ||
      !u.interface_claimed || !u.usb_epoch || u.state!=UsbHostState::NativeReady ||
      f.now-u.last_report_ms>=100) return;
  const auto decode=[&](const std::uint8_t* src,std::size_t n) {
    auto r=rc::g29::decode_native_report(src,n);
    if (!r) return WheelInput{};
    f.observed|=r->buttons_mask;
    f.offset=int(r->steering_le16)-int(c.center);
    return axes(r->steering_le16,c.left,c.center,c.right,app.params().get(ParamId::WheelRangeDeg),
                pedal(r->pedals[0],c.rest[0],c.full[0]),pedal(r->pedals[1],c.rest[1],c.full[1]));
  };
  for (const auto& event:u.hid_batch) {
    if (event.epoch!=u.usb_epoch || f.now-event.timestamp_ms>=100 || event.size!=12) return;
    auto w=decode(event.data.data(),event.size);
    if (!w.valid) return;
    if (!rc::safety::neutral(w)) f.batch_neutral=false;
  }
  if (u.last_report_bytes.size()!=12) return;
  f.wheel=decode(u.last_report_bytes.data(),u.last_report_bytes.size());
  f.wheel.received_ms=u.last_report_ms;
  f.wheel.input_epoch=u.usb_epoch;
}

void run(AppContext& ctx,rc::radio::EspNowBackend* radio,std::uint64_t boot) {
  static std::optional<rc::radio::Session> session;
#ifdef RC_D1_RADIO_BENCH
  if (radio) {
    static d1_bench::Backend guarded(*radio);
    session.emplace(rc::radio::Role::Station,guarded);
    session->inhibit_driving(true); // Set before the first poll; survives invalidate()/begin().
  }
#else
  if (radio) session.emplace(rc::radio::Role::Station,*radio);
#endif
  static Panel panel(boot);
  Control control;
#if !defined(RC_CONTROLS_QUALIFIED) && !defined(RC_FFB_QUALIFIED)
  static rc::radio::SetupProbe probe;
  probe.start('S');
#endif
  Ffb ffb;
  unsigned last_attempt=now_ms()-600, last_tx=now_ms()-20, usb_count=0, last_buttons=0;
  bool tx_failed=false;
  static_assert(configTICK_RATE_HZ==1000, "Use a fresh prototype sdkconfig");
  esp_task_wdt_config_t cfg{};
  cfg.timeout_ms=200;
  cfg.idle_core_mask=(1u<<portNUM_PROCESSORS)-1;
  cfg.trigger_panic=true;
  ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&cfg));
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  station_rtc_start();
  TickType_t tick=xTaskGetTickCount();
  for (;;) {
    auto u=ctx.usb.snapshot_and_drain();
    Frame f{};
    f.now=now_ms();
    if (session) {
      session->input_epoch_changed(u.usb_epoch);
      f.now=radio->poll(*session,f.now);
      f.link=session->observation(f.now);
      if (!f.link.session.valid && f.now-last_attempt>=550 && radio->tx_available()) {
        session->begin(f.now); last_attempt=f.now;
      }
      f.lost=session->take_stop();
    }
    f.lost|=tx_failed; tx_failed=false;
#ifdef RC_D1_RADIO_BENCH
    // Panel interruptions also set f.lost for safety, not for radio diagnostics.
    const bool radio_lost=f.lost;
#endif
    auto& app=ctx.app;
    xSemaphoreTake(ctx.mutex,portMAX_DELAY);
    const bool replaced=panel.read(app,f.now);
    f.ui=panel.display.health;
    if (replaced) { f.ui={}; f.lost=true; }
    const bool active=driving(control.state());
    app.lock_controls(kD1Bench || active || (linked(f) && driving(f.link.remote_state)));
    app.vehicle_visible(linked(f));
    f.configured=ctx.storage_ok;
    f.save_failed=ctx.failed;
    f.busy=ctx.writing;
    f.stop_verified=ffb.ready(u);
    f.transport_fault=ffb.fault(u);
    f.ffb_qualified=Ffb::qualified;
#ifdef RC_CONTROLS_QUALIFIED
    f.controls_qualified=true;
#endif
    sample(f,u,app);
#ifndef RC_D1_RADIO_BENCH
    const bool service=f.configured && !active && !f.lost && !u.ffb_state && can_service(f);
    app.imu_context(f.now,f.link.session,service,
                    f.batch_neutral && rc::safety::neutral(f.wheel),esp_random());
    if (session) {
      if (auto evt=session->take_service()) {
        if (auto* status=std::get_if<ImuCalStatus>(&evt->frame.payload))
          app.imu_status(*status,evt->received_ms);
      }
    }
#endif
    app.step(f.now,u);
#ifndef RC_D1_RADIO_BENCH
    if (!ctx.record_seen && app.params().is_dirty()) app.defer_calibration_save();
    if (app.take_calibration_stop()) ctx.usb.request_ffb_bench(0);
#endif
    const auto& q=app.qualification();
    const bool hid_ready=f.wheel.valid && q.report_fresh && q.pedals_qualified &&
        q.buttons_qualified && q.usb_native_ready;
    f.wheel.valid=!kD1Bench && hid_ready && q.steering_qualified;
    f.held=app.held_this_step(); f.observed|=app.observed_this_step();
    f.pressed=app.pressed_this_step(); f.released=app.released_this_step();
    f.button_block=!app.last_decoded().valid || app.last_decoded().dpad_nibble!=8;
    f.panel=app.build_snapshot(f.now);
    const bool exit=!kD1Bench && app.take_imu_reset();
    f.calibration=app.imu_visible() || app.waiting_stop() || app.ui_mode()==2 || exit;
    auto out=control.step(f);
#ifdef RC_D1_RADIO_BENCH
    out.command=d1_bench::command(out.safety);
#else
    if (exit && out.command.flags!=kCommandStop) out.command={0,0,0,kCommandDisarm};
#endif
    if (session) {
#ifndef RC_D1_RADIO_BENCH
      session->inhibit_driving(app.imu_active());
#endif
      if (f.link.session.valid) {
        const auto flags=out.command.flags;
        const bool urgent=flags==kCommandStop || flags==kCommandDisarm || flags==kCommandArm;
        if (urgent || (f.now-last_tx>=20 && radio->tx_available())) {
          if (!radio->tx_available() || !session->send_command(out.command,f.now,u.usb_epoch)) {
            session->invalidate(); tx_failed=true;
          } else last_tx=f.now;
        }
#ifndef RC_D1_RADIO_BENCH
        else if (app.imu_active() && radio->tx_available()) {
          if (auto req=app.imu_request(f.now)) {
            if (!session->send_service(*req,f.now)) { session->invalidate(); tx_failed=true; }
          }
        }
#endif
        if (out.invalidate || exit) session->invalidate();
      }
    }
#ifdef RC_D1_RADIO_BENCH
    // RCCHK1 needs fresh telemetry and ACK progress on the same tuple AFTER
    // TX / STOP / DISARM. Never restore the link cleared below for safety.
    const bool probe_link=!radio_lost && session && linked(f) &&
        rc::safety::same_session(f.link.session,session->observation(f.now).session);
#endif
    if (tx_failed || f.lost || exit || out.invalidate) {
      out.model.allowed=false;
      out.safety.ffb_allowed=false;
      f.link={};
    }
#ifdef RC_D1_RADIO_BENCH
    // No FFB calculation or lease, including during local UI interactions.
    const FfbOutput force{0,false,false,true};
#else
    auto force=ffb.step(u,out.model,f.link.session,out.safety.run_allowed,
                        app.params().calibration().center);
    if (ffb.fault(u) && out.safety.run_allowed && session) {
      session->send_command({0,0,0,kCommandStop},f.now);
      session->invalidate(); tx_failed=true;
    }
    ctx.inhibited=driving(out.safety.state) || app.imu_visible() || u.ffb_state!=0;
    if (ctx.inhibited) ctx.last_command_ms=f.now;
#endif
    auto snap=project(f,out,force,session?session->status(f.now).rtt_ms:std::nullopt);
#ifdef RC_D1_RADIO_BENCH
    // A verified, idle USB host is diagnostic evidence, not steering authority.
    const bool usb_ready=hid_ready && f.stop_verified && !u.ffb_state;
    snap.flags|=1u<<10; // BENCH: hide the unqualified steering axis on CYD.
    if (usb_ready) {
      snap.flags|=1; snap.validity|=2;
      snap.accel=f.panel.accel; snap.brake=f.panel.brake;
    }
#elif !defined(RC_CONTROLS_QUALIFIED) && !defined(RC_FFB_QUALIFIED)
    const bool usb_ready=f.stop_verified && f.wheel.valid;
    const bool probe_link=linked(f);
#endif
    panel.send(app,snap,f.now);
#if !defined(RC_CONTROLS_QUALIFIED) && !defined(RC_FFB_QUALIFIED)
    probe.sample(f.now,probe_link,rc::safety::fresh(f.ui,f.now,500,true),
                 usb_ready,f.configured && !f.save_failed);
#endif
    xSemaphoreGive(ctx.mutex);
    if (!active && !driving(out.safety.state) && last_buttons!=f.held) {
      last_buttons=f.held;
      ESP_LOGI(kTag,"G29 buttons=0x%07x",last_buttons);
    }
    const auto cycles=rc::usb::proto::usb_cycles.load();
    if (cycles!=usb_count) {
      usb_count=cycles;
      ESP_ERROR_CHECK(esp_task_wdt_reset());
      station_rtc_feed();
    }
    if (!xTaskDelayUntil(&tick,pdMS_TO_TICKS(10))) {
      tick=xTaskGetTickCount();
      vTaskDelay(1);
    }
  }
}
} // namespace

extern "C" void app_main() {
  init_uart();
#ifndef RC_D1_RADIO_BENCH
  ESP_ERROR_CHECK(nvs_flash_init()); // preserve existing wheel calibration even on failure
#endif
  auto* radio=rc::radio::start_prototype(rc::radio::Role::Station);
  std::uint64_t boot{};
  esp_fill_random(&boot,sizeof(boot));
  ESP_ERROR_CHECK(boot?ESP_OK:ESP_FAIL);
  static AppContext ctx(boot);
  ctx.mutex=xSemaphoreCreateMutex();
  ESP_ERROR_CHECK(ctx.mutex?ESP_OK:ESP_ERR_NO_MEM);
#ifndef RC_D1_RADIO_BENCH
  ESP_ERROR_CHECK(nvs_open("rc_station",NVS_READWRITE,&ctx.nvs));
  BenchRecord data{};
  ctx.storage_ok=read_record(ctx.nvs,data) && ctx.app.restore(data);
  ctx.record_seen=ctx.storage_ok;
#endif
  ctx.app.proto_enabled(true);
  ctx.app.prototype_steering(!kD1Bench);
  ESP_ERROR_CHECK(ctx.usb.start()?ESP_OK:ESP_FAIL);
#ifdef RC_D1_RADIO_BENCH
  ESP_LOGI(kTag,"RC_D1_RADIO_BENCH G29/CYD radio=%u RAM only; ARM/RUN/service/FFB OFF",
           unsigned(radio!=nullptr));
#else
  ESP_ERROR_CHECK(xTaskCreate(storage_task,"station_store",4096,&ctx,2,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
  ESP_LOGI(kTag,"Prototype G29, radio=%u record=%u ffb_build=%u",unsigned(radio!=nullptr),
           unsigned(ctx.storage_ok),unsigned(Ffb::qualified));
#endif
  run(ctx,radio,boot);
}
