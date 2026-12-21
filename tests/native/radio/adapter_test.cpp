#include "radio/esp_now_backend.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace rc::radio;
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"adapter line %d: %s\n",__LINE__,#x); std::exit(1); } } while(false)
static esp_now_recv_cb_t rx_cb{}; static esp_now_send_cb_t tx_cb{};
static esp_now_peer_info_t stored{}; static bool initialized{}; static bool plaintext{};
static std::uint64_t clock_us{}; static unsigned sends{};
static std::vector<std::uint8_t> last_tx;
int esp_now_init() { initialized=true; return ESP_OK; }
int esp_now_deinit() { initialized=false; return ESP_OK; }
int esp_now_set_pmk(const std::uint8_t*) { return ESP_OK; }
int esp_now_add_peer(const esp_now_peer_info_t* p) { stored=*p; return ESP_OK; }
int esp_now_get_peer(const std::uint8_t*,esp_now_peer_info_t* p) { *p=stored; p->encrypt=!plaintext; return ESP_OK; }
int esp_now_register_recv_cb(esp_now_recv_cb_t cb) { rx_cb=cb; return ESP_OK; }
int esp_now_register_send_cb(esp_now_send_cb_t cb) { tx_cb=cb; return ESP_OK; }
int esp_now_unregister_recv_cb() { rx_cb=nullptr; return ESP_OK; }
int esp_now_unregister_send_cb() { tx_cb=nullptr; return ESP_OK; }
int esp_now_send(const std::uint8_t*,const std::uint8_t* data,std::size_t n) { ++sends; last_tx.assign(data,data+n); return ESP_OK; }
int esp_wifi_get_channel(std::uint8_t* c,wifi_second_chan_t* s) { *c=6; *s=WIFI_SECOND_CHAN_NONE; return ESP_OK; }
int esp_wifi_get_mac(wifi_interface_t,std::uint8_t* m) { const Mac local{{2,0,0,0,0,2}}; std::memcpy(m,local.data(),6); return ESP_OK; }
void esp_fill_random(void* out,std::size_t size) { std::memset(out,42,size); }
std::int64_t esp_timer_get_time() { return static_cast<std::int64_t>(clock_us); }
int main() {
  LocalPairing cfg; CHECK(!EspNowBackend::start_local(cfg));
  cfg.peer={{2,0,0,0,0,1}}; cfg.channel=6; cfg.pmk.fill(1); cfg.lmk.fill(2);
  cfg.isolated=cfg.outputs_safe=cfg.operator_attested=cfg.entropy_verified=true;
  auto* b=EspNowBackend::start_local(cfg); CHECK(b && initialized && rx_cb && tx_cb && stored.encrypt);
  CHECK(b->encrypted_peer_ready()); CHECK(!EspNowBackend::start_local(cfg));
  std::array<std::uint8_t,42> bytes{};
  CHECK(b->tx_available());
  CHECK(b->try_send({bytes.data(),bytes.size()})); CHECK(!b->try_send({bytes.data(),bytes.size()}));
  CHECK(!b->tx_available());
  CHECK(sends==1); tx_cb(cfg.peer.data(),ESP_NOW_SEND_SUCCESS);
  CHECK(b->tx_available() && b->try_send({bytes.data(),bytes.size()})); tx_cb(cfg.peer.data(),ESP_NOW_SEND_FAIL);
  CHECK(!b->tx_available());
  CHECK(b->tx_failed()==1);
  Session session(Role::Station,*b); CHECK(session.begin(0)); session.tick(0);
  b->poll(session,1); CHECK(!session.observation(1).session.valid);
  Mac local{{2,0,0,0,0,2}}; Mac unknown{{2,0,0,0,0,3}};
  esp_now_recv_info_t info{unknown.data(),local.data(),nullptr};
  rx_cb(&info,bytes.data(),42); CHECK(b->rx_rejected()==1);
  info.src_addr=cfg.peer.data(); info.des_addr=unknown.data();
  rx_cb(&info,bytes.data(),42); CHECK(b->rx_rejected()==2);
  tx_cb(cfg.peer.data(),ESP_NOW_SEND_SUCCESS);
  Session car(Role::Car,*b); Telemetry t; t.state=State::Disarmed;
  car.set_local_telemetry(t); car.set_outputs_safe(true);
  info.des_addr=local.data();
  rc::wire::Codec codec; std::array<std::uint8_t,128> encoded{};
  RadioFrame hello{{RadioType::Hello,55,0,0,0,false},{}};
  auto n=codec.encode_radio(hello,Direction::StationToCar,{encoded.data(),encoded.size()}); CHECK(n.value);
  clock_us=2000; rx_cb(&info,encoded.data(),static_cast<int>(*n.value));
  b->poll(car,2); CHECK(!last_tx.empty()); tx_cb(cfg.peer.data(),ESP_NOW_SEND_SUCCESS);
  auto offer=codec.decode_radio({last_tx.data(),last_tx.size()},Direction::CarToStation); CHECK(offer.value);
  auto confirm=*offer.value; confirm.header.type=RadioType::Confirm; confirm.header.seq=1;
  n=codec.encode_radio(confirm,Direction::StationToCar,{encoded.data(),encoded.size()}); CHECK(n.value);
  clock_us=3000; rx_cb(&info,encoded.data(),static_cast<int>(*n.value)); b->poll(car,3);
  CHECK(car.observation(3).session.valid); tx_cb(cfg.peer.data(),ESP_NOW_SEND_SUCCESS);
  auto frame=confirm; frame.header.type=RadioType::Command; frame.header.seq=2;
  frame.header.ack_valid=true; frame.header.ack_seq=1; frame.payload=Command{};
  n=codec.encode_radio(frame,Direction::StationToCar,{encoded.data(),encoded.size()}); CHECK(n.value);
  wifi_pkt_rx_ctrl_t physical{-62}; info.rx_ctrl=&physical;
  clock_us=4000;
  rx_cb(&info,encoded.data(),static_cast<int>(*n.value));
  physical.rssi=-31; // callback must not retain this pointer
  clock_us=5000;
  const auto updated=b->poll(car,3);
  CHECK(updated==5 && car.take_command().has_value());
  CHECK(car.observation(updated).command_health.last_valid_ms==4);
  CHECK(car.observation(updated).command_rssi==-62);
  rx_cb(&info,encoded.data(),static_cast<int>(*n.value)); b->poll(car,5);
  CHECK(car.observation(5).command_rssi==-62); // replay cannot refresh the indicator
  CHECK(car.observation(124).command_rssi==-128);
  for(unsigned i=0;i<9;++i) rx_cb(&info,encoded.data(),static_cast<int>(*n.value));
  b->poll(car,5); CHECK(b->rx_dropped()==1);
  CHECK(!car.observation(5).session.valid && car.take_stop() && !car.take_command());
  clock_us=(static_cast<std::uint64_t>(UINT32_MAX)+2)*1000;
  CHECK(b->poll(car,UINT32_MAX)==1);
  plaintext=true; CHECK(!b->encrypted_peer_ready());
  b->poll(session,5); CHECK(!session.observation(5).session.valid);
  std::puts("ESP-NOW adapter mocks: PASS (no RF evidence)");
}
