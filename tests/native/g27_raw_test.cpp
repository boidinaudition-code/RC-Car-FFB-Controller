#include "g27_raw.hpp"
#include <cassert>
int main() {
    using namespace rc::g27;
    // Synthetic layout ONLY, not a captured G29 report. Offsets are HYPOTHETICAL.
    Layout l{8,1,true,8,24,32,40,48,52,12};
    const std::uint8_t p[]{1,0xff,0x3f,255,0,127,0x58,0x12};
    Raw r{};
    assert(decode(0x046d,0xc24f,l,p,sizeof p,r));
    assert(r.steering==16383 && r.accelerator==255 && r.brake==0 && r.clutch==127);
    assert(r.hat==8 && r.buttons==0x125);
    assert(!decode(0x046d,0xc29b,l,p,sizeof p,r) && r.steering==0);  // G27 PID rejected
    assert(!decode(0x046d,0xc294,l,p,sizeof p,r));
    assert(!decode(0x046d,0xc24f,l,p,sizeof p-1,r));
    assert(!decode(0x046d,0xc24f,l,nullptr,sizeof p,r));
    auto bad=l; bad.brake=bad.accelerator;
    assert(!decode(0x046d,0xc24f,bad,p,sizeof p,r));
    bad=l; bad.buttons=63;
    assert(!valid_layout(bad));
    bad=l; bad.report_id=2;
    assert(!decode(0x046d,0xc24f,bad,p,sizeof p,r));
    std::uint8_t invalid[]{1,0,0,0,0,0,9,0};
    assert(!decode(0x046d,0xc24f,l,invalid,sizeof invalid,r));
}
