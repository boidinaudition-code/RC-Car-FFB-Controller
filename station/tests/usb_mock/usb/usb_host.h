#pragma once
#include <cstddef>
#include <cstdint>
using esp_err_t=int;
inline constexpr int ESP_OK=0, ESP_ERR_TIMEOUT=0x107;
using usb_host_client_handle_t=void*;
using usb_device_handle_t=void*;
enum usb_host_client_event_t { USB_HOST_CLIENT_EVENT_NEW_DEV, USB_HOST_CLIENT_EVENT_DEV_GONE };
struct usb_host_client_event_msg_t {
  usb_host_client_event_t event;
  struct { std::uint8_t address; } new_dev;
  struct { usb_device_handle_t dev_hdl; } dev_gone;
};
struct usb_host_client_config_t {
  bool is_synchronous; int max_num_event_msg;
  struct { void (*client_event_callback)(const usb_host_client_event_msg_t*,void*); void* callback_arg; } async;
};
struct usb_device_desc_t { std::uint16_t idVendor, idProduct; std::uint8_t bMaxPacketSize0{64}; std::uint16_t bcdDevice{}; };
struct usb_config_desc_t { std::uint8_t bLength,bDescriptorType; std::uint16_t wTotalLength; };
enum usb_transfer_status_t { USB_TRANSFER_STATUS_COMPLETED, USB_TRANSFER_STATUS_ERROR, USB_TRANSFER_STATUS_NO_DEVICE, USB_TRANSFER_STATUS_CANCELED };
struct usb_transfer_t {
  std::uint8_t* data_buffer; std::size_t data_buffer_size;
  usb_device_handle_t device_handle; std::uint8_t bEndpointAddress;
  int num_bytes,actual_num_bytes; std::uint32_t timeout_ms;
  usb_transfer_status_t status; void (*callback)(usb_transfer_t*); void* context;
};
esp_err_t usb_host_client_register(const usb_host_client_config_t*,usb_host_client_handle_t*);
esp_err_t usb_host_client_handle_events(usb_host_client_handle_t,int);
esp_err_t usb_host_device_open(usb_host_client_handle_t,std::uint8_t,usb_device_handle_t*);
esp_err_t usb_host_get_device_descriptor(usb_device_handle_t,const usb_device_desc_t**);
esp_err_t usb_host_get_active_config_descriptor(usb_device_handle_t,const usb_config_desc_t**);
esp_err_t usb_host_device_close(usb_host_client_handle_t,usb_device_handle_t);
esp_err_t usb_host_interface_claim(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t,std::uint8_t);
esp_err_t usb_host_interface_release(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t);
esp_err_t usb_host_transfer_alloc(std::size_t,int,usb_transfer_t**);
esp_err_t usb_host_transfer_submit_control(usb_host_client_handle_t,usb_transfer_t*);
esp_err_t usb_host_transfer_submit(usb_transfer_t*);
esp_err_t usb_host_endpoint_halt(usb_device_handle_t,std::uint8_t);
esp_err_t usb_host_endpoint_flush(usb_device_handle_t,std::uint8_t);
esp_err_t usb_host_endpoint_clear(usb_device_handle_t,std::uint8_t);
