#pragma once
#include <array>
#include <cstdint>
#include <cstring>

// Format RC6PAIR1 écrit localement par l’installateur. Le choix Sport/Race peut être mis à jour.
namespace local_pair {
using Mac=std::array<std::uint8_t,6>;
using Key=std::array<std::uint8_t,16>;
struct Data {
    Mac station{},car{};
    std::uint8_t channel{};
    Key pmk{},lmk{};
    bool sport{};
};
inline void clear(void* ptr, unsigned n) {
    auto* p=static_cast<volatile unsigned char*>(ptr);
    while(n--) *p++=0;
}
struct Record {
    alignas(4) std::uint8_t bytes[64]{};
    ~Record() { clear(bytes,sizeof bytes); }
    bool decode(Data& d) const {
        if(std::memcmp(bytes,"RC6PAIR1",8)) return false;
        if(bytes[53]>1) return false;
        for(unsigned i=54;i<60;++i) if(bytes[i]) return false;
        std::uint32_t crc=0xffffffffu;
        for(unsigned i=0;i<60;++i) {
            crc^=bytes[i];
            for(unsigned bit=0;bit<8;++bit) crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
        }
        for(unsigned i=0;i<4;++i)
            if(bytes[60+i]!=std::uint8_t((~crc)>>(8*i))) return false;
        std::memcpy(d.station.data(),bytes+8,6);
        std::memcpy(d.car.data(),bytes+14,6);
        d.channel=bytes[20];
        d.sport=bytes[53]==1;
        std::memcpy(d.pmk.data(),bytes+21,16);
        std::memcpy(d.lmk.data(),bytes+37,16);
        return d.channel>=1 && d.channel<=11 && !(d.station[0]&1) && !(d.car[0]&1) &&
               d.station!=d.car && d.station!=Mac{} && d.car!=Mac{} &&
               d.pmk!=Key{} && d.lmk!=Key{} && d.pmk!=d.lmk;
    }
};
}
