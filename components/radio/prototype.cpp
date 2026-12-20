#include "radio/prototype.hpp"
#include <cstdio>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#pragma GCC diagnostic pop

namespace rc::radio {
namespace {
struct Credentials {
  LocalPairing pair{};
  ~Credentials() {
    // Includes all startup error paths. The original, local firmware image
    // remains sensitive and must not be distributed.
    auto* p=reinterpret_cast<volatile unsigned char*>(&pair);
    for(std::size_t i=0;i<sizeof(pair);++i) p[i]=0;
  }
};

bool wifi_start(const Mac& expected,std::uint8_t channel) {
  // The IDF macro uses C designated initializers even on C++17 targets.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wc++20-extensions"
  wifi_init_config_t wifi=WIFI_INIT_CONFIG_DEFAULT();
#pragma GCC diagnostic pop
  wifi.nvs_enable=false;
  Mac actual{};
  return esp_netif_init()==ESP_OK && esp_event_loop_create_default()==ESP_OK &&
      esp_wifi_init(&wifi)==ESP_OK && esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK &&
      esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK && esp_wifi_start()==ESP_OK &&
      esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK &&
      esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)==ESP_OK &&
      esp_wifi_get_mac(WIFI_IF_STA,actual.data())==ESP_OK && actual==expected;
}
}

EspNowBackend* start_prototype(Role role) {
  Mac local{};
  if((role!=Role::Station && role!=Role::Car) ||
      esp_read_mac(local.data(), ESP_MAC_WIFI_STA)!=ESP_OK || local==Mac{} || (local[0]&1)) {
    std::puts("RC radio: invalid board identity");
    return nullptr;
  }
  Credentials credentials;
  auto& pair=credentials.pair;
  Mac expected{};
#ifdef RC_HAS_LOCAL_PAIRING
  struct Material {
    Mac station,car;
    std::uint8_t channel;
    std::array<std::uint8_t,16> pmk,lmk;
    bool bench_isolated;
  };
  static constexpr Material config=
#include <rc_pairing_local.hpp>
  ;
  expected=role==Role::Station ? config.station : config.car;
  pair.peer=role==Role::Station ? config.car : config.station;
  pair.channel=config.channel;
  pair.pmk=config.pmk;
  pair.lmk=config.lmk;
  // Local attestation recorded at provisioning, never an ARM permission.
  pair.operator_attested=pair.isolated=pair.outputs_safe=config.bench_isolated;
#else
  // Only for the local bootstrap console. Production logs omit both MACs.
  std::printf("RC unpaired %s STA %02X:%02X:%02X:%02X:%02X:%02X\n",
    role==Role::Station?"station":"car",unsigned(local[0]),unsigned(local[1]),
    unsigned(local[2]),unsigned(local[3]),unsigned(local[4]),unsigned(local[5]));
  return nullptr;
#endif
  if(expected!=local || pair.peer==local || pair.peer==Mac{} || (pair.peer[0]&1) ||
      !pair.operator_attested || !pair.isolated || !pair.outputs_safe ||
      pair.channel<1 || pair.channel>11) {
    std::puts("RC radio: local provisioning mismatch");
    return nullptr;
  }
  if(!wifi_start(expected,pair.channel)) {
    std::puts("RC radio: STA startup failed");
    return nullptr;
  }
  // ESP-IDF 5.4.2 on S3: active Wi-Fi supplies the hardware RNG entropy.
  // Never derive session nonces or use the radio before STA has started.
  pair.entropy_verified=true;
  auto* radio=EspNowBackend::start_local(pair);
  if(!radio || !radio->encrypted_peer_ready()) {
    std::puts("RC radio: encrypted peer unavailable");
    return nullptr;
  }
  std::printf("RC radio: encrypted peer configured, channel=%u\n",unsigned(pair.channel));
  return radio;
}
} // namespace rc::radio
