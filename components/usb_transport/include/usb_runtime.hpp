#pragma once
#ifdef G29_FFB_SUPERVISED_V4
#include "pulse4.hpp"
#endif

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
  bool mode_switch_req{};
  bool expected_reconnect{};
  // Statistiques file d'événements HID
  std::uint32_t hid_dropped{};
  std::uint32_t hid_received{};
  std::uint32_t hid_consumed{};
  std::uint32_t hid_max_occupancy{};
  std::uint32_t hid_current_occupancy{};
  std::uint32_t hid_cw_ticks{};
  std::uint32_t hid_ccw_ticks{};
  // File HID (snapshot seulement - pas de pop)
  std::size_t hid_queue_size{};
  unsigned get_accepted{}, get_superseded{}, get_invalid{};
  unsigned idle_result{}, get_report_result{}, idle_attempts{}, get_report_attempts{};
#ifdef RC_G29_WATCHDOG
  WatchdogTrace wd_trace{};
#endif
#ifdef G29_FFB_SUPERVISED_V4
  Pulse4 pulse;
  bool native_wait{},native_live{},native_init{};
  unsigned prepare_rejects{};
  const char* prepare_reason="none";
#endif

#ifdef RC_PROTOTYPE
  unsigned proto_generation{};
#endif
  unsigned stop_sequence{}, stop_epoch{}, boot_count{};
  unsigned ffb_state{}, ffb_completed{}, ffb_errors{};
  bool hid_batch_valid{};
  std::vector<Transport::HidEvent> hid_batch{};
};

struct ModeSwitchResult {
  bool accepted{};
  const char* reason{""};
};

class UsbRuntimeService {
public:
  bool start();
  UsbRuntimeSnapshot snapshot() const;
  UsbRuntimeSnapshot snapshot_and_drain();
  UsbHostState state() const;
  bool request_set_idle(unsigned ms);
  bool request_get_report();
#ifdef G29_FFB_SUPERVISED_V4
  bool arm_native();
  bool queue4(int,unsigned,int,Pulse4::Settings);
#endif
  bool request_ffb_bench(int command, BenchSpring spring={});
  ModeSwitchResult request_manual_mode_switch();
  // Accesseurs file d'événements HID
  bool hid_pop_event(Transport::HidEvent& out);
  void hid_clear();
  bool hid_queue_empty() const;
  std::size_t hid_queue_size() const;
  void hid_increment_cw();
  void hid_increment_ccw();
};


} // namespace rc::usb

extern "C" void run_diag_g29_usb_runtime();
