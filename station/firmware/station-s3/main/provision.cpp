#include "radio/esp_now_backend.hpp"
#include "local_pair.hpp"
#include <cstdio>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include "esp_event.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#pragma GCC diagnostic pop

namespace rc::radio {
namespace {
struct Credentials {
  LocalPairing pair{};
  ~Credentials() {
    // Erase temporary material on every return path.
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

static EspNowBackend* load_local(bool& sport) {
    Mac local{};
    if (esp_read_mac(local.data(), ESP_MAC_WIFI_STA)!=ESP_OK || local==Mac{} || (local[0]&1)) return nullptr;
    const auto* app=esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    if(!app || app->address!=0x10000 || app->size<=4096 || app->size%4096) return nullptr;
    local_pair::Record rec{};
    if(esp_partition_read(app, app->size-4096, rec.bytes, sizeof(rec.bytes))!=ESP_OK) return nullptr;
    local_pair::Data in{};
    const bool valid=rec.decode(in) && in.station==local;
    Credentials temp;
    auto& p=temp.pair;
    if(valid) {
        sport=in.sport;
        p.peer=in.car; p.channel=in.channel; p.pmk=in.pmk; p.lmk=in.lmk;
    }
    local_pair::clear(&in,sizeof in);
    if(!valid) return nullptr;
    p.operator_attested=p.outputs_safe=p.isolated=true;
    if(!wifi_start(local,p.channel)) return nullptr;
    p.entropy_verified=true;
    auto* radio=EspNowBackend::start_local(p);
    return (radio && radio->encrypted_peer_ready()) ? radio : nullptr;
}
} // namespace rc::radio

rc::radio::EspNowBackend* provision_station(bool& sport) {
    auto* radio=rc::radio::load_local(sport);
    std::puts(radio ? "RC8 S3 PAIRED" : "RC8 S3 ERROR PAIR/RADIO");
    std::fflush(stdout);
    return radio;
}
