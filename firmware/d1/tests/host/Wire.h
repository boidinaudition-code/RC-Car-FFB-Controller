#pragma once
struct TestWire {
    uint8_t regs[256]{},reg=0;
    bool first=false;
    size_t left=0;
    void begin(int,int) { regs[0x0f]=0x6c; regs[0x1e]=3; }
    void setClock(int) {}
    void setClockStretchLimit(int) {}
    void beginTransmission(uint8_t) { first=true; }
    int write(uint8_t v) {
        if (first) reg=v;
        else regs[reg]=(reg==0x12 && v==1) ? 0 : v;
        first=false;
        return 1;
    }
    int endTransmission(bool=true) { return 0; }
    size_t requestFrom(uint8_t,size_t n,bool) { return left=n; }
    size_t available() const { return left; }
    int read() { --left; return regs[reg++]; }
};
inline TestWire Wire;
