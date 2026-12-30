#pragma once
#if defined(ARDUINO) || defined(ESP8266) || !defined(RC_D1_RADIO)
#error Native radio tests only
#endif
// Included inside extern "C" by the actual d1::NonOs adapter.
constexpr uint8_t STATION_IF=0, STATION_MODE=WIFI_STA, NONE_SLEEP_T=0;
inline d1::Pair testPair;
inline uint8_t testChannel=0;
inline bool wifi_station_set_reconnect_policy(bool enabled) { return !enabled; }
inline bool wifi_station_disconnect() { return true; }
inline uint8_t wifi_get_opmode() { return WiFi.current; }
inline bool wifi_get_macaddr(uint8_t which,uint8_t* addr) {
    assert(which==STATION_IF && WiFi.current==WIFI_STA);
    std::copy(testPair.car.begin(),testPair.car.end(),addr);
    return true;
}
inline bool wifi_set_sleep_type(uint8_t type) { return type==NONE_SLEEP_T; }
inline bool wifi_set_channel(uint8_t channel) { testChannel=channel; return channel==testPair.channel; }
inline uint8_t wifi_get_channel() { return testChannel; }