#pragma once
#include <cassert>
constexpr int WIFI_OFF=0;
inline struct Wifi {
    void persistent(bool persist) { assert(!persist); }
    bool mode(int mode) { assert(mode==WIFI_OFF); return true; }
} WiFi;
