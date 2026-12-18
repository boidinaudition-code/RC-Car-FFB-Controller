#include "usb_diagnostic.hpp"
#include "usb_idf_host.hpp"
#include "board_profile.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_idf_version.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <atomic>
#include <cstdio>
#include <cstring>

namespace rc::usb {
#if !CONFIG_ESP_CONSOLE_UART_DEFAULT || !CONFIG_ESP_CONSOLE_SECONDARY_NONE
#error "USB Host diagnostic requires UART0 only, no secondary native USB console"
#endif
static_assert(board::station::usb_dm==19 && board::station::usb_dp==20);
namespace {
constexpr std::size_t kJsonBytes=2560;
struct Message { char text[kJsonBytes]{}; bool capture{}; std::uint32_t epoch{}, generation{}; };
Transport transport;
Diagnostic diagnostic;
IdfHost host(transport);
QueueHandle_t commands, messages, uart_events;
std::atomic<bool> stop_requested{false};
std::atomic<bool> library_failed{false};
std::atomic<bool> mode_switch_requested{false};
std::atomic<std::uint32_t> tx_drops{0}, command_drops{0}, parser_rejects{0}, uart_errors{0};
std::atomic<std::uint32_t> current_epoch{0}, capture_generation{0};
std::uint32_t now_ms() { return static_cast<std::uint32_t>(esp_timer_get_time()/1000); }
void publish(const Message& m) { if (xQueueSend(messages,&m,0)!=pdTRUE) ++tx_drops; }
void uart_tx(void*) {
  Message m;
  for (;;) {
    if (xQueueReceive(messages,&m,portMAX_DELAY)!=pdTRUE) continue;
    if (m.capture && (m.epoch!=current_epoch.load() || m.generation!=capture_generation.load())) continue;
    const auto size=std::strlen(m.text);
    if (uart_write_bytes(UART_NUM_0,m.text,size)!=static_cast<int>(size)) ++uart_errors;
  }
}
void uart_rx(void*) {
  PassiveParser parser;
  std::uint8_t byte{};
  std::uint32_t rejected=0;
  for (;;) {
    uart_event_t event{};
    while (xQueueReceive(uart_events,&event,0)==pdTRUE) {
      if (event.type==UART_FIFO_OVF || event.type==UART_BUFFER_FULL || event.type==UART_BREAK ||
          event.type==UART_PARITY_ERR || event.type==UART_FRAME_ERR) {
        ++uart_errors;
        // Perte de transport : invalider la ligne et rejeter jusqu'au LF suivant.
        const std::uint8_t invalid=0;
        parser.feed({&invalid,1},now_ms());
        uart_flush_input(UART_NUM_0);
      }
    }
    const int n=uart_read_bytes(UART_NUM_0,&byte,1,pdMS_TO_TICKS(20));
    const auto now=now_ms();
    if (n<0) { ++uart_errors; continue; }
    parser.feed({&byte,n==1?1u:0u},now);
    parser_rejects=parser.rejected();
    if (rejected!=parser.rejected()) {
      rejected=parser.rejected();
      Message error;
      std::snprintf(error.text,sizeof(error.text),"{\"kind\":\"response\",\"req_id\":null,\"status\":\"ERR\",\"code\":\"BAD_SYNTAX\",\"data\":null}\n");
      publish(error);
    }
    if (parser.take_stop()) { stop_requested=true; xQueueReset(commands); }
    if (parser.take_mode_switch()) { mode_switch_requested=true; }
    if (auto c=parser.take_command()) {
      if (xQueueSend(commands,&*c,0)!=pdTRUE) ++command_drops;
    }
  }
}
void library_task(void*) {
  for (;;) {
    std::uint32_t flags=0;
    const auto e=usb_host_lib_handle_events(portMAX_DELAY,&flags);
    if (e!=ESP_OK && e!=ESP_ERR_TIMEOUT) {
      library_failed=true;
      vTaskSuspend(nullptr); // pas de boucle d'erreur ni de réouverture automatique
    }
  }
}
void client_task(void*) {
  ESP_ERROR_CHECK(host.start());
  Message m;
  std::uint32_t previous_epoch=0;
  bool was_capturing=false;
  for (;;) {
    const auto now=now_ms();
    if (library_failed.exchange(false)) host.abort();
    host.step(now);
    current_epoch=transport.epoch();
    if (previous_epoch!=transport.epoch()) {
      previous_epoch=transport.epoch(); ++capture_generation;
      std::snprintf(m.text,sizeof(m.text),"{\\"kind\\":\\"log\\",\\"event\\":\\"usb_state\\",\\"epoch\\":%lu,\\"connected\\":%s,\\"compat_mode\\":%s,\\"error\\":%u,\\"observed_vid\\":%u,\\"observed_pid\\":%u,\\"observed_bcd\\":\\"0x%04x\\",\\"mode_switch\\":\\"%s\\"}\\n",
        static_cast<unsigned long>(transport.epoch()),transport.connected()?"true":"false",transport.compat_mode()?"true":"false",static_cast<unsigned>(transport.error()),host.observed_vid(),host.observed_pid(),static_cast<unsigned>(host.observed_bcd_device()),([&]()->const char*{switch(host.mode_switch_state()){case rc::usb::ModeSwitchState::Idle:return "idle";case rc::usb::ModeSwitchState::WaitReconnect:return "wait";case rc::usb::ModeSwitchState::Done:return "done";case rc::usb::ModeSwitchState::Failed:return "failed";default:return "switching";}})());
      m.capture=false; publish(m);
    }
    if (stop_requested.exchange(false)) {
      diagnostic.stop(transport); xQueueReset(commands); ++capture_generation;
      std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"response\",\"req_id\":null,\"status\":\"OK\",\"code\":\"OK\",\"data\":{\"ffb_allowed\":false,\"capture_stopped\":true}}\n");
      m.capture=false; publish(m);
    }
    if (mode_switch_requested.exchange(false)) {
      if (diagnostic.service() && transport.compat_mode()) {
        const bool ok=host.start_mode_switch();
        std::snprintf(m.text,sizeof(m.text),
          "{\"kind\":\"log\",\"event\":\"mode_switch_request\","
          "\"accepted\":%s,\"attempts\":%u,\"bcd_device\":\"0x%04x\","
          "\"g29_bcd_expected\":\"0x%04x\",\"g29_identified\":%s}\n",
          ok?"true":"false",
          host.mode_switch_attempts(),
          static_cast<unsigned>(host.observed_bcd_device()),
          static_cast<unsigned>(rc::usb::kBcdDeviceG29Compat),
          (host.observed_bcd_device()==rc::usb::kBcdDeviceG29Compat)?"true":"false");
        m.capture=false; publish(m);
      } else {
        std::snprintf(m.text,sizeof(m.text),
          "{\"kind\":\"log\",\"event\":\"mode_switch_rejected\","
          "\"reason\":\"%s\"}\n",
          !diagnostic.service()?"not_in_service_mode":
          !transport.compat_mode()?"not_compat_mode":"unknown");
        m.capture=false; publish(m);
      }
    }
    contracts::ConsoleCommand command{};
    if (xQueueReceive(commands,&command,0)==pdTRUE) {
      const bool capture_before=transport.capturing();
      diagnostic.handle(command,transport,now,m.text,sizeof(m.text),
                        host.mode_switch_state(),host.observed_bcd_device(),
                        host.mode_switch_attempts());
      m.capture=false; publish(m);
      if (command.verb==contracts::ConsoleVerb::Version) {
        char digest[65]; hex(esp_app_get_description()->app_elf_sha256,32,digest);
        std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"log\",\"event\":\"usb_build\",\"idf\":\"%u.%u.%u\",\"elf_sha256\":\"%s\",\"reset_reason\":%u}\n",
          ESP_IDF_VERSION_MAJOR,ESP_IDF_VERSION_MINOR,ESP_IDF_VERSION_PATCH,digest,static_cast<unsigned>(esp_reset_reason()));
        publish(m);
      }
      if (command.verb==contracts::ConsoleVerb::Health) {
        std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"log\",\"event\":\"usb_console_health\",\"tx_dropped\":%lu,\"commands_dropped\":%lu,\"parser_rejected\":%lu,\"uart_errors\":%lu,\"heap_internal\":%u,\"stack_free\":%u}\n",
          static_cast<unsigned long>(tx_drops.load()),static_cast<unsigned long>(command_drops.load()),
          static_cast<unsigned long>(parser_rejects.load()),static_cast<unsigned long>(uart_errors.load()),
          static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        publish(m);
      }
      if (command.verb==contracts::ConsoleVerb::ServiceExit ||
          (command.verb==contracts::ConsoleVerb::Capture && transport.capturing() && !capture_before)) ++capture_generation;
    }
    Report r;
    if (transport.take_capture(r)) {
      char raw[kReportBytes*2+1]; hex(r.bytes.data(),r.size,raw);
      std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"log\",\"event\":\"usb_report\",\"epoch\":%lu,\"local_ms\":%lu,\"size\":%u,\"raw_hex\":\"%s\"}\n",
        static_cast<unsigned long>(r.epoch),static_cast<unsigned long>(r.local_ms),static_cast<unsigned>(r.size),raw);
      m.capture=true; m.epoch=r.epoch; m.generation=capture_generation; publish(m);
    }
    if (was_capturing && !transport.capturing()) {
      m.capture=false;
      std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"log\",\"event\":\"usb_capture_end\",\"epoch\":%lu,\"capture_dropped\":%lu,\"tx_dropped_total\":%lu,\"sample_limit_reached\":%s}\n",
        static_cast<unsigned long>(transport.epoch()),static_cast<unsigned long>(transport.dropped()),static_cast<unsigned long>(tx_drops.load()),transport.capture_limit_reached()?"true":"false");
      publish(m);
    }
    was_capturing=transport.capturing();
    vTaskDelay(1);
  }
}
} // namespace
void start_passive_host() {
  // UART0 43/44 via pont USB-UART ; ni USB Serial/JTAG natif ni UART CYD 17/18.
  // Pas d'initialisation radio, FFB, GPIO VBUS, mux ou BOOST.
  esp_log_level_set("*",ESP_LOG_NONE);
  uart_config_t uart{};
  uart.baud_rate=115200; uart.data_bits=UART_DATA_8_BITS; uart.parity=UART_PARITY_DISABLE;
  uart.stop_bits=UART_STOP_BITS_1; uart.flow_ctrl=UART_HW_FLOWCTRL_DISABLE; uart.source_clk=UART_SCLK_DEFAULT;
  ESP_ERROR_CHECK(uart_param_config(UART_NUM_0,&uart));
  ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0,2048,0,kQueueSize,&uart_events,0));
  commands=xQueueCreate(kQueueSize,sizeof(contracts::ConsoleCommand));
  messages=xQueueCreate(4,sizeof(Message));
  ESP_ERROR_CHECK(commands && messages ? ESP_OK : ESP_ERR_NO_MEM);
  usb_host_config_t config{}; config.skip_phy_setup=false; config.intr_flags=ESP_INTR_FLAG_LEVEL1;
  ESP_ERROR_CHECK(usb_host_install(&config));
  ESP_ERROR_CHECK(xTaskCreate(library_task,"usb_library",4096,nullptr,5,nullptr)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
  ESP_ERROR_CHECK(xTaskCreate(uart_tx,"usb_diag_tx",4096,nullptr,1,nullptr)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
  ESP_ERROR_CHECK(xTaskCreate(uart_rx,"usb_diag_rx",4096,nullptr,4,nullptr)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
  ESP_ERROR_CHECK(xTaskCreate(client_task,"usb_client",12288,nullptr,4,nullptr)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
} // namespace rc::usb
