#pragma once
#include "Arduino.h"
#include <array>

// Double du LSM6DSOX pour vérifier la lecture de la FIFO et les erreurs I²C.
namespace sim_imu {
inline bool present=false, frozen=false, incorrect_tag=false, overrun=false;
inline uint8_t reg=0, identity=0x6c, registers[256]{};
inline unsigned reads=0, starts=0, words=0;
inline uint64_t origin=0;
inline std::array<int,6> raw{0,0,2049,0,0,0}; // ax,ay,az,gx,gy,gz
inline bool ready(uint8_t a) {
    assert(a==0x6a && !sim::latch && !sim::inside && !sim::ps);
    return present;
}
}
inline void twi_init(unsigned char sda,unsigned char scl) {
    assert(sda==4 && scl==5);
    ++sim_imu::starts;
}
inline void twi_setClock(unsigned hz) { assert(hz==400000); }
inline void twi_setClockStretchLimit(uint32_t us) { assert(us>0 && us<=3); }
inline uint8_t twi_writeTo(uint8_t a,uint8_t* d,unsigned n,uint8_t) {
    using namespace sim_imu;
    if(!ready(a)) return 2;
    reg=d[0];
    for(unsigned i=1;i<n;++i) {
        const auto at=reg+i-1;
        registers[at]=d[i];
        if(at==0x12 && d[i]==1) std::fill_n(registers,256,0);
        if(at==0x0a) { origin=sim::time; words=0; }
    }
    return 0;
}
inline uint8_t twi_readFrom(uint8_t a,uint8_t* d,unsigned n,uint8_t) {
    using namespace sim_imu;
    if(!ready(a)) return 2;
    ++reads;
    if(reg==0x0f && n==1) *d=identity;
    else if(reg==0x3a && n==2) {
        const auto avail=registers[10]!=6 || frozen?0u:
            unsigned((sim::time-origin)*208/1000000)*2u-words;
        d[0]=uint8_t(avail); d[1]=overrun?0x40:uint8_t(avail>>8);
    } else if(reg==0x78 && n==7) {
        unsigned tag=(words%2)+1;
        d[0]=uint8_t((tag<<3)|((words/2%4)<<1));
        if(incorrect_tag) d[0]=0;
        for(unsigned j=0;j<3;j++) {
            const uint16_t u=uint16_t(raw[j+(tag==1?3:0)]);
            d[1+j*2]=uint8_t(u); d[2+j*2]=uint8_t(u>>8);
        }
        ++words;
    } else std::copy_n(registers+reg,n,d);
    return 0;
}
