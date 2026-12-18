#include "usb_diagnostic.hpp"
#include "usb_idf_host.hpp"
#include "board_profile.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>
#include <cstdio>

namespace rc::usb {
namespace {
constexpr const char* kTag = "diag_usb";
constexpr uint8_t kRxBufSize = 255;
constexpr int kUartBufSize = 1024;
constexpr TickType_t kDelay = pdMS_TO_TICKS(10);

std::atomic<bool> mode_switch_requested{false};

void uart_task(void* arg) {
  auto* parser = static_cast<PassiveParser*>(arg);
  uint8_t data[kRxBufSize];
  for (;;) {
    const int len = uart_read_bytes(UART_NUM_0, data, sizeof(data), kDelay);
    for (int i = 0; i < len; ++i) {
      const char* reply = parser->feed(static_cast<char>(data[i]));
      if (reply) std::printf("%s\n", reply);
    }
    if (parser->take_mode_switch()) {
      mode_switch_requested.store(true, std::memory_order_release);
    }
  }
}

void setup_uart(PassiveParser& parser) {
  uart_config_t cfg{};
  cfg.baud_rate = 115200;
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_DISABLE;
  cfg.stop_bits = UART_STOP_BITS_1;
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  uart_driver_install(UART_NUM_0, kUartBufSize, 0, 0, nullptr, 0);
  uart_param_config(UART_NUM_0, &cfg);
  xTaskCreate(uart_task, "diag_uart", 4096, &parser, 5, nullptr);
}

const char* switch_state_name(ModeSwitchState s) {
  switch (s) {
    case ModeSwitchState::Idle:          return "idle";
    case ModeSwitchState::Cmd1Pending:   return "cmd1_pending";
    case ModeSwitchState::Delay:         return "delay";
    case ModeSwitchState::Cmd2Pending:   return "cmd2_pending";
    case ModeSwitchState::WaitReconnect: return "wait_reconnect";
    case ModeSwitchState::Done:          return "done";
    case ModeSwitchState::Failed:        return "failed";
  }
  return "unknown";
}

void log_state(const Transport& t, const IdfHost& host, uint32_t epoch) {
  const auto& iface = t.iface();
  std::printf(
      "{\"kind\":\"log\",\"event\":\"usb_state\",\"epoch\":%u,\"connected\":%s,"
      "\"compat_mode\":%s,\"error\":%u",
      static_cast<unsigned>(epoch),
      t.connected() ? "true" : "false",
      t.compat_mode() ? "true" : "false",
      static_cast<unsigned>(t.error()));
  if (host.observed_vid() || host.observed_pid()) {
    std::printf(",\"observed_vid\":%u,\"observed_pid\":%u",
                host.observed_vid(), host.observed_pid());
  } else if (t.connected()) {
    std::printf(",\"observed_vid\":%u,\"observed_pid\":%u", kVendorLogitech, iface.pid);
  }
  if (host.observed_bcd_device()) {
    std::printf(",\"observed_bcd\":%u", host.observed_bcd_device());
  }
  if (t.connected()) {
    std::printf(",\"interface\":%u,\"endpoint\":%u,\"packet_bytes\":%u,"
                "\"descriptor_bytes\":%u",
                iface.number, iface.endpoint, iface.packet_bytes,
                iface.descriptor_bytes);
  }
  if (host.mode_switch_state() != ModeSwitchState::Idle) {
    std::printf(",\"mode_switch\":\"%s\"", switch_state_name(host.mode_switch_state()));
  }
  std::printf("}\n");
}

void host_task(void*) { IdfHost::daemon(); }
}  // namespace

void run(const Hardware& hw, contracts::G29Report& latest) {
  Transport transport;
  IdfHost host(transport);
  if (host.start() != ESP_OK) {
    ESP_LOGE(kTag, "host start failed");
    return;
  }
  if (xTaskCreate(host_task, "usb_host", 4096, nullptr, 10, nullptr) != pdPASS) {
    ESP_LOGE(kTag, "host task failed");
    return;
  }
  PassiveParser parser(transport, hw, latest);
  setup_uart(parser);
  uint32_t last_epoch = transport.epoch() - 1;
  for (;;) {
    const uint32_t ms = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
    host.step(ms);
    if (mode_switch_requested.exchange(false, std::memory_order_acq_rel)) {
      const bool ok = host.start_mode_switch();
      std::printf(
          "{\"kind\":\"log\",\"event\":\"mode_switch_request\","
          "\"accepted\":%s,\"attempts\":%u,\"bcd_device\":\"0x%04X\","
          "\"g29_identified\":%s}\n",
          ok ? "true" : "false",
          host.mode_switch_attempts(),
          host.observed_bcd_device(),
          transport.iface().bcd_device == kBcdDeviceG29Compat ? "true" : "false");
    }
    if (transport.epoch() != last_epoch) {
      last_epoch = transport.epoch();
      log_state(transport, host, last_epoch);
    }
    vTaskDelay(kDelay);
  }
}

}  // namespace rc::usb

// L'existence du symbole d'entrée ESP-IDF reste vérifiée en CI.
extern "C" void app_main() {
  static rc::usb::Hardware hw;
  static rc::usb::contracts::G29Report latest;
  rc::usb::run(hw, latest);
}
