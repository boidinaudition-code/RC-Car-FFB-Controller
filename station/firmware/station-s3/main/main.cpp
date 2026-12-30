#include "feedback.hpp"
#include "tuning_menu.hpp"
#include "board_profile.hpp"
#include "prototype_ffb.hpp"
#include "radio/esp_now_backend.hpp"
#include "driver/uart.h"
#include "esp_random.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdio>

rc::radio::EspNowBackend* provision_station(bool& sport);
extern "C" void station_rtc_start(void);
extern "C" void station_rtc_feed(void);

namespace {
using namespace rc::contracts;
using namespace rc::wire;
using namespace rc::steer;
static_assert(!rc::usb::proto::qualified && rc::usb::proto::spring_enabled);
static_assert(configTICK_RATE_HZ==1000);
constexpr uart_port_t kUartPort = UART_NUM_1;
constexpr int kTxGpio = board::station::uart_tx;
constexpr int kRxGpio = board::station::uart_rx;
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

class Display {
 public:
  std::uint64_t epoch{};
  Health health{};
  bool hello(std::uint64_t id) {
    if (!id || id==epoch) return false;
    *this={}; epoch=id; return true;
  }
  void sent(unsigned seq,unsigned ms) { history_[idx_++%history_.size()]={true,seq,ms}; }
  bool status(const UartHeader& h,const UiStatus& u,std::uint64_t boot,unsigned ms) {
    if (!epoch || h.station_boot!=boot || h.cyd_epoch!=epoch || h.type!=UartType::UiStatus)
      return false;
    if (u.render_fault) { health={}; return true; }
    if (seen_ && (!sequence_newer(h.seq,seq_) ||
                  !sequence_newer(u.render_counter,render_) ||
                  !sequence_newer(u.rendered_snapshot_seq,snapshot_))) return false;
    for (auto v:history_) {
      if (!v.valid || v.seq!=u.rendered_snapshot_seq || ms-v.ms>=500) continue;
      seen_=true; seq_=h.seq; render_=u.render_counter; snapshot_=u.rendered_snapshot_seq;
      health={true,true,ms,ms}; return true;
    }
    return false;
  }
 private:
  struct Sent { bool valid{}; unsigned seq{},ms{}; };
  std::array<Sent,12> history_{};
  bool seen_{};
  unsigned seq_{},render_{},snapshot_{},idx_{};
};

// Le CYD est facultatif. Seuls son identifiant et son rendu sont pris en compte.
class Panel {
 public:
  explicit Panel(std::uint64_t boot) : boot_(boot) {}
  void read(std::uint32_t now) {
    std::array<std::uint8_t,256> data{};
    const int n=uart_read_bytes(kUartPort,data.data(),data.size(),0);
    for (int i=0;i<n;++i) {
      auto r=rx_.feed(data[i],Direction::CydToStation);
      if (!r || !r->value) continue;
      const auto& frame=*r->value;
      const auto& h=frame.header;
      if (h.type==UartType::Hello && display_.hello(h.cyd_epoch)) seq_=1;
      if (auto* ui=std::get_if<UiStatus>(&frame.payload))
        display_.status(h,*ui,boot_,now);
    }
  }
  bool ready(std::uint32_t now) const {
    return display_.health.valid && now-display_.health.last_valid_ms<500;
  }
  void send(const Status& status) {
    if (!display_.epoch || (seq_!=1 && status.now-last_ms_<50)) return;
    std::array<std::uint8_t,256> data{};
    const bool rendered=ready(status.now);
    UartFrame frame{{UartType::Snapshot,boot_,display_.epoch,seq_},panel_snapshot(status,rendered)};
    const auto packet=codec_.encode_uart(frame,Direction::StationToCyd,{data.data(),data.size()});
    std::size_t free=0;
    if (!packet.value || uart_get_tx_buffer_free_size(kUartPort,&free)!=ESP_OK ||
        free<*packet.value+64 || uart_write_bytes(kUartPort,data.data(),*packet.value)!=int(*packet.value))
      return;
    display_.sent(seq_++,status.now);
    last_ms_=status.now;
  }

 private:
  std::uint64_t boot_;
  Display display_{};
  Codec codec_{};
  UartReceiver rx_{};
  unsigned seq_{1}, last_ms_{};
};
} // namespace

extern "C" void app_main() {
  static TuningStore store;
  static TuningMenu menu;
  menu.begin(store);
  bool sport=false;
  auto* peer=provision_station(sport);
  ESP_ERROR_CHECK(peer?ESP_OK:ESP_FAIL);
  std::uint64_t boot{};
  esp_fill_random(&boot,sizeof(boot));
  ESP_ERROR_CHECK(boot?ESP_OK:ESP_FAIL);
  init_uart();
  static Panel panel(boot);
  static Bridge<rc::radio::EspNowBackend> bridge(*peer);
  bridge.set_sport(sport);
  static Feedback feedback;
  static rc::usb::UsbRuntimeService usb;
  ESP_ERROR_CHECK(usb.start()?ESP_OK:ESP_FAIL);

  esp_task_wdt_config_t cfg{};
  cfg.timeout_ms=200;
  cfg.idle_core_mask=(1u<<portNUM_PROCESSORS)-1;
  cfg.trigger_panic=true;
  ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&cfg));
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  station_rtc_start();
  TickType_t tick=xTaskGetTickCount();
  unsigned usb_count=0, last_log=now_ms()-1000;
  for (;;) {
    panel.read(now_ms());
    const auto u=usb.snapshot_and_drain();
    auto status=bridge.step(u,now_ms(),menu.drive_page());
    menu.step(u,status,panel.ready(status.now));
    feedback.step(u,status);
    panel.send(status);
    menu.persist(store,status,u);
    if (status.now-last_log>=1000) {
      last_log=status.now;
      const auto* t=status.imu_ok?&*status.radio.telemetry:nullptr;
      std::printf("V8 %s %s arm=%u imu=%u ay=%d gz=%d ffb=%s cmd_pct=%d P%u gain=%u nvs=%s\n",
                  sport?"Sport":"Race",status.reverse?"AR":"AV",
                  unsigned(status.local==State::Armed),unsigned(status.imu_ok),
                  t?int(t->ay):0,t?int(t->gz):0,
                  status.ffb_active?"ON":status.ffb_requested?"READY":"OFF",
                  int(status.force),unsigned(status.profile+1),unsigned(status.spring.gain_pct),
                  menu.save_error()?"ERROR":menu.dirty()?"PENDING":"OK");
      std::fflush(stdout);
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
