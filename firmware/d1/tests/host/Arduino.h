#pragma once
#if defined(ARDUINO) || defined(ESP8266)
#error Native tests only
#endif
#include <algorithm>
#include <cassert>
#include <string>
#include <vector>
#define IRAM_ATTR
constexpr int D1=5, D2=4, D5=14, D6=12, D7=13, LOW=0, INPUT=0, INPUT_PULLUP=2, RISING=1;
inline uint32_t clock_ms;
inline bool d6Input=false,d7Input=false,pullup=false;
inline int ncLevel=1;
inline void (*risingEdge)()=nullptr;
inline unsigned yields=0;
inline uint32_t millis() { return clock_ms; }
inline void pinMode(int pin,int mode) {
    assert(((pin==D6 || pin==D7) && mode==INPUT) || (pin==D5 && mode==INPUT_PULLUP));
    if (pin==D6) d6Input=true;
    if (pin==D7) d7Input=true;
    if (pin==D5) pullup=true;
}
inline int digitalRead(int pin) { assert(pin==D5 && pullup); return ncLevel; }
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterrupt(int pin,void(*fn)(),int mode) {
    assert(pin==D5 && mode==RISING && fn);
    risingEdge=fn;
}
inline void yield() { ++yields; }
struct TestSerial {
    static constexpr int capacity=128; // uart_tx_free reports 128, writer stops at 127
    int space=capacity;
    std::vector<std::string> lines;
    std::string fragment;
    uint32_t statusStart=0;
    unsigned writes=0;
    void begin(int baud) { assert(baud==115200); }
    void drain(unsigned ms) { space=std::min(capacity,space+11*int(ms)); } // conservative 8N1
    int availableForWrite() const { return space; }
    size_t write(const uint8_t* data,size_t n) {
        assert(space<=capacity && int(n)<space); // otherwise the ESP8266 would spin
        assert(n>0);
        ++writes;
        space-=int(n);
        const std::string chunk(reinterpret_cast<const char*>(data),n);
        if (fragment.empty()) {
            if (chunk.front()=='D') statusStart=clock_ms;
            else assert(chunk.find("RAW ")==0 && chunk.back()=='\n'); // one write per RAW
        } else {
            assert(chunk.find("RAW ")==std::string::npos && chunk.find("D1 BANC")==std::string::npos);
        }
        fragment+=chunk;
        if (fragment.back()=='\n') {
            assert(fragment.size()>=2 && fragment.substr(fragment.size()-2)=="\r\n");
            assert(fragment.find_first_of("\r\n")==fragment.size()-2);
            lines.push_back(fragment);
            fragment.clear();
        } else assert(fragment.front()=='D');
        return n;
    }
};
inline TestSerial Serial;
