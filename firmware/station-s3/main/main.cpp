#include "contracts/types.hpp"
#include "station_core/station_core.hpp"
#include "usb_runtime.hpp"
#include "wire/codec.hpp"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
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
};

void console_task(void* arg) {
  auto* ctx = static_cast<AppContext*>(arg);
  std::array<char, 128> line{};
  std::size_t pos = 0;
  while (true) {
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
        if (ctx->mutex) xSemaphoreTake(ctx->mutex, portMAX_DELAY);
#ifdef RC_FFB_PREFLIGHT
        int ffb_cmd=kFfbBenchNoRequest;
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
        if (ffb_cmd!=kFfbBenchNoRequest || std::strncmp(line.data(),"ffb_test ",9)==0) {
          const bool ok=ffb_cmd!=kFfbBenchNoRequest &&
              (ffb_cmd==0 || ctx->app.qualification().steering_qualified) &&
              ctx->usb.request_ffb_bench(ffb_cmd);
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
    } else if (pos + 1 < line.size()) {
      line[pos++] = static_cast<char>(c);
    }
  }
}

} // namespace

extern "C" void app_main() {
  init_uart();
  std::uint64_t boot{};
  esp_fill_random(&boot, sizeof(boot));
  if (!boot) boot=1;
  static AppContext ctx(boot);
  std::uint64_t epoch=0;
  std::uint32_t last_hello=0;
  ctx.mutex = xSemaphoreCreateMutex();
  ESP_ERROR_CHECK(ctx.usb.start() ? ESP_OK : ESP_FAIL);
  xTaskCreate(console_task, "station_console", 4096, &ctx, 4, nullptr);

  Codec codec;
  UartReceiver rx;
  std::uint32_t seq = 1;
  std::array<std::uint8_t, kMaxCobsBytes + 1> tx_buf{};
  std::array<std::uint8_t, 128> rx_buf{};

  ESP_LOGI(kTag, "station-s3 V1 started (TX=%d RX=%d baud=%d, bench-only)",
           kTxGpio, kRxGpio, kUartBaud);

  while (true) {
    const auto usb_snap = ctx.usb.snapshot_and_drain();
    const std::uint32_t ms = now_ms();

    if (ctx.mutex) xSemaphoreTake(ctx.mutex, portMAX_DELAY);
    ctx.app.step(ms, usb_snap);

    if (epoch && elapsed_ms(ms,last_hello)<1000 && ctx.app.should_emit_snapshot(ms)) {
      const auto snap = ctx.app.build_snapshot(ms);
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

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
