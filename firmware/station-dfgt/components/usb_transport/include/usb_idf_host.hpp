#pragma once
#include "usb_transport.hpp"
#include "usb/usb_host.h"

namespace rc::usb {
// Un client/un périphérique, deux transferts réutilisés ; API IDF mockée en natif.
// Ne jamais libérer/fermer avant retour de tous les callbacks en vol.
class IdfHost {
 public:
  explicit IdfHost(Transport& transport) : transport_(transport) {}
  esp_err_t start();
  void step(std::uint32_t now_ms);
  void abort() { retired_=true; pending_address_=0; fail(Error::Io); }
  std::uint16_t observed_vid() const { return observed_vid_; }
  std::uint16_t observed_pid() const { return observed_pid_; }
 private:
  static void event(const usb_host_client_event_msg_t*,void*);
  static void completed(usb_transfer_t*);
  void open(std::uint8_t address);
  void fail(Error);
  void close_if_drained();
  Transport& transport_;
  usb_host_client_handle_t client_{};
  usb_device_handle_t device_{};
  usb_transfer_t *control_{}, *input_{};
  Interface interface_{};
  std::uint32_t now_{}, descriptor_started_{}, transfer_epoch_{};
  std::uint8_t pending_address_{};
  std::uint16_t observed_vid_{}, observed_pid_{};
  bool claimed_{}, ctrl_pending_{}, input_pending_{}, reading_{}, closing_{}, flushed_{};
  bool retired_{};
};
} // namespace rc::usb
