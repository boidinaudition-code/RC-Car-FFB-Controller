// Host-only probe. No real ESP-IDF, radio or NVS access.
#include "radio/prototype.hpp"
#include <cassert>
using namespace rc::radio;
namespace {
constexpr Mac station{2,0,0,0,0,1},car{2,0,0,0,0,2};
Mac local{}, active{};
int starts=0, peers=0;
bool failed=false, encrypted=true;
struct wifi_init_config_t { bool nvs_enable; };
#define WIFI_INIT_CONFIG_DEFAULT() {true}
enum { ESP_MAC_WIFI_STA, WIFI_STORAGE_RAM, WIFI_MODE_STA, WIFI_PS_NONE };
int esp_read_mac(std::uint8_t* d,int type) {
  assert(type==ESP_MAC_WIFI_STA);
  std::copy(local.begin(),local.end(),d);
  return ESP_OK;
}
int esp_netif_init() { ++starts; return ESP_OK; }
int esp_event_loop_create_default() { return ESP_OK; }
int esp_wifi_init(wifi_init_config_t* c) { assert(!c->nvs_enable); return ESP_OK; }
int esp_wifi_set_storage(int mode) { assert(mode==WIFI_STORAGE_RAM); return ESP_OK; }
int esp_wifi_set_mode(int mode) { assert(mode==WIFI_MODE_STA); return ESP_OK; }
int esp_wifi_start() { return failed?-1:ESP_OK; }
int esp_wifi_set_ps(int mode) { assert(mode==WIFI_PS_NONE); return ESP_OK; }
int esp_wifi_set_channel(int n,wifi_second_chan_t s) {
  assert(n==6 && s==WIFI_SECOND_CHAN_NONE);
  return ESP_OK;
}
}
int esp_wifi_get_mac(wifi_interface_t type, std::uint8_t* d) {
  assert(type==WIFI_IF_STA);
  std::copy(active.begin(),active.end(),d);
  return ESP_OK;
}

namespace rc::radio {
EspNowBackend* EspNowBackend::start_local(const LocalPairing& c) {
  ++peers;
  assert(valid_pairing(c) && c.channel==6 && c.peer==(local==station?car:station));
  static EspNowBackend fake(c.peer);
  return &fake;
}
bool EspNowBackend::encrypted_peer_ready() const { return encrypted; }
bool EspNowBackend::fresh_nonce(std::uint64_t&) { assert(false); return false; }
bool EspNowBackend::try_send(Bytes) { assert(false); return false; }
}
#include "../../../components/radio/prototype.cpp"

int main() {
  assert(!start_prototype(Role::Station));
  local=station;
  assert(!start_prototype(Role::Car));
  assert(starts==0 && peers==0);
#ifdef RC_HAS_LOCAL_PAIRING
  assert(!start_prototype(Role::Station)); // STA address differs
  active=station;
  failed=true;
  assert(!start_prototype(Role::Station));
  assert(peers==0);
  failed=false;
  encrypted=false;
  assert(!start_prototype(Role::Station));
  encrypted=true;
  assert(start_prototype(Role::Station));
  active=local=car;
  assert(!start_prototype(Role::Station));
  assert(start_prototype(Role::Car));
  assert(peers==3);
#else
  assert(!start_prototype(Role::Station));
  assert(starts==0 && peers==0);
#endif
}
