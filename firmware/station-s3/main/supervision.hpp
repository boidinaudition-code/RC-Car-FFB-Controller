#pragma once
#include "supervised_progress.hpp"
#include "usb_runtime.hpp"
#include <string>
namespace rc::supervised {
void start(bool storage);
void observe(const usb::UsbRuntimeSnapshot&,std::uint32_t);
bool latched();
std::string console(const usb::UsbRuntimeSnapshot&,std::uint32_t,bool);
}
