#pragma once
#include <cstddef>
#include <cstdint>
inline constexpr int ESP_OK=0;
enum wifi_interface_t { WIFI_IF_STA };
enum wifi_second_chan_t { WIFI_SECOND_CHAN_NONE };
enum esp_now_send_status_t { ESP_NOW_SEND_SUCCESS, ESP_NOW_SEND_FAIL };
struct esp_now_peer_info_t { std::uint8_t peer_addr[6]{},lmk[16]{},channel{}; wifi_interface_t ifidx{}; bool encrypt{}; void* priv{}; };
struct wifi_pkt_rx_ctrl_t { std::int8_t rssi; };
struct esp_now_recv_info_t { std::uint8_t* src_addr{}; std::uint8_t* des_addr{}; wifi_pkt_rx_ctrl_t* rx_ctrl{}; };
using esp_now_recv_cb_t=void(*)(const esp_now_recv_info_t*,const std::uint8_t*,int);
using esp_now_send_cb_t=void(*)(const std::uint8_t*,esp_now_send_status_t);
int esp_now_init(); int esp_now_deinit(); int esp_now_set_pmk(const std::uint8_t*);
int esp_now_add_peer(const esp_now_peer_info_t*); int esp_now_get_peer(const std::uint8_t*,esp_now_peer_info_t*);
int esp_now_register_recv_cb(esp_now_recv_cb_t); int esp_now_register_send_cb(esp_now_send_cb_t);
int esp_now_unregister_recv_cb(); int esp_now_unregister_send_cb();
int esp_now_send(const std::uint8_t*,const std::uint8_t*,std::size_t);
int esp_wifi_get_channel(std::uint8_t*,wifi_second_chan_t*);
int esp_wifi_get_mac(wifi_interface_t,std::uint8_t*);
void esp_fill_random(void*,std::size_t);
std::int64_t esp_timer_get_time();
#define DRAM_ATTR
