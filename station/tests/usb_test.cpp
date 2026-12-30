#include "rtos.hpp"
#include "steering.hpp"
#include "prototype_ffb.hpp"
#include <cstdio>

using namespace rc::usb;
namespace {
UsbRuntimeService service;
usb_host_client_config_t client{};
usb_device_desc_t descriptor{0x046d,0xc294,64,0x1350};
alignas(usb_config_desc_t) constexpr std::uint8_t compat[]{
  9,2,25,0,1,1,4,0x80,0x64,
  9,4,0,0,1,3,0,0,0,
  7,5,0x81,3,8,0,2};
// Configuration G29 6401 capturée au banc, issue du test USB du dépôt RC.
alignas(usb_config_desc_t) constexpr std::uint8_t config[]{
  9,2,66,0,2,1,4,0x80,0x64,
  9,4,0,0,2,3,0,0,0,
  9,0x21,0x11,1,0,1,0x22,123,0,
  7,5,0x81,3,16,0,2,7,5,1,3,64,0,2,
  9,4,1,0,1,3,0,0,0,
  9,0x21,0x11,1,0,1,0x22,54,0,
  7,5,0x82,3,20,0,2};
usb_transfer_t transfers[3]{};
std::uint8_t buffers[3][1032]{};
unsigned allocations{}, now{}, switched{}, initialized{}, polled{}, valid{};
unsigned starts{}, updates{}, slot_stops{}, off{}, last_play{}, token{};
constexpr unsigned lost_publisher=420, expiry=lost_publisher+proto::lease_ms;
constexpr int center=33007;
int position() {
  if (now<200 || (now>=260 && now<290)) return center;
  return now>=290 ? 26483 : 39899;
}
// Observer les octets effectivement transmis, sans réutiliser l'encodeur testé.
void check_native(const std::uint8_t* b) {
  if (initialized<7) {
    constexpr std::uint8_t init[][7]={{0x13},{0xf5},{0x23},{0x43},{0x83},{0xf8,0x81,0x84,0x03},{0x0d}};
    assert(!std::memcmp(b,init[initialized],7));
    ++initialized;
    return;
  }
  if (b[0]==0x13 || b[0]==0xf5) {
    for (unsigned i=1;i<7;++i) assert(!b[i]);
    if (b[0]==0x13) {
      assert(now==260 || now==330 || now==398 || now==expiry);
      ++slot_stops;
    } else {
      assert(now==331 || now==399 || now==expiry+1);
      ++off;
    }
    return;
  }
  assert((now>220 && now<260) || (now>290 && now<330) ||
         (now>360 && now<398) || (now>lost_publisher && now<expiry));
  assert(b[1]==0x0b); // Uniquement le ressort natif symétrique.
  constexpr auto d=center>>5;
  assert(b[2]==d/8 && b[3]==d/8 && b[5]==(d%8)*34);
  assert(b[4]==(now<260?0x88:0x99) && b[6]==(now<260?140:153));
  if (b[0]==0x11) {
    assert(starts==slot_stops);
    ++starts;
  } else {
    assert(b[0]==0x1c && starts==slot_stops+1 && now-last_play>=20);
    ++updates;
  }
  last_play=now;
}
usb_transfer_t *ctrl{}, *in{}, *out{};
struct Done {};
void event(bool attach) {
  usb_host_client_event_msg_t e{};
  e.event=attach?USB_HOST_CLIENT_EVENT_NEW_DEV:USB_HOST_CLIENT_EVENT_DEV_GONE;
  e.new_dev.address=1; e.dev_gone.dev_hdl=&descriptor;
  client.async.client_event_callback(&e,client.async.callback_arg);
}
void finish(usb_transfer_t*& pending,int n,usb_transfer_status_t state=USB_TRANSFER_STATUS_COMPLETED) {
  auto* t=pending;
  pending=nullptr;
  t->status=state;
  t->actual_num_bytes=n;
  t->callback(t);
}
void report(std::uint8_t* data,int raw) {
  const std::uint8_t bytes[]{8,0,0,0,std::uint8_t(raw),std::uint8_t(raw>>8),255,255,255,128,128,16};
  std::copy_n(bytes,12,data);
  if (now==150 || now>=200) data[6]=0;
  if (now>=300) data[7]=0;
  if (now>=400) data[8]=0;
}
}
std::int64_t esp_timer_get_time() { return now*1000; }
esp_err_t usb_host_client_handle_events(usb_host_client_handle_t,int) {
  if (now==0) event(true);
  if (now==60) { assert(switched==2); event(false); }
  if (now==65) { descriptor={0x046d,0xc24f,64,0x6401}; event(true); }
  if (now==500) {
    event(false);
    if (in) finish(in,0,USB_TRANSFER_STATUS_NO_DEVICE);
    if (ctrl) finish(ctrl,0,USB_TRANSFER_STATUS_NO_DEVICE);
    return ESP_OK;
  }
  if (ctrl) {
    const auto request=ctrl->data_buffer[1];
    if (request==9) {
      assert(switched<2 && ctrl->data_buffer[8]==0xf8);
      assert(ctrl->data_buffer[9]==(switched?0x09:0x0a));
      ++switched;
      finish(ctrl,15);
    } else if (request==6) finish(ctrl,131);
    else if (request==0x0a) finish(ctrl,0,USB_TRANSFER_STATUS_ERROR); // SET_IDLE peut échouer
    else {
      assert(request==1);
      ++polled;
      report(ctrl->data_buffer+8,position());
      finish(ctrl,20);
    }
  }
  if (out) {
    finish(out,7);
  }
  if (now==150) { assert(in); report(in->data_buffer,26483); finish(in,12); }
  if (now==260 || now==290 || now==330 || now==lost_publisher) {
    assert(in);
    report(in->data_buffer,position());
    if (now==330) in->data_buffer[0]=0x28; // Carré, arrêt FFB seul.
    finish(in,12);
  }
  return ESP_OK;
}
void vTaskDelay(unsigned dt) {
  assert(dt==1 && now<600);
  auto u=service.snapshot_and_drain();
  auto w=rc::steer::sample(u,now);
  if (now<65 || now>=500) assert(!w.valid);
  if (now>=100 && now<expiry) {
    assert(w.valid && !w.stop && u.stop_sequence>=1 && u.stop_epoch==u.usb_epoch);
    assert(u.state==UsbHostState::NativeReady && !u.ffb_errors);
    assert(u.ffb_state==0 || u.ffb_state==1 || u.ffb_state==3);
    assert(!service.request_ffb_bench(222));
    if (now<150) assert(!w.steering && !w.accelerator && !w.brake);
    if (now==150) assert(w.steering==1000 && w.accelerator==1000 && !w.brake);
    if (now>=215) assert(w.steering==rc::steer::normalize(position()) && w.accelerator==1000);
    if (now>=315) assert(w.brake==1000 && w.peak_brake==1000);
    if (now==245 || now==315 || now==380 || now==440) assert(u.ffb_state==3);
    if (now==275 || now==350 || now==410) assert(!u.ffb_state);
    if (now==330) assert(token!=u.proto_generation && u.ffb_state==1);
    if (now==397) proto::revoke(); // Modèle privé de mesures IMU.
    if (now==220 || now==360 || now==lost_publisher) token=u.proto_generation;
    // Réémettre avec l'ancien jeton après Carré ne doit pas relancer le ressort.
    if ((now>=220 && now<=390 && now%10==0) || now==lost_publisher) {
      const int demand=now<290 ? 550 : -600;
      proto::mailbox.publish({token,u.usb_epoch,now,now,u.last_report_ms,center,demand});
    }
    ++valid;
  }
  if (now>=expiry && now<500) assert(!w.valid && u.ffb_state==4);
  if (++now>=510) throw Done{};
}
esp_err_t usb_host_client_register(const usb_host_client_config_t* c,usb_host_client_handle_t* h) { client=*c; *h=&client; return ESP_OK; }
esp_err_t usb_host_device_open(usb_host_client_handle_t,std::uint8_t,usb_device_handle_t* d) { *d=&descriptor; return ESP_OK; }
esp_err_t usb_host_get_device_descriptor(usb_device_handle_t,const usb_device_desc_t** d) { *d=&descriptor; return ESP_OK; }
esp_err_t usb_host_get_active_config_descriptor(usb_device_handle_t,const usb_config_desc_t** d) { *d=reinterpret_cast<const usb_config_desc_t*>(descriptor.idProduct==0xc294 ? compat : config); return ESP_OK; }
esp_err_t usb_host_device_close(usb_host_client_handle_t,usb_device_handle_t) { assert(!ctrl && !in && !out); return ESP_OK; }
esp_err_t usb_host_interface_claim(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t n,std::uint8_t a) { assert(n==0 && a==0); return ESP_OK; }
esp_err_t usb_host_interface_release(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t) { assert(!ctrl && !in && !out); return ESP_OK; }
esp_err_t usb_host_transfer_alloc(std::size_t n,int,usb_transfer_t** t) {
  assert(allocations<3); const auto i=allocations++; *t=&transfers[i]; **t={};
  (*t)->data_buffer=buffers[i]; (*t)->data_buffer_size=n; return ESP_OK;
}
esp_err_t usb_host_transfer_submit_control(usb_host_client_handle_t,usb_transfer_t* t) {
  assert(!ctrl && t==&transfers[0] && t->bEndpointAddress==0); ctrl=t; return ESP_OK;
}
esp_err_t usb_host_transfer_submit(usb_transfer_t* t) {
  if (t->bEndpointAddress==0x81) { assert(!in && t==&transfers[1]); in=t; }
  else {
    assert(!out && t==&transfers[2] && t->bEndpointAddress==1 && t->num_bytes==7);
    check_native(t->data_buffer);
    out=t;
  }
  return ESP_OK;
}
esp_err_t usb_host_endpoint_halt(usb_device_handle_t,std::uint8_t) { return ESP_OK; }
esp_err_t usb_host_endpoint_flush(usb_device_handle_t,std::uint8_t) { return ESP_OK; }
esp_err_t usb_host_endpoint_clear(usb_device_handle_t,std::uint8_t) { return ESP_OK; }

int main() {
  static_assert(!proto::qualified && proto::spring_enabled);
  // Balayage de la consigne aux deux butées et dans la cellule centrale.
  for (int demand=-1001;demand<=1001;++demand) {
    const proto::Lease lease{1,1,0,0,0,center,demand};
    for (int raw:{26483,center-32,center,center+32,39899}) {
      auto packet=proto::packet(lease,raw,false);
      const auto mag=unsigned(demand<0?-demand:demand);
      const bool restoring=(demand>0 && raw>center+32) || (demand<0 && raw<center-32);
      if (!restoring || mag>1000 || !mag) {
        assert(packet==proto::Packet{0x13});
      } else {
        assert(packet[0]==0x11 && packet[1]==0x0b);
        assert(packet[4]==17*(15*packet[6]/255));
        assert(packet[6]==std::max(1u,mag*255/1000));
      }
    }
  }
  assert(service.start() && station_task);
  try { station_task(nullptr); } catch (const Done&) {}
  assert(switched==2 && initialized==7 && polled>=40 && valid==expiry-100);
  assert(starts==4 && updates>=4 && slot_stops==4 && off==3);
  std::printf("C294 -> C24F/6401, USB init=%u, GET_REPORT=%u, HID valid=%u, spring=%u, updates=%u, centre, Square, revoke, timeout, disconnect OK\n",
              initialized,polled,valid,starts,updates);
}
