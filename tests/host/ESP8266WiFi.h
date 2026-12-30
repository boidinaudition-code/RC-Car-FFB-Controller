#pragma once
constexpr int WIFI_OFF=0,WIFI_STA=1;
struct TestWifi {
    int current=WIFI_OFF;
    void persistent(bool on) { assert(!on); }
    bool mode(int mode) {
#ifdef RC_D1_RADIO
        assert(mode==WIFI_OFF || mode==WIFI_STA);
#else
        assert(mode==WIFI_OFF);
#endif
        current=mode;
        return true;
    }
};
inline TestWifi WiFi;
