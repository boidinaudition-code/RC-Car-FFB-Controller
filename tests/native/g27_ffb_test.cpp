#include "g27_ffb.hpp"
#include <cassert>
int main() {
    using namespace rc::g27;
    assert((stop_all()==Payload{0xf3,0,0,0,0,0,0}));
    assert((autocenter_off()==Payload{0xf5,0,0,0,0,0,0}));
    assert((constant_force(0)==Payload{0x13,0,0,0,0,0,0}));
    assert((constant_force(1)==Payload{0x11,8,129,128,0,0,0}));
    assert((constant_force(-1)==Payload{0x11,8,127,128,0,0,0}));
    assert(constant_force(-1000)[2]==0);
    assert(constant_force(1000)[2]==255);
    Payload p{};
    assert(range(270,p));
    assert((p==Payload{0xf8,0x81,0x0e,1,0,0,0}));
    assert(range(900,p) && p[2]==0x84 && p[3]==3);
    assert(!range(901,p) && p==Payload{});
    assert(!range(39,p));
    assert((native_mode()[0]==Payload{0xf8,0x0a,0,0,0,0,0}));
    assert((native_mode()[1]==Payload{0xf8,9,5,1,0,0,0}));  // G29: mode selector 0x05
}
