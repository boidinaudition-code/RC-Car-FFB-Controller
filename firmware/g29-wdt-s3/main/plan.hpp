#pragma once
#include <string_view>
enum class Trial : unsigned char { None, Soft, Task, Usb, Progress, Irq, Rtc };
inline constexpr const char* names[]={"none","soft","task","usb","progress","irq","rtc"};
inline constexpr Trial parse_trial(std::string_view s) {
    return s=="wd_run soft 24V_OFF" ? Trial::Soft :
           s=="wd_run task 24V_OFF" ? Trial::Task :
           s=="wd_run usb 24V_OFF" ? Trial::Usb :
           s=="wd_run progress 24V_OFF" ? Trial::Progress :
           s=="wd_run irq 24V_OFF" ? Trial::Irq :
           s=="wd_run rtc 24V_OFF" ? Trial::Rtc : Trial::None;
}
inline constexpr unsigned index_of(Trial t) { return static_cast<unsigned>(t); }
static_assert(parse_trial("wd_run irq")==Trial::None);
static_assert(parse_trial("wd_run rtc 24V_ON")==Trial::None);
