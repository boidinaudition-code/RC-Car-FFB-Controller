#pragma once
#include <cstddef>
#include <cstdint>

namespace rc::g27 {
// Offsets refer to the actual USB payload, including any report ID byte.
// A layout is supplied only by the descriptor/capture qualification layer.
struct Layout {
    std::uint8_t bytes{}, report_id{};
    bool has_report_id{};
    std::uint16_t steering{}, accelerator{}, brake{}, clutch{}, hat{};
    std::uint16_t buttons{};
    std::uint8_t button_count{};
};
struct Raw {
    std::uint16_t steering{};
    std::uint8_t accelerator{}, brake{}, clutch{}, hat{};
    std::uint32_t buttons{};
};
inline bool valid_layout(const Layout& l) {
    if (!l.bytes || l.bytes > 64 || !l.button_count || l.button_count > 32 ||
        (l.has_report_id && !l.report_id)) return false;
    const unsigned offsets[]{l.steering,l.accelerator,l.brake,l.clutch,l.hat,l.buttons};
    const unsigned widths[]{14,8,8,8,4,l.button_count};
    for (unsigned i=0;i<6;++i) {
        if (offsets[i] < (l.has_report_id ? 8u : 0u) ||
            offsets[i]+widths[i] > unsigned(l.bytes)*8u) return false;
        for (unsigned j=0;j<i;++j)
            if (offsets[i]<offsets[j]+widths[j] && offsets[j]<offsets[i]+widths[i]) return false;
    }
    return true;
}
inline std::uint32_t bits(const std::uint8_t* p,unsigned offset,unsigned width) {
    std::uint32_t v=0;
    for(unsigned i=0;i<width;++i)
        v |= std::uint32_t((p[(offset+i)/8] >> ((offset+i)%8)) & 1u) << i;
    return v;
}
// Pure raw decoder: no calibration, no logical button mapping, no ARM authority.
inline bool decode(std::uint16_t vid,std::uint16_t pid,const Layout& l,
                   const std::uint8_t* p,std::size_t n,Raw& out) {
    out={};
    if(vid!=0x046d || pid!=0xc29b || !p || !valid_layout(l) || n!=l.bytes ||
       (l.has_report_id && p[0]!=l.report_id)) return false;
    Raw x{};
    x.steering=static_cast<std::uint16_t>(bits(p,l.steering,14));
    x.accelerator=static_cast<std::uint8_t>(bits(p,l.accelerator,8));
    x.brake=static_cast<std::uint8_t>(bits(p,l.brake,8));
    x.clutch=static_cast<std::uint8_t>(bits(p,l.clutch,8));
    x.hat=static_cast<std::uint8_t>(bits(p,l.hat,4));
    if(x.hat>8) return false; // candidate convention, verify on actual descriptor
    x.buttons=bits(p,l.buttons,l.button_count);
    out=x;
    return true;
}
}
