#include "intent_gate.hpp"
#include "station_core/station_core.hpp"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/usb_host.h"

#include <cstring>
#include <utility>

namespace {
using namespace rc;
using usb::Error;
using usb::UsbHostState;
constexpr auto kTag = "station-pilot";
constexpr auto kBootMarker = "STATION_PILOT_G29_S3_V1 USB_IN_ONLY NO_RF NO_FFB NO_DRIVE";
unsigned now_ms() { return static_cast<unsigned>(esp_timer_get_time() / 1000); }

const char* hid_status(pilot::HidStatus status) {
  switch (status) {
    case pilot::HidStatus::Missing: return "missing";
    case pilot::HidStatus::Identity: return "identity_refused";
    case pilot::HidStatus::Malformed: return "malformed";
    case pilot::HidStatus::Overflow: return "overflow";
    case pilot::HidStatus::Stale: return "stale";
    case pilot::HidStatus::Epoch: return "epoch_changed";
    case pilot::HidStatus::Gap: return "gap";
    case pilot::HidStatus::Observed: return "observed";
  }
  return "unknown";
}

void usb_daemon(void*) {
  for (;;) ESP_ERROR_CHECK(usb_host_lib_handle_events(portMAX_DELAY, nullptr));
}

// A single client owner. The only application requests are interrupt IN and
// GET_DESCRIPTOR(report), in addition to the SDK's standard USB enumeration.
class PassiveUsb {
 public:
  void start() {
    usb_host_config_t library{};
    library.intr_flags = ESP_INTR_FLAG_LEVEL1;
    ESP_ERROR_CHECK(usb_host_install(&library));
    ESP_ERROR_CHECK(usb_host_transfer_alloc(g29::kHidDescriptorBytes + 8 + 64, 0, &descriptor_));
    ESP_ERROR_CHECK(usb_host_transfer_alloc(usb::kReportBytes, 0, &input_));
    descriptor_->context = input_->context = this;
    descriptor_->callback = input_->callback = completion;
    usb_host_client_config_t client{};
    client.max_num_event_msg = usb::kQueueSize;
    client.async.client_event_callback = client_event;
    client.async.callback_arg = this;
    ESP_ERROR_CHECK(usb_host_client_register(&client, &client_));
    ESP_ERROR_CHECK(xTaskCreate(usb_daemon, "pilot_usb_daemon", 4096, nullptr, 5, nullptr) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);
  }

  void step() {
    const auto rc = usb_host_client_handle_events(client_, pdMS_TO_TICKS(5));
    if (rc != ESP_OK && rc != ESP_ERR_TIMEOUT) fail(Error::Io);
    if (descriptor_pending_ && !closing_ && now_ms() - descriptor_started_ >= 1000) fail(Error::Io);
    if (closing_) close_when_drained();
    if (!device_ && !closing_ && address_) open(std::exchange(address_, 0));
    if (closing_ || !transport_.descriptor_size() || input_pending_) return;
    input_->device_handle = device_;
    input_->bEndpointAddress = interface_.endpoint; // pinned to 0x81 before claim
    input_->num_bytes = interface_.packet_bytes;
    input_pending_ = usb_host_transfer_submit(input_) == ESP_OK;
    if (!input_pending_) fail(Error::Io);
  }

  void drain(usb::UsbRuntimeSnapshot& u) {
    u.state = state_;
    u.usb_epoch = transport_.epoch();
    u.device = observed_;
    u.interface_claimed = claimed_ && !closing_;
    u.last_error = error_;
    u.hid_batch_valid = state_ == UsbHostState::NativeReady;
    u.hid_received = transport_.hid_received();
    u.report_seq = u.hid_received;
    u.hid_dropped = transport_.hid_dropped() - drops_at_attach_;
    const auto& latest = transport_.latest();
    u.last_report_valid = latest.valid;
    u.last_report_ms = latest.local_ms;
    u.last_report_bytes.assign(latest.bytes.begin(), latest.bytes.begin() + latest.size);
    u.hid_batch.clear();
    usb::Transport::HidEvent event;
    while (transport_.hid_pop_event(event)) u.hid_batch.push_back(event);
  }

  void log_descriptor() const {
    const auto len = transport_.descriptor_size();
    if (!len) return;
    constexpr char digits[] = "0123456789abcdef";
    char hex[2 * g29::kHidDescriptorBytes + 1]{};
    for (std::size_t n = 0; n < len; ++n) {
      const auto b = transport_.descriptor()[n];
      hex[2*n] = digits[b >> 4];
      hex[2*n+1] = digits[b & 15];
    }
    ESP_LOGI(kTag, "HID descriptor epoch=%u bytes=%u hex=%s", unsigned(transport_.epoch()), unsigned(len), hex);
  }
 private:
  static void client_event(const usb_host_client_event_msg_t* e, void* context) {
    auto& h = *static_cast<PassiveUsb*>(context);
    if (e->event == USB_HOST_CLIENT_EVENT_NEW_DEV && (!h.device_ || h.closing_)) h.address_ = e->new_dev.address;
    if (e->event == USB_HOST_CLIENT_EVENT_DEV_GONE && e->dev_gone.dev_hdl == h.device_) h.fail(Error::Gone);
  }

  static void completion(usb_transfer_t* t) {
    auto& h = *static_cast<PassiveUsb*>(t->context);
    const bool descriptor = t == h.descriptor_;
    (descriptor ? h.descriptor_pending_ : h.input_pending_) = false;
    if (h.closing_) return;
    if (t->status != USB_TRANSFER_STATUS_COMPLETED) { h.fail(Error::Io); return; }
    if (descriptor) {
      if (t->actual_num_bytes != 8 + h.interface_.descriptor_bytes ||
          h.transport_.set_descriptor(h.transport_.epoch(), t->data_buffer + 8,
                                      h.interface_.descriptor_bytes) != Error::None) {
        h.fail(Error::Descriptor);
      } else h.state_ = UsbHostState::NativeReady;
      return;
    }
    if (t->actual_num_bytes != int(g29::kNativeReportBytes)) { h.fail(Error::Length); return; }
    const auto error = h.transport_.input(h.transport_.epoch(), t->data_buffer, g29::kNativeReportBytes, now_ms());
    if (error != Error::None) h.fail(error);
  }

  void fail(Error e) {
    if (!closing_) transport_.fail(e);
    state_ = e == Error::Gone ? UsbHostState::Disconnected : UsbHostState::Fault;
    error_ = e;
    closing_ = true;
  }

  void unsupported(UsbHostState state) {
    // Keep an unclaimed handle only to observe physical removal; no HID I/O.
    transport_.fail(Error::Identity);
    state_ = state;
    error_ = Error::Identity;
  }

  void close_when_drained() {
    if (input_pending_ && !flushed_ && usb_host_endpoint_halt(device_, interface_.endpoint) == ESP_OK)
      flushed_ = usb_host_endpoint_flush(device_, interface_.endpoint) == ESP_OK;
    if (descriptor_pending_ || input_pending_) return;
    if (claimed_ && usb_host_interface_release(client_, device_, interface_.number) != ESP_OK) return;
    claimed_ = false;
    if (device_ && usb_host_device_close(client_, device_) != ESP_OK) return;
    device_ = nullptr;
    closing_ = flushed_ = false;
  }

  void open(std::uint8_t address) {
    observed_ = {};
    if (usb_host_device_open(client_, address, &device_) != ESP_OK) { fail(Error::Io); return; }
    const usb_device_desc_t* d = nullptr;
    const usb_config_desc_t* c = nullptr;
    if (usb_host_get_device_descriptor(device_, &d) != ESP_OK || !d ||
        usb_host_get_active_config_descriptor(device_, &c) != ESP_OK || !c) {
      fail(Error::Descriptor); return;
    }
    observed_ = {d->idVendor, d->idProduct, d->bcdDevice, false, 0, 0, 0, 0};
    if (observed_.vid == g29::kVendorLogitech && observed_.pid == g29::kPidCompat) {
      unsupported(UsbHostState::ConnectedCompat); return;
    }
    if (observed_.vid != g29::kVendorLogitech || observed_.pid != g29::kPidNative ||
        (observed_.bcd_device != g29::kBcdNative && observed_.bcd_device != 0x6401)) {
      unsupported(UsbHostState::Fault); return;
    }
    const auto error = usb::select_interface(observed_.vid, observed_.pid, observed_.bcd_device,
        reinterpret_cast<const std::uint8_t*>(c), c->wTotalLength, interface_);
    if (error != Error::None || interface_.number != g29::kNativeInterface ||
        interface_.endpoint != g29::kEndpointIn || interface_.packet_bytes != 16 ||
        interface_.descriptor_bytes != g29::kHidDescriptorBytes) { fail(Error::Interface); return; }
    const unsigned mps = d->bMaxPacketSize0;
    if (mps != 8 && mps != 16 && mps != 32 && mps != 64) { fail(Error::Descriptor); return; }
    observed_.has_interface_0 = true;
    observed_.in_ep = interface_.endpoint;
    observed_.out_ep = interface_.out_endpoint;
    observed_.in_mps = interface_.packet_bytes;
    observed_.out_mps = interface_.out_packet_bytes;
    claimed_ = usb_host_interface_claim(client_, device_, interface_.number, 0) == ESP_OK;
    if (!claimed_ || transport_.attach(interface_) != Error::None) { fail(Error::Interface); return; }
    drops_at_attach_ = transport_.hid_dropped();
    state_ = UsbHostState::Disconnected; // descriptor pending, not ready
    error_ = Error::None;
    const auto n = interface_.descriptor_bytes;
    const std::uint8_t setup[]{0x81, 6, 0, 0x22, interface_.number, 0, std::uint8_t(n), std::uint8_t(n >> 8)};
    std::memcpy(descriptor_->data_buffer, setup, sizeof setup);
    descriptor_->device_handle = device_;
    descriptor_->bEndpointAddress = 0;
    descriptor_->num_bytes = sizeof setup + ((n + mps - 1) / mps) * mps;
    descriptor_->timeout_ms = 1000;
    descriptor_started_ = now_ms();
    descriptor_pending_ = usb_host_transfer_submit_control(client_, descriptor_) == ESP_OK;
    if (!descriptor_pending_) fail(Error::Io);
  }

  usb::Transport transport_;
  usb::Interface interface_{};
  usb::UsbDeviceInfo observed_{};
  UsbHostState state_{UsbHostState::Disconnected};
  Error error_{Error::None};
  usb_host_client_handle_t client_{};
  usb_device_handle_t device_{};
  usb_transfer_t *descriptor_{}, *input_{};
  unsigned descriptor_started_{}, drops_at_attach_{};
  std::uint8_t address_{};
  bool descriptor_pending_{}, input_pending_{}, claimed_{}, closing_{}, flushed_{};
};
}

extern "C" void app_main() {
  ESP_LOGI(kTag, "%s IDF=%s reset=%d", kBootMarker, esp_get_idf_version(), int(esp_reset_reason()));
  ESP_LOGI(kTag, "drive qualification unavailable: no calibrated record, USB stop proof, CYD or link");
  static PassiveUsb usb_host;
  static station::StationApp app(1, 0); // local diagnostic only; not a protocol boot identity
  static prototype::Control control;
  static pilot::HidCursor cursor;
  static pilot::IntentGate gate(pilot::Egress::LocalOnly);
  usb::UsbRuntimeSnapshot u;
  u.last_report_bytes.reserve(usb::kReportBytes);
  u.hid_batch.reserve(usb::Transport::kHidEventQueueSize);
  usb_host.start();
  auto previous = pilot::HidStatus::Missing;
  unsigned last_log = now_ms() - 500, descriptor_epoch = 0, logged_epoch = 0;
  for (;;) {
    usb_host.step();
    usb_host.drain(u);
    prototype::Frame f{};
    f.now = now_ms();
    const auto hid = cursor.inspect(u, f.now, true);
    app.step(f.now, u);
    if (hid.raw) f.wheel = g29::to_wheel_input(*hid.raw, u.last_report_ms, u.usb_epoch);
    f.observed = app.observed_this_step();
    f.released = app.released_this_step();
    f.transport_fault = u.state == UsbHostState::Fault;
    // No physical calibration, USB STOP proof, CYD health or radio observation.
    gate.restrict_input(f, u, hid, [](const auto&) { return contracts::WheelInput{}; });
    const auto before = control.state();
    const auto out = gate.step_control(control, f);
    const auto decision = gate.decide(f, out, before, false, false);
    if (u.state == UsbHostState::NativeReady && u.usb_epoch != descriptor_epoch) {
      descriptor_epoch = u.usb_epoch;
      usb_host.log_descriptor();
    }
    if (f.now - last_log >= 500 || previous != hid.status || logged_epoch != u.usb_epoch) {
      previous = hid.status;
      logged_epoch = u.usb_epoch;
      last_log = f.now;
      ESP_LOGI(kTag, "usb=%u error=%u hid=%s vid=%04x pid=%04x bcd=%04x epoch=%u count=%u drops=%u age_ms=%d observed=%u drive_qualified=0 local_state=%u gate=%u tx=0",
          unsigned(u.state), unsigned(u.last_error), hid_status(hid.status), unsigned(u.device.vid), unsigned(u.device.pid),
          unsigned(u.device.bcd_device), unsigned(u.usb_epoch), unsigned(u.report_seq), unsigned(u.hid_dropped),
          u.last_report_valid ? int(f.now - u.last_report_ms) : -1, unsigned(hid.status == pilot::HidStatus::Observed),
          unsigned(out.safety.state), unsigned(decision.action));
      if (hid.raw && hid.status == pilot::HidStatus::Observed) {
        const auto& r = *hid.raw;
        ESP_LOGI(kTag, "raw steer=%u pedals=%u/%u/%u hat=%u buttons=%08x",
            unsigned(r.steering_le16), unsigned(r.pedals[0]), unsigned(r.pedals[1]), unsigned(r.pedals[2]),
            unsigned(r.dpad), unsigned(r.buttons_mask));
      }
    }
    vTaskDelay(1);
  }
}
