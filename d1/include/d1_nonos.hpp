#pragma once
#include "d1_link.hpp"
#include <ESP8266WiFi.h>
extern "C" {
#include <user_interface.h>
#include <osapi.h>
#include <espnow.h>
}

namespace d1 {
// ESP8266 Arduino 3.1.2 / NONOS. The RX callback exposes only source MAC,
// not the 802.11 destination or protection bit. Never use as an ARM authority.
class NonOs {
    Mac peer_{};
    bool started_{};
public:
    bool open(const Pair& cfg,esp_now_recv_cb_t rx,esp_now_send_cb_t tx) {
        WiFi.persistent(false);
        if (!WiFi.mode(WIFI_STA) || !wifi_station_set_reconnect_policy(false)) return false;
        wifi_station_disconnect();
        Mac actual{};
        if (!wifi_get_macaddr(STATION_IF,actual.data()) || actual!=cfg.car ||
            !wifi_set_sleep_type(NONE_SLEEP_T) || !wifi_set_channel(cfg.channel) ||
            esp_now_init()!=0) return false;
        started_=true;
        peer_=cfg.station;
        Key pmk=cfg.pmk, lmk=cfg.lmk;
        return esp_now_set_self_role(ESP_NOW_ROLE_COMBO)==0 &&
               esp_now_set_kok(pmk.data(),pmk.size())==0 &&
               esp_now_add_peer(peer_.data(),ESP_NOW_ROLE_COMBO,cfg.channel,lmk.data(),lmk.size())==0 &&
               esp_now_register_recv_cb(rx)==0 && esp_now_register_send_cb(tx)==0;
    }
    bool paired(const Pair& cfg) const {
        Mac identity{}, station=cfg.station;
        Key observed{};
        std::uint8_t total=0, encrypted=0, len=observed.size();
        return started_ && peer_==station && wifi_get_opmode()==STATION_MODE &&
               wifi_get_macaddr(STATION_IF,identity.data()) && identity==cfg.car &&
               wifi_get_channel()==cfg.channel &&
               esp_now_get_cnt_info(&total,&encrypted)==0 && total==1 && encrypted==1 &&
               esp_now_get_peer_channel(station.data())==cfg.channel &&
               esp_now_get_peer_key(station.data(),observed.data(),&len)==0 &&
               len==observed.size() && observed==cfg.lmk;
    }
    void close() {
        if (started_) {
            esp_now_unregister_recv_cb();
            esp_now_unregister_send_cb();
            esp_now_deinit();
            started_=false;
        }
        WiFi.mode(WIFI_OFF);
    }
    bool send(std::uint8_t* b,int n) { return started_ && esp_now_send(peer_.data(),b,n)==0; }
    bool nonce(std::uint64_t& v) {
        return started_ && os_get_random(reinterpret_cast<unsigned char*>(&v),sizeof v)==0;
    }
    std::uint32_t millis() const { return ::millis(); }
};
} // namespace d1
