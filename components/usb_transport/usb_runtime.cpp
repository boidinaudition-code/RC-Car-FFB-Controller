#include "usb_runtime.hpp"
#ifdef G29_FFB_SUPERVISED_V1
#include "supervised_progress.hpp"
#endif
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
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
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
std::atomic<bool> mode_switch_requested{false};
std::atomic<bool> library_failed{false};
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
    if (parser.take_stop()) { stop_requested=true; mode_switch_requested=false; xQueueReset(commands); }
    if (parser.take_mode_switch()) mode_switch_requested=true;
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
      std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"log\",\"event\":\"usb_state\",\"epoch\":%lu,\"connected\":%s,\"error\":%u,\"observed_vid\":%u,\"observed_pid\":%u,\"observed_bcd\":%u}\n",
        static_cast<unsigned long>(transport.epoch()),transport.connected()?"true":"false",static_cast<unsigned>(transport.error()),host.observed_vid(),host.observed_pid(),host.observed_bcd_device());
      m.capture=false; publish(m);
    }
    if (stop_requested.exchange(false)) {
      mode_switch_requested=false; diagnostic.stop(transport); xQueueReset(commands); ++capture_generation;
      std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"response\",\"req_id\":null,\"status\":\"OK\",\"code\":\"OK\",\"data\":{\"ffb_allowed\":false,\"capture_stopped\":true}}\n");
      m.capture=false; publish(m);
    }
    contracts::ConsoleCommand command{};
    if (xQueueReceive(commands,&command,0)==pdTRUE) {
      const bool capture_before=transport.capturing();
      diagnostic.handle(command,transport,now,m.text,sizeof(m.text),host.mode_switch_state(),host.observed_bcd_device(),host.mode_switch_attempts());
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
    if (mode_switch_requested.exchange(false)) {
      const bool identified=host.observed_vid()==0x046d && host.observed_pid()==0xc294 && host.observed_bcd_device()==0x1350;
      const bool ok=diagnostic.service() && identified && host.start_mode_switch();
      std::snprintf(m.text,sizeof(m.text),"{\"kind\":\"log\",\"event\":\"mode_switch_request\",\"accepted\":%s,\"attempts\":%u,\"bcd_device\":\"0x%04x\",\"g29_identified\":%s}\n",ok?"true":"false",host.mode_switch_attempts(),static_cast<unsigned>(host.observed_bcd_device()),identified?"true":"false");
      m.capture=false; publish(m);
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

namespace {
SemaphoreHandle_t svc_mutex = nullptr;
UsbRuntimeSnapshot svc_snapshot{};
std::atomic<bool> svc_started{false};
std::atomic<bool> svc_mode_switch_req{false};
std::atomic<int> svc_idle_req{-1};
std::atomic<bool> svc_get_req{false};
BenchSpring svc_spring{};
#ifdef G29_FFB_SUPERVISED_V4
Pulse4::Settings trial_settings{};
int trial=9,trial_center{};
unsigned trial_epoch{},trial_time{};
#endif
int svc_ffb_request=kFfbBenchNoRequest;
std::uint32_t svc_ffb_epoch{}, svc_ffb_ms{};

UsbHostState compute_host_state(const Transport& t, const IdfHost& h) {
  if (t.error() != Error::None) return UsbHostState::Fault;
  const auto sw = h.mode_switch_state();
  if (sw == ModeSwitchState::Cmd1Pending || sw == ModeSwitchState::Delay ||
      sw == ModeSwitchState::Cmd2Pending || sw == ModeSwitchState::WaitReconnect) {
    return UsbHostState::Switching;
  }
  if (!t.connected()) return UsbHostState::Disconnected;
  if (t.compat_mode()) return UsbHostState::ConnectedCompat;
  return UsbHostState::NativeReady;
}

void service_client_task(void*) {
  host.enable_station_idle();
  ESP_ERROR_CHECK(host.start());
  std::uint32_t last_epoch = 0;
  std::uint32_t last_report_ms = 0;
  std::uint32_t report_seq = 0;
  for (;;) {
#ifdef G29_FFB_SUPERVISED_V2
    rc::supervised::checkpoint(rc::supervised::Target::Usb);
#endif
    xSemaphoreTake(svc_mutex, portMAX_DELAY);
    const auto now = now_ms();
    // STOP déjà reçu : révoquer avant de pomper les événements/actualiser l'effet.
#ifdef G29_FFB_SUPERVISED_V1
    if (rc::supervised::stop_needed.exchange(false)) svc_ffb_request=0;
#endif
    if (svc_ffb_request==0) {
#ifdef G29_FFB_SUPERVISED_V4
      trial=9;
#endif
      svc_ffb_request=kFfbBenchNoRequest;
#ifdef RC_G29_WATCHDOG
      if (!host.wd_trace.cycles && std::strcmp(svc_snapshot.wd_trace.result,"queued")==0)
        host.wd_trace.result="cancelled";
#endif
      host.ffb_request(0);
    }
    if (library_failed.exchange(false)) host.abort();
    host.step(now);

    // Bascule automatique : si G29 en mode compat détecté et identifié, tenter la bascule.
    // Ne se déclenche que si pas déjà en cours/échec récent et budget disponible.
    const bool g29_compat_ready = host.observed_vid() == kVendorLogitech &&
                                  host.observed_pid() == kPidCompatLogitech &&
                                  host.observed_bcd_device() == kBcdDeviceG29Compat &&
                                  transport.connected() && transport.compat_mode();
    if (g29_compat_ready) {
      (void)host.try_auto_mode_switch();
    }

    if (svc_mode_switch_req.exchange(false)) {
      const bool identified = host.observed_vid() == kVendorLogitech &&
                              host.observed_pid() == kPidCompatLogitech &&
                              host.observed_bcd_device() == kBcdDeviceG29Compat;
      if (identified) {
        (void)host.start_mode_switch();
      }
    }

    if (transport.epoch() != last_epoch) {
      last_epoch = transport.epoch();
      last_report_ms = 0;
    }

    if (svc_ffb_request!=kFfbBenchNoRequest) {
      const int cmd=svc_ffb_request; svc_ffb_request=kFfbBenchNoRequest;
      if (cmd==0 || (svc_ffb_epoch==transport.epoch() && std::uint32_t(now-svc_ffb_ms)<100)) {
        host.ffb_request(cmd,svc_spring);
      }
#ifdef RC_G29_WATCHDOG
      else if (!host.wd_trace.cycles) {
        host.wd_trace.result=svc_ffb_epoch!=transport.epoch()?"epoch_changed":"queue_timeout";
      }
#endif
    }
    const int idle=svc_idle_req.exchange(-1);
    if (idle>=0) host.request_set_idle(static_cast<std::uint8_t>(idle));
    if (svc_get_req.exchange(false)) host.request_get_report();
#ifdef G29_FFB_SUPERVISED_V4
    static unsigned rejected=0;
    static const char* reject_reason="none";
    if (trial!=9) {
      if (now-trial_time>=40 || transport.epoch()!=trial_epoch ||
          !host.request4(trial,trial_epoch,trial_center,trial_settings)) {
        if (!trial) {
          ++rejected;
          reject_reason=now-trial_time>=40?"queue_timeout":
            transport.epoch()!=trial_epoch?"epoch_changed":"check_center_inputs_or_usb";
        }
        if (host.pulse.phase==Pulse4::Ready) host.ffb_request(0);
      }
      trial=9;
    }
#endif
    UsbRuntimeSnapshot next{};
#ifdef G29_FFB_SUPERVISED_V4
    next.pulse=host.pulse;
    next.native_wait=host.native_wait; next.native_live=host.native_live;
    next.native_init=host.native_initialized();
    next.prepare_rejects=rejected;
    next.prepare_reason=reject_reason;
#endif
#ifdef RC_G29_WATCHDOG
    next.wd_trace=host.wd_trace;
#endif
#ifdef RC_PROTOTYPE
    next.proto_generation=proto::generation.load();
#endif
    next.stop_sequence=host.stop_sequence();
#if defined(G29_FFB_SUPERVISED_V2) || defined(G29_FFB_SUPERVISED_V4) || defined(RC_PROTOTYPE)
    next.stop_epoch=host.stop_epoch();
    next.boot_count=host.boot_count();
#endif
    next.ffb_state=host.ffb_state(); next.ffb_completed=host.ffb_completed(); next.ffb_errors=host.ffb_errors();
    next.get_accepted=host.get_accepted(); next.get_superseded=host.get_superseded();
    next.get_invalid=host.get_invalid();
    next.idle_result=host.idle_result(); next.get_report_result=host.get_report_result();
    next.idle_attempts=host.idle_attempts(); next.get_report_attempts=host.get_report_attempts();
    next.state = compute_host_state(transport, host);
    next.interface_claimed = transport.connected();
    next.compat_mode = transport.compat_mode();
    next.usb_epoch = transport.epoch();
    next.device.vid = host.observed_vid();
    next.device.pid = host.observed_pid();
    next.device.bcd_device = host.observed_bcd_device();
    next.device.has_interface_0 = transport.connected() && transport.interface().number == 0;
    next.device.in_ep = transport.interface().endpoint;
    next.device.out_ep = transport.interface().out_endpoint;
    next.device.in_mps = transport.interface().packet_bytes;
    next.device.out_mps = transport.interface().out_packet_bytes;
    next.last_error = transport.error();
    next.mode_switch_state = host.mode_switch_state();
    next.mode_switch_attempts = host.mode_switch_attempts();
    next.mode_switch_req = svc_mode_switch_req.load();
    next.expected_reconnect = host.expected_reconnect();

    // Statistiques file d'événements HID
    next.hid_dropped = transport.hid_dropped();
    next.hid_received = transport.hid_received();
    next.hid_consumed = transport.hid_consumed();
    next.hid_max_occupancy = transport.hid_max_occupancy();
    next.hid_current_occupancy = transport.hid_current_occupancy();
    next.hid_cw_ticks = transport.hid_cw_ticks();
    next.hid_ccw_ticks = transport.hid_ccw_ticks();
    next.hid_queue_size = transport.hid_queue_size();

    const Report& r = transport.latest();
    if (transport.connected() && r.valid && r.size > 0) {
      if (r.local_ms != last_report_ms || report_seq == 0) {
        last_report_ms = r.local_ms;
        ++report_seq;
      }
      next.report_seq = report_seq;
      next.last_report_valid = true;
      next.last_report_ms = r.local_ms;
      next.last_report_bytes.assign(r.bytes.begin(), r.bytes.begin() + r.size);
    }

#ifdef G29_FFB_SUPERVISED_V3
    using namespace rc::supervised;
    static bool waiting_led=false;
    const unsigned led=led_request.exchange(0);
    if (led) {
      waiting_led=host.bench_led(led_epoch.load(),led==1);
      if (!waiting_led) led_result=3;
    }
    if (waiting_led) {
      if (!transport.connected() || host.ffb_errors() || host.stop_epoch()!=led_epoch.load()) {
        waiting_led=false;
        led_result=3;
      } else if (host.led_result_) {
        waiting_led=false;
        led_result=host.led_result_;
      }
    }
#endif
    svc_snapshot = std::move(next);
    xSemaphoreGive(svc_mutex);
#ifdef G29_FFB_SUPERVISED_V1
    ++rc::supervised::usb_cycles;
#elif defined(RC_PROTOTYPE)
    ++proto::usb_cycles;
#endif
    vTaskDelay(1);
  }
}
} // namespace

bool UsbRuntimeService::start() {
  if (svc_started.exchange(true)) return true;
  svc_mutex = xSemaphoreCreateMutex();
  if (!svc_mutex) return false;
  usb_host_config_t config{};
  config.skip_phy_setup = false;
  config.intr_flags = ESP_INTR_FLAG_LEVEL1;
  if (usb_host_install(&config) != ESP_OK) return false;
  if (xTaskCreate(library_task, "usb_library", 4096, nullptr, 5, nullptr) != pdPASS) return false;
  if (xTaskCreate(service_client_task, "usb_station", 12288, nullptr, 4, nullptr) != pdPASS) return false;
  return true;
}

UsbRuntimeSnapshot UsbRuntimeService::snapshot() const {
  UsbRuntimeSnapshot copy{};
  if (svc_mutex && xSemaphoreTake(svc_mutex, portMAX_DELAY) == pdTRUE) {
    copy = svc_snapshot;
    xSemaphoreGive(svc_mutex);
  }
  return copy;
}

UsbRuntimeSnapshot UsbRuntimeService::snapshot_and_drain() {
  UsbRuntimeSnapshot copy{};
  if (svc_mutex && xSemaphoreTake(svc_mutex, portMAX_DELAY) == pdTRUE) {
    copy = svc_snapshot;
    copy.hid_batch_valid = true;
    Transport::HidEvent ev{};
    for (unsigned i=0; i<Transport::kHidEventQueueSize && transport.hid_pop_event(ev); ++i)
      copy.hid_batch.push_back(ev);
    copy.hid_consumed = transport.hid_consumed();
    copy.hid_current_occupancy = transport.hid_current_occupancy();
    svc_snapshot.hid_consumed = copy.hid_consumed;
    svc_snapshot.hid_current_occupancy = copy.hid_current_occupancy;
    xSemaphoreGive(svc_mutex);
  }
  return copy;
}

#ifdef G29_FFB_SUPERVISED_V4
bool UsbRuntimeService::arm_native() {
  if (!svc_mutex || xSemaphoreTake(svc_mutex,portMAX_DELAY)!=pdTRUE) return false;
  const bool ok=svc_ffb_request==kFfbBenchNoRequest && trial==9 && !rc::supervised::stalled &&
      !rc::supervised::stop_needed && host.arm_native(now_ms());
  xSemaphoreGive(svc_mutex);
  return ok;
}
bool UsbRuntimeService::queue4(int sign,unsigned epoch,int center,Pulse4::Settings settings) {
  if (!settings.valid()) return false;
  if (!svc_mutex || xSemaphoreTake(svc_mutex,portMAX_DELAY)!=pdTRUE) return false;
  const bool ok=trial==9 && svc_ffb_request==kFfbBenchNoRequest &&
    svc_snapshot.usb_epoch==epoch && svc_snapshot.stop_epoch==epoch &&
    svc_snapshot.pulse.can_queue(sign) && !svc_snapshot.ffb_state && !svc_snapshot.ffb_errors &&
    !rc::supervised::stop_needed && !rc::supervised::stalled;
  if (ok) { trial_settings=settings; trial=sign; trial_center=center; trial_epoch=epoch; trial_time=now_ms(); }
  xSemaphoreGive(svc_mutex);
  return ok;
}
#endif
bool UsbRuntimeService::request_set_idle(unsigned ms) {
  if (ms>1020 || ms%4 || state()!=UsbHostState::NativeReady) return false;
  int expected=-1;
  return svc_idle_req.compare_exchange_strong(expected,static_cast<int>(ms/4));
}
bool UsbRuntimeService::request_get_report() {
  if (state()!=UsbHostState::NativeReady) return false;
  return !svc_get_req.exchange(true);
}
bool UsbRuntimeService::request_ffb_bench(int command, BenchSpring spring) {
#ifdef RC_PROTOTYPE
  if (command) return false;
  proto::revoke();
#endif
#ifdef G29_FFB_DRIVE_V5
  if (command) return false;
  drive5::cancel();
#endif
  if (command && !spring.valid()) return false;
#ifndef RC_FFB_PREFLIGHT
  (void)command; return false;
#else
  // Host operations must execute on the registered USB client task.
  if (!svc_mutex || xSemaphoreTake(svc_mutex,portMAX_DELAY)!=pdTRUE) return false;
  const bool ok=ffb_bench_command_valid(command) &&
      (svc_ffb_request==kFfbBenchNoRequest || command==0);
#ifdef RC_G29_WATCHDOG
  if (ok && command && !svc_snapshot.wd_trace.cycles) svc_snapshot.wd_trace.result="queued";
#endif
  if (ok) { svc_spring=spring; svc_ffb_request=command; svc_ffb_epoch=svc_snapshot.usb_epoch; svc_ffb_ms=now_ms(); }
  xSemaphoreGive(svc_mutex);
  return ok;
#endif
}
UsbHostState UsbRuntimeService::state() const {
  return snapshot().state;
}

ModeSwitchResult UsbRuntimeService::request_manual_mode_switch() {
  const auto snap = snapshot();
  if (snap.state == UsbHostState::NativeReady) {
    return {false, "already_native"};
  }
  if (snap.device.vid != kVendorLogitech || snap.device.pid != kPidCompatLogitech ||
      snap.device.bcd_device != kBcdDeviceG29Compat) {
    return {false, "g29_compat_not_identified"};
  }
  if (snap.mode_switch_attempts >= 3) {
    return {false, "attempt_limit_reached"};
  }
  svc_mode_switch_req.store(true);
  return {true, "queued"};
}

bool UsbRuntimeService::hid_pop_event(Transport::HidEvent& out) {
  return transport.hid_pop_event(out);
}

void UsbRuntimeService::hid_clear() {
  transport.hid_clear();
}

bool UsbRuntimeService::hid_queue_empty() const {
  return transport.hid_queue_empty();
}

std::size_t UsbRuntimeService::hid_queue_size() const {
  return transport.hid_queue_size();
}

void UsbRuntimeService::hid_increment_cw() {
  transport.hid_increment_cw();
}

void UsbRuntimeService::hid_increment_ccw() {
  transport.hid_increment_ccw();
}

} // namespace rc::usb

extern "C" void run_diag_g29_usb_runtime() {
  rc::usb::start_passive_host();
}
