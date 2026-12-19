#include "usb_idf_host.hpp"
#include <cassert>
#include <array>
#include <algorithm>
#include <cstring>
using namespace rc::usb;
static usb_host_client_config_t client_config{};
static usb_transfer_t *control{},*input{};
static bool ctrl_pending{},in_pending{},submit_error{},gone{},closed{};
static int claims{},submitted{};
static std::array<std::uint8_t,34> config{{9,2,34,0,1,1,0,0x80,50,
  9,4,3,0,1,3,0,0,0,9,0x21,0x11,1,0,1,0x22,4,0,7,5,0x81,3,8,0,10}};
static usb_device_desc_t descriptor{0x046d,0xc24f};  // G29 native PID
esp_err_t usb_host_client_register(const usb_host_client_config_t* c,usb_host_client_handle_t* h) { client_config=*c; *h=&client_config; return 0; }
static void complete_control();
static bool dispatch_control{};
esp_err_t usb_host_client_handle_events(usb_host_client_handle_t,int) {
  if (dispatch_control) { dispatch_control=false; complete_control(); }
  return 0;
}
esp_err_t usb_host_device_open(usb_host_client_handle_t,std::uint8_t,usb_device_handle_t* d) { *d=&descriptor; closed=false; return 0; }
esp_err_t usb_host_get_device_descriptor(usb_device_handle_t,const usb_device_desc_t** d) { *d=&descriptor; return 0; }
esp_err_t usb_host_get_active_config_descriptor(usb_device_handle_t,const usb_config_desc_t** d) { *d=reinterpret_cast<const usb_config_desc_t*>(config.data()); return 0; }
esp_err_t usb_host_device_close(usb_host_client_handle_t,usb_device_handle_t) { assert(!ctrl_pending && !in_pending); closed=true; return 0; }
esp_err_t usb_host_interface_claim(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t i,std::uint8_t a) { assert(i==3 && a==0); ++claims; return 0; }
esp_err_t usb_host_interface_release(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t) { assert(!ctrl_pending && !in_pending); return 0; }
esp_err_t usb_host_transfer_alloc(std::size_t n,int,usb_transfer_t** t) {
  static usb_transfer_t transfers[2]{}; static std::uint8_t buffers[2][1032]{}; static int next=0;
  assert(next<2); *t=&transfers[next]; (*t)->data_buffer=buffers[next++]; (*t)->data_buffer_size=n; return 0;
}
esp_err_t usb_host_transfer_submit_control(usb_host_client_handle_t,usb_transfer_t* t) {
  assert(!ctrl_pending && t->bEndpointAddress==0);
  if (t->data_buffer[1]==0x0a) {
    const std::uint8_t idle[]{0x21,0x0a,0,5,3,0,0,0};
    assert(t->num_bytes==8 && std::memcmp(t->data_buffer,idle,8)==0);
    control=t; ctrl_pending=true; return 0;
  }
  assert(t->num_bytes==72);
  const std::uint8_t setup[]{0x81,6,0,0x22,3,0,4,0};
  assert(std::memcmp(t->data_buffer,setup,8)==0); control=t; ctrl_pending=true; return 0;
}
esp_err_t usb_host_transfer_submit(usb_transfer_t* t) {
  assert(!in_pending && t->bEndpointAddress==0x81 && t->num_bytes==8);
  if (submit_error) return 1;
  input=t; in_pending=true; ++submitted; return 0;
}
esp_err_t usb_host_endpoint_halt(usb_device_handle_t,std::uint8_t e) { assert(e==0x81); return 0; }
esp_err_t usb_host_endpoint_flush(usb_device_handle_t,std::uint8_t e) {
  assert(e==0x81);
  // Callback livré plus tard, jamais inline : prouve l'attente de drainage.
  return 0;
}
static void event(bool attach) {
  usb_host_client_event_msg_t e{};
  e.event=attach?USB_HOST_CLIENT_EVENT_NEW_DEV:USB_HOST_CLIENT_EVENT_DEV_GONE;
  e.new_dev.address=1; e.dev_gone.dev_hdl=&descriptor;
  gone=!attach; client_config.async.client_event_callback(&e,client_config.async.callback_arg);
}
static void complete_control() {
  ctrl_pending=false; control->actual_num_bytes=12; control->status=USB_TRANSFER_STATUS_COMPLETED;
  std::copy_n("\x05\x01\x09\x04",4,control->data_buffer+8); control->callback(control);
}
static void complete_input(usb_transfer_status_t status=USB_TRANSFER_STATUS_COMPLETED) {
  in_pending=false; input->status=status; input->actual_num_bytes=4;
  std::fill_n(input->data_buffer,4,0x42); input->callback(input);
}
int main() {
  Transport t; IdfHost host(t); assert(host.start()==ESP_OK);
  event(true); host.step(10); assert(ctrl_pending && claims==1);
  complete_control(); host.step(11); assert(in_pending && t.connected());
  complete_input(); host.step(12); assert(t.latest().valid && t.latest().bytes[0]==0x42);
  assert(host.request_set_idle(5)); assert(ctrl_pending && host.idle_result()==1);
  ctrl_pending=false; control->actual_num_bytes=8; control->status=USB_TRANSFER_STATUS_COMPLETED;
  control->callback(control); assert(host.idle_result()==2 && t.connected());
  assert(host.request_set_idle(5));
  ctrl_pending=false; control->status=USB_TRANSFER_STATUS_ERROR;
  control->callback(control); assert(host.idle_result()==3 && t.connected());
  auto epoch=t.epoch(); event(false); assert(!t.connected() && !t.latest().valid);
  host.step(13); assert(!closed); complete_input(USB_TRANSFER_STATUS_NO_DEVICE); host.step(14); assert(closed);
  event(true); host.step(15); complete_control(); host.step(16);
  assert(t.epoch()!=epoch && !t.latest().valid);
  complete_input(USB_TRANSFER_STATUS_ERROR); host.step(17);
  assert(!t.connected() && !t.latest().valid && closed && t.error()==Error::Io);
  event(true); host.step(18); complete_control(); submit_error=true; host.step(19);
  assert(!t.connected() && closed);
  submit_error=false;
  event(true); host.step(20); assert(ctrl_pending); host.step(1020);
  assert(!t.connected() && !closed); // pas de free/close d'un transfert en vol
  complete_control(); host.step(1021); assert(closed && !t.latest().valid);
  descriptor.idProduct=0xc294; event(true); host.step(1022);
  // C294 est maintenant accepté comme mode compat (G29 en mode compatible).
  // Pas d'erreur Identity, pas de ctrl_pending (pas de GET_DESCRIPTOR en compat).
  assert(!ctrl_pending && t.connected() && t.compat_mode());
  assert(host.observed_vid()==0x046d && host.observed_pid()==0xc294);
  // Simuler déconnexion du C294, reconnexion en C24F natif
  event(false); host.step(1022);  // déconnexion
  descriptor.idProduct=0xc24f;  // G29 native PID — accepted
  event(true); host.step(1023); complete_control(); host.step(1024);
  event(false); event(true); // nouvelle énumération avant drainage de l'ancien IN
  host.step(1025); assert(!closed);
  complete_input(USB_TRANSFER_STATUS_NO_DEVICE); host.step(1026);
  assert(ctrl_pending && t.connected());
  complete_control(); host.step(1027); assert(in_pending && !t.latest().valid);
  assert(t.capture(10,1027)==Error::None);
  const auto loss_epoch=t.epoch();
  for (std::size_t k=0;k<=kQueueSize;++k) { complete_input(); host.step(1028+static_cast<std::uint32_t>(k)); }
  assert(closed && !t.connected() && !t.latest().valid && t.depth()==0 && t.epoch()!=loss_epoch && t.error()==Error::Busy);
  event(true); host.step(1040); complete_control(); host.step(1041);
  // Frontière EP0 : livrer le callback DANS la pompe, pas avant step().
  event(false); host.step(1042); complete_input(USB_TRANSFER_STATUS_NO_DEVICE); host.step(1043);
  for (const std::uint32_t started : {2000u, UINT32_MAX-500u}) {
    for (const std::uint32_t delay : {999u,1000u,1001u,5000u}) {
      event(true); host.step(started); assert(ctrl_pending && !closed);
      const auto pending_epoch=t.epoch();
      const auto before=submitted;
      dispatch_control=true; host.step(started+delay);
      assert(!dispatch_control && !ctrl_pending);
      if (delay<1000) {
        assert(t.connected() && t.descriptor_size()==4 && in_pending && submitted==before+1);
        event(false); host.step(started+delay+1); assert(!closed);
        complete_input(USB_TRANSFER_STATUS_NO_DEVICE); host.step(started+delay+2);
      } else {
        assert(!t.connected() && t.descriptor_size()==0 && !t.latest().valid);
        assert(t.error()==Error::Io && t.epoch()!=pending_epoch && t.depth()==0);
        assert(!in_pending && submitted==before);
      }
      assert(closed);
    }
  }
  // Timeout sans callback : conserver EP0 ; un nouvel attachement attend le drainage.
  event(true); host.step(6000); const auto timed_epoch=t.epoch(); host.step(7000);
  assert(ctrl_pending && !closed && !t.connected() && t.epoch()!=timed_epoch);
  event(false); event(true); host.step(7001); assert(ctrl_pending && !closed);
  dispatch_control=true; host.step(7002);
  assert(ctrl_pending && t.connected() && t.descriptor_size()==0 && !in_pending);
  dispatch_control=true; host.step(7003); assert(t.descriptor_size()==4 && in_pending);
  host.abort(); assert(!t.connected());
  event(true); host.step(7004); complete_input(USB_TRANSFER_STATUS_NO_DEVICE); host.step(7005);
  assert(closed && !ctrl_pending && !t.connected());
  (void)gone;
}
