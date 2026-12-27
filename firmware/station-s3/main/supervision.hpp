#pragma once
#include "supervised_progress.hpp"
#include "usb_runtime.hpp"
#include <string>
namespace rc::supervised {
std::string run(const usb::UsbRuntimeSnapshot&,std::uint32_t,const char*);
bool permit4(const usb::UsbRuntimeSnapshot&,unsigned,int);
void start(bool storage);
void observe(const usb::UsbRuntimeSnapshot&,std::uint32_t);
bool latched();
std::string console(const usb::UsbRuntimeSnapshot&,std::uint32_t,bool);
}
