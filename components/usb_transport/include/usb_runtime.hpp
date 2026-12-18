#pragma once

#include "usb_transport.hpp"

#include <cstdint>
#include <vector>

namespace rc::usb {

enum class UsbHostState : std::uint8_t {
  Disconnected = 0,
  ConnectedCompat,
  Switching,
  NativeReady,
  Fault
};

struct UsbDeviceInfo {
  std::uint16_t vid{};
  std::uint16_t pid{};
  std::uint16_t bcd_device{};
  bool has_interface_0{};
  std::uint8_t in_ep{};
  std::uint8_t out_ep{};
  std::uint16_t in_mps{};
  std::uint16_t out_mps{};
};

struct UsbRuntimeSnapshot {
  UsbHostState state{UsbHostState::Disconnected};
  bool interface_claimed{};
  bool compat_mode{};
  std::uint32_t usb_epoch{};
  UsbDeviceInfo device{};
  std::uint32_t report_seq{};
  bool last_report_valid{};
  std::uint32_t last_report_ms{};
  std::vector<std::uint8_t> last_report_bytes{};
  Error last_error{Error::None};
  ModeSwitchState mode_switch_state{ModeSwitchState::Idle};
  unsigned mode_switch_attempts{};
};

struct ModeSwitchResult {
  bool accepted{};
  const char* reason{""};
};

class UsbRuntimeService {
public:
  bool start();
  UsbRuntimeSnapshot snapshot() const;
  UsbHostState state() const;
  ModeSwitchResult request_manual_mode_switch();
};

} // namespace rc::usb

extern "C" void run_diag_g29_usb_runtime();
