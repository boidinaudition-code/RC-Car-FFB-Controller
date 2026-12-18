#pragma once

#include "usb_idf_host.hpp"

namespace rc::usb {

class UsbRuntimeService {
public:
  bool start();
  UsbRuntimeSnapshot snapshot() const;
  UsbHostState state() const;
  ModeSwitchResult request_manual_mode_switch();
};

} // namespace rc::usb

extern "C" void run_diag_g29_usb_runtime();
