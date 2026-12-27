#include "main/plan.hpp"
#include <cassert>
#include <string>
int main() {
    for (unsigned i=1;i<=index_of(Trial::Rtc);++i) {
        const auto cmd=std::string("wd_run ")+names[i];
        assert(index_of(parse_trial(cmd+" 24V_OFF"))==i);
        assert(parse_trial(cmd)==Trial::None);
        assert(parse_trial(cmd+" 24V_ON")==Trial::None);
        assert(parse_trial(cmd+" 24V_OFF ")==Trial::None);
    }
    for (auto cmd:{"ramp24_run + CONFIRM","ffb_prepare","ffb_test 1","wd_run none 24V_OFF"})
        assert(parse_trial(cmd)==Trial::None);
}
