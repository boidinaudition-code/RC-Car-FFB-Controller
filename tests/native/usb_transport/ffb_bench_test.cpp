#include "usb_idf_host.hpp"
#include <cstring>
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <vector>

using namespace rc::usb;
using Payload=std::array<std::uint8_t,7>;
namespace {
usb_host_client_config_t client{};
usb_device_desc_t descriptor{0x046d,0xc24f,64,0x6401};
// Configuration du G29 6401 capturée au banc (interface 0 HID, IN 81, OUT 01).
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
unsigned allocations{};
usb_transfer_t *ctrl{}, *in{}, *out{};
bool halted{}, flushed{}, closed{};
unsigned clears{};
std::vector<Payload> packets;

void event(bool attach) {
  usb_host_client_event_msg_t e{};
  e.event=attach?USB_HOST_CLIENT_EVENT_NEW_DEV:USB_HOST_CLIENT_EVENT_DEV_GONE;
  e.new_dev.address=1; e.dev_gone.dev_hdl=&descriptor;
  client.async.client_event_callback(&e,client.async.callback_arg);
}
std::array<std::uint8_t,12> sample(int raw=31122, int pedal=255) {
  return {8,0,0,0,std::uint8_t(raw&255),std::uint8_t(raw>>8),
      std::uint8_t(pedal),255,255,128,128,16};
}
void finish_control(usb_transfer_status_t status=USB_TRANSFER_STATUS_COMPLETED, int first=8) {
  assert(ctrl);
  auto* t=ctrl; ctrl=nullptr; t->status=status;
  const auto cmd=t->data_buffer[1];
  if (cmd==6) { t->actual_num_bytes=131; std::fill_n(t->data_buffer+8,123,0); }
  else if (cmd==1) {
    t->actual_num_bytes=20; auto s=sample(); s[0]=first;
    std::copy(s.begin(),s.end(),t->data_buffer+8);
  } else { assert(cmd==0x0a); t->actual_num_bytes=8; }
  t->callback(t);
}
void finish_input(int raw=31122,int pedal=255,usb_transfer_status_t status=USB_TRANSFER_STATUS_COMPLETED, int first=8) {
  assert(in);
  auto* t=in; in=nullptr; t->status=status; t->actual_num_bytes=12;
  auto s=sample(raw,pedal); s[0]=first; std::copy(s.begin(),s.end(),t->data_buffer);
  t->callback(t);
}
void finish_out(usb_transfer_status_t status=USB_TRANSFER_STATUS_COMPLETED, int len=7) {
  assert(out);
  auto* t=out; out=nullptr; t->status=status; t->actual_num_bytes=len;
  t->callback(t);
}
void assert_packet(int cmd,int value=0) {
  assert(!packets.empty());
  Payload expected{std::uint8_t(cmd),0,0,0,0,0,0};
  if (cmd==0x0d || cmd==0x0a) expected[1]=value;
  if (cmd==0x11) expected={0x11,8,std::uint8_t(128+value),128,0,0,0};
  assert(packets.back()==expected);
}
struct Fixture {
  Transport transport;
  IdfHost host{transport};
  std::uint32_t t;
  explicit Fixture(std::uint32_t initial=10
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
                   , int fail_at=-1
#endif
                   ):t(initial) {
    allocations=0; ctrl=in=out=nullptr; halted=flushed=closed=false; clears=0; packets.clear();
    host.enable_station_idle(); assert(host.start()==ESP_OK && allocations==3);
#ifdef G29_FFB_SUPERVISED_V4
    if (fail_at==-2) assert(host.arm_native(t));
#endif
    event(true); host.step(t); finish_control(); host.step(++t);
    assert(ctrl && in); finish_control(USB_TRANSFER_STATUS_ERROR); finish_input(); host.step(++t);
    assert(host.ffb_state()==1 && host.stop_sequence()==0);
    assert_packet(0x13); finish_out(); advance(1);
#ifdef G29_FFB_SUPERVISED_V4
    if (fail_at==-2) {
      for (int cmd:{0x23,0x43,0x83,0xf8,0x0d}) {
        assert(out && packets.back()[0]==cmd); finish_out(); advance(1);
      }
      assert(host.native_initialized() && host.native_live && !host.stop_sequence());
      assert(!host.arm_native(t)); drain(); return;
    }
#endif
    assert_packet(0xf5); assert(!host.stop_sequence()); finish_out();
#if defined(G29_RAMP24_V2) || defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
    const Payload init[]={{0x23},{0x43},{0x83},{0xf8,0x81,0x84,0x03},{0x0d}};
    for (int i=0;i<5;++i) {
      advance(1);
      assert(out && packets.back()==init[i] && !host.stop_sequence());
      assert(!host.ffb_request(222));
      if (fail_at==i) {
        finish_out(USB_TRANSFER_STATUS_ERROR);
        assert(!host.stop_sequence() && host.ffb_state()==4);
        return;
      }
      finish_out();
    }
    assert(packets.size()==7);
#endif
    assert(host.stop_sequence()==1);
    drain(); assert(host.ffb_state()==0 && transport.connected());
  }
  void drain() { Transport::HidEvent e{}; while(transport.hid_pop_event(e)) {} }
  void advance(std::uint32_t dt) { t+=dt; host.step(t); drain(); }
  void report(int raw=31122,int pedal=255) {
    finish_input(raw,pedal); host.step(t); drain();
  }
  void ready(BenchSpring spring={}) {
    assert(host.ffb_request(kFfbBenchPrepare,spring));
    advance(1); assert_packet(0x13); finish_out();
    advance(1); assert_packet(0xf5); finish_out();
    assert(host.ffb_state()==2);
  }
  void stop_end(unsigned state=0) {
    advance(1); assert_packet(0x13); finish_out();
    advance(1); assert_packet(0xf5); finish_out();
    assert(host.ffb_state()==state);
  }
};
}
esp_err_t usb_host_client_register(const usb_host_client_config_t* c,usb_host_client_handle_t* h) { client=*c; *h=&client; return ESP_OK; }
esp_err_t usb_host_client_handle_events(usb_host_client_handle_t,int) { return ESP_OK; }
esp_err_t usb_host_device_open(usb_host_client_handle_t,std::uint8_t,usb_device_handle_t* d) { *d=&descriptor; return ESP_OK; }
esp_err_t usb_host_get_device_descriptor(usb_device_handle_t,const usb_device_desc_t** d) { *d=&descriptor; return ESP_OK; }
esp_err_t usb_host_get_active_config_descriptor(usb_device_handle_t,const usb_config_desc_t** d) { *d=reinterpret_cast<const usb_config_desc_t*>(config); return ESP_OK; }
esp_err_t usb_host_device_close(usb_host_client_handle_t,usb_device_handle_t) { assert(!ctrl && !in && !out); closed=true; return ESP_OK; }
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
    assert(!out && !halted && t==&transfers[2] && t->bEndpointAddress==1 && t->num_bytes==7);
    out=t; Payload p{}; std::copy_n(t->data_buffer,7,p.begin()); packets.push_back(p);
  }
  return ESP_OK;
}
esp_err_t usb_host_endpoint_halt(usb_device_handle_t,std::uint8_t e) { if(e==1) halted=true; return ESP_OK; }
esp_err_t usb_host_endpoint_flush(usb_device_handle_t,std::uint8_t e) {
  if(e==1) { if(!halted) return 1; flushed=true; }
  return ESP_OK;
}
esp_err_t usb_host_endpoint_clear(usb_device_handle_t,std::uint8_t e) {
  assert(e==1 && halted && flushed && !out); halted=flushed=false; ++clears; return ESP_OK;
}

#ifdef RC_G29_LED_SILENCE
static bool suspended=false;
extern "C" bool rc_led_suspended() { return suspended; }
#endif
#ifdef G29_FFB_SUPERVISED_V1
#include "supervised_progress.hpp"
#endif
#ifdef RC_PROTOTYPE
#include "../prototype/ffb_cases.hpp"
#endif
int main() {
#ifdef RC_PROTOTYPE
  prototype_ffb_tests();
  return 0;
#elif defined(G29_FFB_SUPERVISED_V4)
  const auto step=[](Fixture& f,int raw) {
    f.advance(10);
    f.report(raw);
    if (ctrl) finish_control();
  };
  const auto qualify=[&](Fixture& f) {
    const auto epoch=f.transport.epoch();
#ifdef G29_FFB_DRIVE_V5_1
    const auto before=packets.size();
#endif
    assert(f.host.request4(0,epoch,31122));
#ifndef G29_FFB_DRIVE_V5_3
    for (int j=0;j<4;++j) step(f,30122);
    assert(f.host.pulse.phase==Pulse4::Right);
    for (int j=0;j<4;++j) step(f,32122);
#endif
    assert(f.host.pulse.phase==Pulse4::Center);
    for (int j=0;j<52;++j) step(f,31122);
    assert(f.host.pulse.phase==Pulse4::Ready && f.host.pulse.proof(f.t));
#ifdef G29_FFB_DRIVE_V5_1
    assert(before>=7 && packets.size()==before); // No force during requalification.
#else
    assert(packets.size()==(f.host.native_live?6u:7u));
#endif
  };
#ifdef G29_FFB_DRIVE_V5_3
#include "drive53_bench.inc"
#elif defined(G29_FFB_DRIVE_V5_2)
#include "drive52_bench.inc"
#elif defined(G29_FFB_DRIVE_V5_1)
#include "drive51_bench.inc"
#elif defined(G29_FFB_DRIVE_V5)
#include "drive5_bench.inc"
#else
  {
    Fixture f(10,-2);
    assert(f.host.ffb_request(0)); f.advance(1); assert_packet(0xf5);
    finish_out(); f.advance(1); assert_packet(0x13);
    finish_out(USB_TRANSFER_STATUS_ERROR);
    assert(!f.host.stop_sequence() && !f.host.native_initialized() && f.host.ffb_state()==4);
  }
  for (int scenario=0;scenario<4;++scenario) {
    Fixture f(10,-2);
    if (scenario==0) assert(f.host.ffb_request(0));
    if (scenario==1) f.advance(60000);
    if (scenario==2) f.advance(1100);
    if (scenario==3) {
      qualify(f);
      const auto e=f.transport.epoch();
      assert(!f.host.request4(1,e,31122,{2,60}));
      assert(!f.host.request4(1,e,31122,{1,100}));
      assert(!f.host.request4(1,e,31122,{1,60,true}));
      assert(f.host.request4(1,e,31122,{1,60}));
      for (int j=0;j<10;++j) step(f,31122);
      assert_packet(0x11,1); finish_out();
      for (int j=0;j<6;++j) step(f,31122);
    }
    if (!out) f.advance(1);
    assert_packet(scenario==3?0x13:0xf5); finish_out(); f.advance(1);
    assert_packet(scenario==3?0xf5:0x13); assert(!f.host.stop_sequence()); finish_out();
    assert(f.host.stop_sequence()==1 && !f.host.native_live && !f.host.native_initialized());
    assert(!f.host.arm_native(f.t));
    if (scenario==3) {
      for (int j=0;j<30;++j) step(f,31122);
      assert(f.host.pulse.complete() && !f.host.pulse.follow());
    }
  }
  {
    Pulse4::Settings s;
    assert(Pulse4::parse("center native 24V_OFF",s)==1 && s.valid() && s.enable_only);
    assert(!s.level && s.ms==60 && !s.overlay && s.spring);
    for (auto line:{"center native","center native 24V_ON","center native 24V_OFF ",
                    "center native 24V_OFF 60","mix 1 center native 24V_OFF"})
      assert(Pulse4::command(line)==9);
    for (int scenario=0;scenario<5;++scenario) {
      Fixture f(10,scenario==4?-2:-1);
      const auto epoch=f.transport.epoch();
      assert(!f.host.request4(1,epoch,31122,s));
      qualify(f);
      assert(!f.host.request4(-1,epoch,31122,s));
      assert(!f.host.request4(1,epoch,31122,{1,60,true,false,0,true}));
      assert(!f.host.request4(1,epoch,31122,{0,60,true,false,1,true}));
      assert(!f.host.request4(1,epoch,31122,{0,150,true,false,0,true}));
      if (scenario==4) { assert(!f.host.request4(1,epoch,31122,s)); continue; }
      assert(f.host.request4(1,epoch,31122,s));
      for (int j=0;j<10;++j) step(f,31122);
      assert_packet(0x14);
      assert(packets.size()==8 && !f.host.pulse.configured && !f.host.pulse.config_ack);
      if (scenario==1) {
        finish_out(USB_TRANSFER_STATUS_ERROR);
        assert(!f.host.pulse.play_ack && f.host.ffb_state()==4);
        f.advance(20); assert_packet(0xf5); continue;
      }
      finish_out();
      if (scenario==2) assert(f.host.ffb_request(0));
      for (int j=0;j<(scenario==2?1:6);++j) step(f,31122);
      assert_packet(0xf5);
      if (scenario==3) {
        finish_out(USB_TRANSFER_STATUS_ERROR);
        assert(!f.host.pulse.stop_ack && f.host.ffb_state()==4); continue;
      }
      finish_out(); step(f,31122); assert_packet(0x13); finish_out();
      for (int j=0;j<30;++j) step(f,31122);
      assert(packets.size()==10 && !f.host.pulse.follow());
      for (const auto& packet:packets) assert(packet[0]!=0xfe && packet[0]!=0x11);
      assert(f.host.pulse.complete()==(scenario==0));
      if (!scenario) {
        assert(f.host.pulse.stop_ms==60 && f.host.pulse.stop_ack);
        assert(f.host.request4(0,epoch,31122));
        for (int j=0;j<4;++j) step(f,30122);
        for (int j=0;j<4;++j) step(f,32122);
        for (int j=0;j<52;++j) step(f,31122);
        assert(f.host.pulse.phase==Pulse4::Ready && !f.host.request4(1,epoch,31122,s));
        assert(f.host.request4(1,epoch,31122,{2,60,true}));
      }
    }
  }
  {
    Pulse4::Settings s;
    assert(Pulse4::parse("center on",s)==1 && s.spring && s.level==1 && s.ms==60);
    assert(Pulse4::parse("mix 1 p+ 5 60",s)==1 && s.overlay==5 && s.spring);
    assert(Pulse4::parse("mix 4 p- 1 150 new",s)==-1 && s.newlg && s.overlay==1);
    for (auto line:{"mix 1 p+ 6 60","mix 5 p+ 1 100","mix 1 p+ 1 50","mix 1 p+","mix 1 p+ 1 60 new extra",
                    "mix 0 p- 1 60","mix 1 p- 1 60x","mix 1 pulse_prepare","center on 5","mix 1 p+ 1 60 "})
      assert(Pulse4::command(line)==9);
  }
  for (int scenario=0;scenario<6;++scenario) {
    Fixture f;
    qualify(f);
    const auto epoch=f.transport.epoch();
    Pulse4::Settings s;
    const int sign=Pulse4::parse(scenario==1?"mix 2 p- 2 60 new":"mix 2 p+ 2 60 linux",s);
    assert(!f.host.request4(1,epoch,31122,{5,60,true,false,1}));
    assert(f.host.request4(sign,epoch,31122,s));
    for (int j=0;j<10;++j) step(f,31122);
    const Payload config{254,13,0,0,3,0,0};
    assert(out && packets.back()==config); finish_out();
    step(f,31122); assert_packet(0x14);
    if (scenario==2) {
      assert(f.host.ffb_request(0)); finish_out(); step(f,31122);
      assert_packet(0xf5); finish_out(); step(f,31122); assert_packet(0x13); finish_out();
      assert(!f.host.pulse.overlay_sent && !f.host.pulse.complete()); continue;
    }
    if (scenario==3) {
      finish_out(USB_TRANSFER_STATUS_ERROR);
      assert(f.host.ffb_state()==4 && !f.host.pulse.overlay_sent); continue;
    }
    finish_out();
    assert(f.host.pulse.play_ack && !f.host.pulse.overlay_ack);
    if (scenario==4) {
      f.report(31422);
      assert(!f.host.pulse.overlay_sent && f.host.pulse.cancelled); continue;
    }
    step(f,31122);
    if (scenario==1) {
      const Payload neg{17,0,126,0,0,0,0}; assert(packets.back()==neg);
    } else assert_packet(0x11,2);
    assert(f.host.pulse.overlay_sent && f.host.pulse.overlay_delay==10);
    if (scenario==5) {
      finish_out(USB_TRANSFER_STATUS_ERROR);
      assert(f.host.ffb_state()==4 && !f.host.pulse.complete());
      f.advance(20); assert_packet(0x13); finish_out(USB_TRANSFER_STATUS_ERROR);
      f.advance(20); assert_packet(0xf5); finish_out(USB_TRANSFER_STATUS_ERROR);
      f.advance(20); assert_packet(0x13); finish_out(USB_TRANSFER_STATUS_ERROR);
      assert(f.host.ffb_state()==4 && !f.host.pulse.stop_ack); continue;
    }
    finish_out(); assert(f.host.pulse.overlay_ack);
    for (int j=0;j<5;++j) step(f,31122);
    assert_packet(0x13); finish_out(); step(f,31122); assert_packet(0xf5); finish_out();
    for (int j=0;j<23;++j) step(f,31122);
    assert(f.host.pulse.stop_ms==60 && f.host.pulse.complete() && packets.size()==12);
  }
  for (int scenario=0;scenario<8;++scenario) {
    Fixture f;
    const auto epoch=f.transport.epoch();
    if (scenario<5) {
      assert(f.host.request4(0,epoch,31122));
      for (int j=0;j<70;++j) {
        if (scenario==0) step(f,31122);
        if (scenario==1) step(f,j<5?30122:31122);
        if (scenario==2) step(f,j<5?30122:32122);
        if (scenario==3) step(f,j<5?30122:j<10?32122:(j%2?31022:31222));
        if (scenario==4) step(f,32122);
      }
    } else {
      qualify(f);
      if (scenario==5) step(f,31422);
      if (scenario==6) for (int j=0;j<3001;++j) step(f,31122);
      if (scenario==7) f.advance(30);
    }
    assert(!f.host.request4(1,epoch,31122) && !f.host.pulse.played);
    for (const auto& packet:packets) assert(packet[0]!=0x11);
  }
  {
    Pulse4 p;
    p.phase=Pulse4::Ready; p.verified=true; p.prepared=UINT32_MAX-2999;
    assert(p.proof(27999) && !p.proof(28000));
    assert(p.remaining(26999)==1 && !p.remaining(27000));
    Pulse4 q;
    q.phase=Pulse4::Center; q.center=q.anchor=32744;
    q.stable_count=30; q.last_check=500;
    assert(q.check_sample(500,33000) && !q.stable_count);
    q.phase=Pulse4::Left; q.hits=2;
    assert(q.check_sample(500,32744) && !q.hits);
  }
  {
    Fixture f;
    assert(f.host.request4(0,f.transport.epoch(),32744)==false);
    f.report(32744);
    assert(f.host.request4(0,f.transport.epoch(),32744));
    for (int j=0;j<90;++j) step(f,32744);
    assert(!f.host.request4(-1,f.transport.epoch(),32744));
    assert(!f.host.pulse.verified && packets.size()==7);
  }
  {
    Pulse4 p;
    p.phase=Pulse4::Left; p.center=32672;
    for (unsigned t=10;t<=4500;t+=10) assert(p.check_sample(t,p.center));
    for (unsigned t=4510;t<=4530;t+=10) assert(p.check_sample(t,p.center-1000));
    assert(p.phase==Pulse4::Right && p.step_remaining(4530)==5000);
    for (unsigned t=4540;t<=9000;t+=10) assert(p.check_sample(t,p.center));
    for (unsigned t=9010;t<=9030;t+=10) assert(p.check_sample(t,p.center+1000));
    assert(p.phase==Pulse4::Center && p.step_remaining(9030)==5000);
    for (unsigned t=9040;t<14030;t+=10) assert(p.check_sample(t,p.center+300));
    assert(!p.check_sample(14030,p.center) && !std::strcmp(p.reason(),"step_timeout"));
    assert(!p.verified);
  }
  assert(Pulse4::command("p+")==1 && Pulse4::command("p-")==-1);
  assert(Pulse4::command("p")==9 && Pulse4::command("+")==9 && Pulse4::command("p++")==9);
  assert(Pulse4::command("pulse_prepare")==0 && Pulse4::command("p+ ")==9);
  {
    Fixture f;
    const auto epoch=f.transport.epoch();
    qualify(f);
    for (int j=0;j<3001 && f.host.pulse.active();++j) step(f,31122);
    assert(f.host.pulse.phase==Pulse4::Abort && f.host.pulse.can_prepare());
    assert(!f.host.request4(0,epoch,31122)); // STOP pending
    assert_packet(0x13); finish_out(); f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.request4(0,epoch,31122));
    assert(f.host.pulse.phase==Pulse4::Left && !f.host.pulse.verified && !f.host.pulse.cause);
    assert(!f.host.request4(1,epoch,31122));
    assert(!f.host.pulse.prepared && !f.host.pulse.stable_count);
    for (const auto& packet:packets) assert(packet[0]!=0x11);
  }
  {
    Pulse4::Settings s;
    assert(Pulse4::parse("p+ 1 60 new",s)==1 && s.newlg && s.valid());
    assert(Pulse4::parse("p- 6 150 linux",s)==-1 && !s.newlg);
    assert(Pulse4::parse("p- 6 150 new",s)==-1 && s.newlg);
    assert(Pulse4::parse("p+",s)==1 && !s.newlg);
    for (auto line:{"p+ 7 60 new","p+ 6 160 new","p+ 6 60 NEW","p- 6 60 new ","center 1 60 new","p+ new","p+ 6 60 new linux"})
      assert(Pulse4::command(line)==9);
    s={1,60,true,true}; assert(!s.valid());
    unsigned pct=0;
    assert(Pulse4::preview("center_preview 10",pct) && pct==10);
    assert(Pulse4::slope(10)==0 && Pulse4::gain(10)==19 && Pulse4::slope(12)==1);
    assert(Pulse4::parse("center 5 100",s)==1 && s.spring && s.level==5 && s.ms==100);
    assert(Pulse4::parse("p- 6 150",s)==-1 && !s.spring && s.level==6 && s.ms==150);
    for (auto line:{"p+ 0 60","p- 7 30","p+ 1 32","p+ 1 160","p+ 6 150x","center 10 100","center 6 100","center 0 30","p+ 2 -1"})
      assert(Pulse4::command(line)==9);
    for (unsigned modes=0;modes<4;++modes) {
    Fixture f;
    qualify(f);
    const auto epoch=f.transport.epoch();
    const auto start=f.host.pulse.prepared;
    for (int n=0;n<3;++n) {
      const bool alternate=(modes & (1u<<n))!=0;
      if (n<2) for (int j=0;j<1100;++j) step(f,31122);
      unsigned ms=n==0?30:n==1?150:100;
      int sign=n==1?-1:1;
      assert(f.host.request4(sign,epoch,31122,{n==1?6u:2u,ms,n==2,alternate && n!=2}));
      assert(!f.host.request4(sign,epoch,31122));
      unsigned sent=100+(n==2?10:0);
      for (unsigned j=10;j<=sent+ms+220;j+=10) {
        f.advance(10); if (ctrl) finish_control();
        if (n==2 && j==100) {
          const Payload expected{254,13,0,0,3,0,0};
          assert(out && packets.back()==expected); finish_out();
        } else if (j==sent) {
          if (n==2) assert_packet(0x14); else if (alternate) {
            const Payload expected{17,0,std::uint8_t(n==0?130:122),0,0,0,0};
            assert(out && packets.back()==expected);
          } else assert_packet(0x11,n==0?2:-6);
          finish_out();
          assert(f.host.pulse.play_ack);
          for (int k=0;k<7;++k) assert(f.host.pulse.play_bytes[k]==packets.back()[k]);
        } else if (j==sent+ms) { assert_packet(n==2?0xf5:0x13); finish_out(); }
        else if (j==sent+ms+10) { assert_packet(n==2?0x13:0xf5); finish_out(); }
        else assert(!out);
      }
      assert(f.host.pulse.complete() && f.host.pulse.stop_ms==ms);
      assert(!f.host.request4(1,epoch,31122));
      assert(f.host.pulse.prepared==start);
      for (int j=0;j<50;++j) step(f,31122);
    }
    assert(!f.host.request4(1,epoch,31122));
    assert(f.host.request4(0,epoch,31122));
    }
  }
  {
    Fixture f;
    qualify(f);
    assert(f.host.request4(1,f.transport.epoch(),31122,{5,100,true}));
    for (int j=0;j<10;++j) step(f,31122);
    assert(out && packets.back()[0]==254);
    f.host.ffb_request(0); finish_out(); f.advance(10);
    for (const auto& packet:packets) assert(packet[0]!=0x14);
  }
  // After PLAY, every abort must preempt the timer and cannot replay.
  for (int reason=0;reason<5;++reason) {
    Fixture f;
    const unsigned epoch=f.transport.epoch();
    qualify(f); assert(f.host.request4(-1,epoch,31122));
    for (unsigned j=1;j<=10;++j) { f.advance(10); if (ctrl) finish_control(); }
    assert_packet(0x11,-1);
    finish_out();
    if (reason==0) f.host.ffb_request(0);
    if (reason==1) f.report(31122,100);
    if (reason==2) f.report(31350);
    if (reason==3) { event(false); f.advance(1); assert(!f.host.pulse.stop_ack); continue; }
    if (reason==4) f.advance(30);
    f.advance(1); assert_packet(0x13);
    if (reason==4) {
      finish_out(USB_TRANSFER_STATUS_ERROR);
      assert(!f.host.pulse.stop_ack && f.host.ffb_errors());
      continue;
    }
    finish_out(); f.advance(1); assert_packet(0xf5); finish_out(); f.advance(1);
    assert(f.host.pulse.phase==Pulse4::Abort && f.host.pulse.stop_ack);
    assert(!f.host.pulse.can_prepare());
    assert(!f.host.request4(0,epoch,31122));
  }
  for (int sign:{-1,1}) {
    Fixture f;
    const auto epoch=f.transport.epoch();
    assert(!f.host.request4(sign,epoch,31122));
    assert(!f.host.request4(0,epoch+1,31122));
    qualify(f);
    assert(f.host.request4(sign,epoch,31122));
    for (unsigned j=1;j<=38;++j) {
      f.advance(10);
      if (ctrl) finish_control();
      if (j==10) { assert_packet(0x11,sign); finish_out(); }
      else if (j==16) { assert_packet(0x13); finish_out(); }
      else if (j==17) { assert_packet(0xf5); finish_out(); }
      else assert(!out);
    }
    const auto& p=f.host.pulse;
    assert(p.phase==Pulse4::Done && p.play_ack && p.stop_ack && p.stop_ms==60);
    assert(packets.size()==10 && p.pre>=7 && p.post>=12 && p.gap<=20);
    assert(f.host.request4(0,epoch,31122));
  }
  for (int mode=0;mode<7;++mode) {
    Fixture f;
    const auto epoch=f.transport.epoch();
    qualify(f);
    if (mode==0) { f.advance(10000); assert(!f.host.request4(1,epoch,31122)); continue; }
    assert(f.host.request4(1,epoch,31122));
    if (mode==1) f.advance(30);
    if (mode==2) f.report(31122,100);
    if (mode==3) f.report(31222);
    if (mode==4) f.host.ffb_request(0);
    if (mode==5) finish_input(31122,255,USB_TRANSFER_STATUS_COMPLETED,24);
    if (mode==6) { event(false); f.advance(1); }
    f.advance(10);
    assert(!f.host.pulse.played && !f.host.pulse.active());
    for (const auto& packet:packets) assert(packet[0]!=0x11);
  }
#endif
#endif
#ifdef G29_FFB_SUPERVISED_V3
  {
    Fixture f;
    auto epoch=f.transport.epoch();
    assert(!f.host.bench_led(epoch+1,true));
    assert(f.host.bench_led(epoch,true));
    assert(!f.host.bench_led(epoch,false));
    const Payload on{0xf8,0x12,31,0,0,0,0},off{0xf8,0x12,0,0,0,0,0};
    assert(packets.back()==on && !f.host.led_result_);
    finish_out(); assert(f.host.led_result_==1);
    assert(f.host.bench_led(epoch,false) && packets.back()==off);
    finish_out(); assert(f.host.led_result_==2);
    assert(f.host.boot_count()==1 && f.host.stop_sequence()==1);
    assert(f.host.bench_led(epoch,true));
    finish_out(USB_TRANSFER_STATUS_COMPLETED,6);
    assert(!f.host.led_result_ && f.host.ffb_errors() && !f.host.bench_led(epoch,true));
  }
#endif
#ifdef G29_FFB_SUPERVISED_V1
  rc::supervised::Progress p;
  assert(p.advance(1,1,1,UINT32_MAX-50));
  assert(!p.advance(1,2,2,20) && !p.advance(2,1,2,20) && !p.advance(2,2,1,20));
  assert(!p.overdue(48) && p.overdue(49));
  rc::supervised::Link link;
  assert(!link.fault(false,false,0,0,false));
  assert(!link.fault(true,true,1,0,false));
  assert(link.fault(true,false,1,0,false));
  assert(!link.fault(true,true,1,0,false));
  assert(link.fault(true,true,2,0,false));
  assert(link.fault(false,false,2,0,false));
  assert(link.fault(false,false,2,1,false));
#ifdef G29_FFB_SUPERVISED_V2
  {
    using rc::supervised::confirmed;
    rc::supervised::StopGuard guard;
    assert(!guard.expired(true,3,1,1,10));
    assert(!guard.expired(true,3,1,1,509));
    assert(guard.expired(true,3,1,1,510));
    assert(!guard.expired(true,3,3,1,511));
    Fixture f;
    const auto old=f.transport.epoch();
    assert(f.host.boot_count()==1 && f.host.stop_epoch()==old);
    event(false); f.advance(1);
    finish_input(31122,255,USB_TRANSFER_STATUS_NO_DEVICE);
    f.advance(1); assert(closed);
    closed=false; event(true); f.advance(1); finish_control(); f.advance(1);
    finish_control(USB_TRANSFER_STATUS_ERROR); finish_input(); f.advance(1);
    const auto current=f.transport.epoch();
    assert(current!=old && !confirmed(current,old,1));
    for (unsigned j=0;j<7;++j) {
      assert(!f.host.stop_epoch() && !f.host.stop_sequence() && out);
      assert(packets.at(7+j)==packets.at(j));
      finish_out(); f.advance(1);
    }
    assert(f.host.boot_count()==2 && confirmed(current,f.host.stop_epoch(),f.host.stop_sequence()));
  }
#endif
  for (int i=0;i<5;++i) {
    Fixture failed(10,i);
    assert(!failed.host.stop_sequence() && failed.host.ffb_state()==4);
  }
  {
    Fixture f;
    for (int cmd=-256;cmd<=256;++cmd) {
      if (!cmd) continue;
      assert(!ffb_bench_command_valid(cmd));
      assert(!f.host.ffb_request(cmd));
    }
    assert(!out && packets.size()==7);
    assert(f.host.ffb_request(0)); f.stop_end();
    assert(packets.size()==9 && f.host.stop_sequence()==2);
    assert(f.host.ffb_request(0)); f.advance(1);
    f.advance(29); assert(f.host.ffb_state()==1);
    f.advance(1); assert(f.host.ffb_state()==4);
  }
#elif defined(G29_RAMP24)
#ifdef G29_RAMP24_V2
  {
    for(int stage=0;stage<5;++stage) {
      Fixture failed(10,stage);
      assert(!failed.host.ffb_request(kRampCheck));
      assert(!failed.host.ffb_request(kRampPlus));
    }
    Fixture f(UINT32_MAX-570);
    assert(f.host.ffb_request(kRampCheck));
    for(int i=0;i<50;++i) {
      f.advance(10); assert(ctrl); finish_control(); f.drain();
    }
    assert(f.host.wd_trace.ready && f.host.ffb_request(kRampPlus));
    f.advance(10); finish_control(); finish_out();
    f.advance(10); finish_out(); finish_control();
    for(int i=1;i<=31;i++) {
      f.advance(10); assert(ctrl);
      if (i==3 || i==7) finish_input(i==3?31132:31115);
      finish_control(); f.drain();
      if (i==12) { assert_packet(0x13); finish_out(); }
      if (i==13 || i==14 || i==15) finish_out();
    }
    const auto& cap=f.host.wd_trace.capture;
    assert(cap.points[0].ms==100 && cap.points[9].ms==10);
    assert(cap.before==10 && cap.during==12 && cap.after==20);
    assert(cap.low==-7 && cap.high==10 && cap.gap==10);
    assert(f.host.wd_trace.cleanup_ack && f.host.wd_trace.stop_ms==120);
    f.advance(10); assert(!ctrl);
    f.advance(90); assert(ctrl); finish_control();
  }
  {
    RampCapture cap; cap.begin(0); cap.trigger(20);
    cap.record(22,31000,31000); cap.record(23,31001,31000);
    cap.record(63,31000,31000); cap.record(340,31001,31000);
    assert(cap.during==2 && cap.gap==40 && cap.after==0);
    assert(cap.due(20) && !cap.due(29) && cap.due(30));
  }
#endif
  static_assert(ramp_command("ramp_run + 24V_OFF")==kFfbBenchNoRequest);
  static_assert(ramp_command("ramp24_run +")==kFfbBenchNoRequest);
  static_assert(ramp_command("ramp24_run - CONFIRM")==kRampMinus);
  auto prepare=[](Fixture& f) {
    assert(!f.host.ffb_request(kRampPlus));
    assert(f.host.ffb_request(kRampCheck));
    assert(!f.host.ffb_request(kRampMinus));
    for(int i=0;i<10;i++) { f.advance(50); if(ctrl) finish_control(); f.report(); assert(!out); }
    assert(f.host.wd_trace.ready);
  };
  for(int cmd:{kRampPlus,kRampMinus}) {
    Fixture f(UINT32_MAX-200); prepare(f);
    assert(f.host.ffb_request(cmd)); assert(!f.host.ffb_request(cmd));
    f.advance(1); assert_packet(0x0d,1); finish_out();
    f.advance(1); assert(packets.back()==(cmd==kRampPlus?ramp_plus:ramp_minus)); finish_out();
    f.advance(60); f.report(31132);
    f.advance(59); assert(!out);
    f.advance(1); assert_packet(0x13); finish_out();
    f.advance(1); assert_packet(0x0d); finish_out(); f.stop_end();
    assert(f.host.wd_trace.peak==10 && f.host.wd_trace.stop_ms==120);
    assert(f.host.wd_trace.cleanup_ack && !f.host.ffb_request(kRampCheck));
  }
  {
    Fixture f; prepare(f); assert(f.host.ffb_request(kRampPlus));
    f.advance(1); finish_out(); f.advance(1); f.advance(30); finish_out();
    f.advance(89); assert(!out); f.advance(1); assert_packet(0x13);
    f.advance(32); finish_out(); f.advance(1); finish_out(); f.stop_end();
    assert(std::strcmp(f.host.wd_trace.result,"late_stop")==0);
  }
  {
    Fixture f; prepare(f); assert(f.host.ffb_request(kRampMinus));
    f.advance(1); finish_out(); f.advance(1); finish_out();
    assert(f.host.ffb_request(0)); f.stop_end(4);
    assert(!f.host.ffb_request(kRampCheck));
  }
  for(int i=0;i<5;i++) {
    Fixture f; prepare(f);
    if(i==0) { for(int j=0;j<190;j++){ f.advance(50); if(ctrl) finish_control(); f.report(); } }
    if(i==1) f.advance(185);
    if(i==2) f.report(31122,100);
    if(i==3) assert(f.host.ffb_request(0));
    if(i==4) event(false);
    assert(!f.host.ffb_request(kRampPlus) && !f.host.wd_trace.ready);
  }
  {
    Fixture f; prepare(f); assert(f.host.ffb_request(kRampPlus));
    f.advance(1); finish_out(); f.advance(1); finish_out();
    f.report(31500); assert(f.host.ffb_state()==4);
    assert_packet(0x13);
  }
#elif defined(G29_RAMP_QUAL)
  {
    Fixture f; assert(f.host.ffb_request(kRampPlus));
    f.advance(1); finish_out(); f.advance(1); finish_out();
    event(false);
    assert(f.host.ffb_state()==4 && !f.host.ffb_request(kRampMinus));
    assert(std::strcmp(f.host.wd_trace.result,"usb_disconnect")==0);
  }
  {
    Fixture f; assert(f.host.ffb_request(kRampMinus));
    f.advance(1); finish_out(); f.advance(1); finish_out(USB_TRANSFER_STATUS_ERROR);
    assert(f.host.ffb_state()==4 && !f.host.wd_trace.ramp_ack);
  }
  static_assert(ramp_command("ramp_run + 24V_OFF")==kRampPlus);
  static_assert(ramp_command("ramp_run - 24V_OFF")==kRampMinus);
  static_assert(ramp_command("ramp_run +")==kFfbBenchNoRequest);
  for(int cmd:{kRampPlus,kRampMinus}) {
    Fixture f(UINT32_MAX-60);
    assert(!f.host.ffb_request(1) && !f.host.ffb_request(kWdShort));
    assert(f.host.ffb_request(cmd));
    f.advance(1); assert_packet(0x0d,1); finish_out();
    f.advance(1);
    const Payload expected=cmd==kRampPlus?Payload{17,9,132,128,1,161,0}:Payload{17,9,128,124,0,161,0};
    assert(packets.back()==expected); finish_out();
    f.advance(119); assert(!out && f.host.wd_trace.ramp_ack);
    f.advance(1); assert_packet(0x13); finish_out();
    f.advance(1); assert_packet(0x0d); finish_out();
    f.stop_end();
    assert(f.host.wd_trace.cleanup_ack && !f.host.ffb_request(cmd));
    assert(std::strcmp(f.host.wd_trace.result,"usb_complete")==0);
  }
  {
    Fixture f; f.report(31122,100); assert(!f.host.ffb_request(kRampPlus));
    f.report(50000); assert(!f.host.ffb_request(kRampMinus));
  }
  {
    Fixture f; assert(f.host.ffb_request(kRampPlus));
    f.advance(1); finish_out(); f.advance(1); finish_out();
    assert(f.host.ffb_request(0)); f.stop_end(4);
    assert(!f.host.wd_trace.cleanup_ack);
  }
#elif defined(RC_G29_LED_SILENCE)
  for (int cmd:{kLedControl,kLed200,kLed500}) {
    Fixture f; suspended=false;
    assert(!f.host.ffb_request(1) && !f.host.ffb_request(kWdRefresh));
    assert(f.host.ffb_request(cmd));
    f.advance(1); assert(!out);
    finish_input(31122,255,USB_TRANSFER_STATUS_CANCELED);
    f.advance(1); assert_packet(0x0d,1); finish_out();
    f.advance(1); const Payload leds{0xf8,0x12,31,0,0,0,0};
    assert(packets.back()==leds); finish_out();
    f.advance(749); assert(!out && !ctrl && !in);
    f.advance(1); assert_packet(0x0a,cmd==kLedControl?0:cmd==kLed200?100:250);
    finish_out(); assert(!suspended && !ctrl && !in && !out);
    for(int i=0;i<30;++i) {
      f.advance(100); assert(!in && !ctrl && !out && !f.host.request_get_report());
    }
    assert(std::strcmp(f.host.wd_trace.result,"window_complete")==0);
    assert(f.host.wd_trace.elapsed==3000 && !f.host.wd_trace.suspended);
    f.advance(1000); assert(!in && !ctrl && !out);
    assert(!f.host.ffb_request(cmd));
  }
  {
    Fixture f;
    assert(f.host.ffb_request(kLed200));
    f.advance(500);
    assert(!f.host.wd_trace.watchdog_ack && f.host.ffb_state()==4);
  }
  {
    Fixture f; assert(f.host.ffb_request(kLedControl));
    finish_input(31122,255,USB_TRANSFER_STATUS_CANCELED);
    f.advance(1); finish_out(); f.advance(1); finish_out();
    f.advance(750); finish_out(); suspended=true; f.advance(10);
    assert(std::strcmp(f.host.wd_trace.result,"unexpected_suspend")==0);
  }
#elif defined(RC_G29_WATCHDOG)
  {
    Fixture f(UINT32_MAX-150);
    assert(f.host.ffb_request(kWdRefresh));
    f.advance(1); assert_packet(0x0d,1); finish_out();
    f.advance(1); assert_packet(0x0a,100); finish_out();
    for (unsigned i=1;i<=10;++i) {
      f.report(); f.advance(49); assert(!out);
      f.advance(1); assert(out); assert_packet(0x13); finish_out();
      assert(f.host.wd_trace.stop_acks==i);
    }
    f.advance(200); assert(!out); event(false);
    assert(f.host.wd_trace.elapsed==200 && f.host.wd_trace.max_gap_ms==50);
    assert(f.host.ffb_state()==4 && !f.host.ffb_request(kWdRefresh));
  }
  for (int scenario=0;scenario<3;++scenario) {
    Fixture f; assert(f.host.ffb_request(kWdRefresh));
    f.advance(1); finish_out(); f.advance(1); finish_out();
    if (scenario==0) f.advance(100);
    if (scenario==1) { f.advance(50); f.advance(51); finish_out(); }
    if (scenario==2) finish_input(31122,255,USB_TRANSFER_STATUS_COMPLETED,0x18);
    assert(f.host.ffb_state()==4 && !f.host.wd_trace.stop_acks);
    f.stop_end(4);
  }
#ifdef RC_G29_WD24
  static_assert(wd24_command("wd24_run 200 CONFIRM")==kWdRefresh);
  static_assert(wd24_command("wd24_run 500 CONFIRM")==kWdRefresh500);
  static_assert(wd24_command("wd24_run CONFIRM")==kFfbBenchNoRequest);
  static_assert(wd24_command("wd24_run 800 CONFIRM")==kFfbBenchNoRequest);
  for (int cmd:{kWdRefresh,kWdRefresh500}) {
    Fixture f(UINT32_MAX-900);
    assert(f.host.ffb_request(cmd));
    f.advance(1); assert_packet(0x0d,1); finish_out();
    f.advance(1); assert_packet(0x0a,cmd==kWdRefresh?100:250); finish_out();
    for (int i=0;i<10;++i) {
      f.report(); f.advance(50); assert(out); assert_packet(0x13); finish_out();
    }
    for (int i=0;i<29;++i) {
      f.advance(100); if(ctrl) finish_control();
      assert(!out);
    }
    f.advance(99); assert(!out && f.host.wd_trace.elapsed==2999);
    f.advance(1); assert(out); assert_packet(0x0a); finish_out();
    f.advance(1); assert_packet(0x0d); finish_out(); f.stop_end();
    assert(f.host.wd_trace.elapsed==3000 && f.host.wd_trace.cleanup_ack);
    assert(!f.host.ffb_request(kWdRefresh500));
  }
  {
    Fixture f;
    for (int cmd:{1,-1,kWdLong,kWdShort,kFfbBenchPrepare,kFfbBenchCenterPositive,kFfbBenchCenterNegative})
      assert(!f.host.ffb_request(cmd));
    f.report(31122,200); assert(!f.host.ffb_request(kWdRefresh));
    assert(std::strcmp(f.host.wd_trace.result,"pedal_not_released")==0);
    f.report(42000); assert(!f.host.ffb_request(kWdRefresh500));
    assert(std::strcmp(f.host.wd_trace.result,"wheel_off_center")==0);
    finish_input(31122,255,USB_TRANSFER_STATUS_COMPLETED,0x18);
    f.advance(1); assert(!f.host.ffb_request(kWdRefresh));
    assert(std::strcmp(f.host.wd_trace.result,"button_held")==0);
    f.report(); f.advance(200); assert(!f.host.ffb_request(kWdRefresh500));
    assert(std::strcmp(f.host.wd_trace.result,"stale_report")==0);
    assert(!out && !f.host.wd_trace.cycles);
    if(ctrl) finish_control();
    f.report(); assert(f.host.ffb_request(kWdRefresh500));
    f.advance(1); finish_out(); f.advance(1); assert_packet(0x0a,250); finish_out();
    for (int i=0;i<10;++i) { f.report(); f.advance(50); assert_packet(0x13); finish_out(); }
    f.advance(500); if (ctrl) finish_control(); event(false);
    assert(f.host.wd_trace.elapsed==500 && !f.host.wd_trace.cleanup_ack);
    finish_input(31122,255,USB_TRANSFER_STATUS_NO_DEVICE);
    f.advance(1); event(true); f.advance(1); finish_control(); f.advance(1);
    finish_control(USB_TRANSFER_STATUS_ERROR); f.advance(1);
    assert_packet(0x13); finish_out(); f.advance(1); assert_packet(0xf5); finish_out();
    f.report(32122);
    const auto& trace=f.host.wd_trace;
    assert(trace.stop_epoch && trace.stop_epoch==trace.return_epoch && trace.peak_delta==1000);
    assert(f.host.ffb_state()==4 && !f.host.ffb_request(kWdRefresh));
    for (const auto& packet:packets) assert(packet[0]!=0x11);
  }
#else
  for (int cmd:{kWdShort,kWdLong}) {
    Fixture f;
    assert(!f.host.ffb_request(1) && !f.host.ffb_request(kFfbBenchCenterPositive));
    assert(!f.host.ffb_request(kFfbBenchPrepare));
    assert(f.host.ffb_request(cmd));
    f.advance(1); assert_packet(0x0d,1); finish_out();
    f.advance(1); assert_packet(0x0a,cmd==kWdShort?50:100); finish_out();
    assert(f.host.wd_trace.watchdog_ack);
    for (int i=0;i<9;++i) {
      f.advance(100); if(ctrl) finish_control();
      assert(!out);
    }
    f.advance(100); assert_packet(0x0a); finish_out();
    f.advance(1); assert_packet(0x0d); finish_out();
    f.stop_end();
    assert(f.host.wd_trace.cleanup_ack && f.host.wd_trace.elapsed==1000);
    assert(!f.host.ffb_request(cmd));
  }
  {
    Fixture f; assert(f.host.ffb_request(kWdShort));
    f.advance(1); finish_out(); f.advance(1); finish_out();
    f.advance(99); event(false);
    assert(std::strcmp(f.host.wd_trace.result,"usb_disconnect")==0);
    assert(f.host.wd_trace.elapsed==99 && f.host.ffb_state()==4);
  }
  {
    Fixture f; assert(f.host.ffb_request(kWdLong));
    f.advance(1); finish_out(USB_TRANSFER_STATUS_ERROR);
    assert(!f.host.wd_trace.watchdog_ack && f.host.ffb_state()==4);
  }
  {
    Fixture f; assert(f.host.ffb_request(kWdShort));
    f.advance(1); finish_out(); assert(f.host.ffb_request(0));
    f.stop_end(4); assert(!f.host.wd_trace.watchdog_ack);
  }
#endif
#elif !defined(RC_FFB_FAKE_MOTOR)
  Fixture f; f.ready();
  const auto count=packets.size();
  for (int i=-101;i<=101;++i)
    if (i && i!=kFfbBenchPrepare) assert(!f.host.ffb_request(i));
  assert(packets.size()==count && !out);
  assert(f.host.ffb_request(0)); f.stop_end();
#else
  // No callback after flush: never reuse the buffer or permit rearming.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(1));
    const auto count=packets.size();
    f.advance(100); f.advance(20);
    for(int i=0;i<100;i++) f.advance(20);
    assert(f.host.ffb_state()==4 && halted && flushed && packets.size()==count);
    assert(!f.host.ffb_request(kFfbBenchPrepare));
    finish_out(USB_TRANSFER_STATUS_ERROR);
    f.advance(20); assert_packet(0x13); finish_out();
    f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.ffb_state()==4);
  }
  {
    Fixture f;
    assert(!f.host.ffb_request(kFfbBenchPrepare,{32000,101,25,0}));
    BenchSpring s{32000,0,100,0};
    f.ready(s);
    assert(!f.host.ffb_request(kFfbBenchCenterPositive));
    assert(f.host.ffb_request(kFfbBenchCenterPositive,s));
    f.report(28000); f.advance(20); assert(!out);
    assert(f.host.ffb_request(0)); f.stop_end();
  }
  {
    Fixture f;
    BenchSpring s{32000,30,25,100};
    f.ready(s); assert(f.host.ffb_request(kFfbBenchCenterPositive,s));
    f.report(30700); f.advance(20); assert_packet(0x11,1); finish_out();
    f.report(30800); f.advance(20); assert_packet(0x13); finish_out();
    assert(f.host.ffb_request(0)); f.stop_end();
  }
  for (int sign : {-1,1}) {
    Fixture f; f.ready();
    f.report(kG29BenchCenterRaw+sign*3001); assert(!f.host.ffb_request(1));
    f.report(kG29BenchCenterRaw+sign*3000); assert(f.host.ffb_request(1)); finish_out();
    assert(f.host.ffb_request(0)); f.stop_end();
  }
  {
    Fixture f; assert(f.host.ffb_request(kFfbBenchPrepare));
    finish_input(31122,255,USB_TRANSFER_STATUS_COMPLETED,0x18);
    f.stop_end(); f.report(); assert(!f.host.ffb_request(1));
  }
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(1)); finish_out();
    finish_input(31122,255,USB_TRANSFER_STATUS_COMPLETED,0x18);
    assert(f.host.ffb_state()==1); f.stop_end();
    assert(!f.host.ffb_request(kFfbBenchPrepare));
    f.report(); assert(!f.host.ffb_request(1));
  }
  {
    Fixture f; f.ready(); assert(f.host.request_get_report());
    finish_control(USB_TRANSFER_STATUS_COMPLETED,0);
    assert(f.host.ffb_state()==1); f.stop_end();
    assert(!f.host.ffb_request(kFfbBenchPrepare));
  }
  // STOP seul, verrouillage sans préparation, plafond, aucun conflit EP0/OUT.
  {
    Fixture f;
    assert(!f.host.ffb_request(1)); assert(!f.host.ffb_request(7));
    assert(f.host.ffb_request(0)); f.stop_end();
    f.ready(); assert(f.host.request_get_report());
    assert(f.host.ffb_request(6)); assert_packet(0x11,6);
    assert(ctrl && out && ctrl!=out);
    const auto force=packets.back(); finish_control(); assert(std::equal(force.begin(),force.end(),out->data_buffer));
    finish_out(); assert(f.host.ffb_state()==3 && !f.host.ffb_request(1));
    f.advance(100); assert(ctrl); finish_control(); f.report();
    f.advance(100); assert(ctrl); finish_control(); f.report();
    f.advance(49); assert(f.host.ffb_state()==3 && !out);
    f.advance(1); assert(f.host.ffb_state()==1 && out); assert_packet(0x13);
    finish_out(); f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.ffb_state()==0 && !f.host.ffb_request(-1));
    f.ready(); assert(!f.host.ffb_request(-7)); assert(f.host.ffb_request(-6)); assert_packet(0x11,-6);
    // STOP pendant un transfert de force : son ACK ne valide pas STOP.
    assert(f.host.ffb_request(0)); finish_out(); f.stop_end();
  }
  // Recentrage : ramping, inversion par zéro, arrêt pédale, pas de réactivation.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(kFfbBenchCenterPositive));
    f.advance(20); assert(!out); // centre, aucun couple
    f.report(26122); f.advance(20); assert_packet(0x11,1); finish_out();
    f.advance(20); assert_packet(0x11,2); finish_out();
    f.report(36122); f.advance(20); assert_packet(0x13); finish_out();
    f.advance(20); assert_packet(0x11,-1); finish_out();
    f.report(36122,200); assert_packet(0x13); finish_out();
    f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.ffb_state()==0);
  }
  // Polarité inverse et expiration de la lease fixe, même rapport toujours frais.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(kFfbBenchCenterNegative));
    f.report(26122); f.advance(20); assert_packet(0x11,-1); finish_out();
    for (unsigned i=1;i<150;++i) {
      f.report(31122); f.advance(20);
      if (out) finish_out();
    }
    assert(f.host.ffb_state()==1); f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.ffb_state()==0);
  }
  // Perte fraîcheur -> STOP et faute mémorisée, y compris compteur wrap.
  {
    Fixture f(UINT32_MAX-40); f.ready(); assert(f.host.ffb_request(1)); finish_out();
    f.advance(100); assert(ctrl);
    f.advance(100); assert_packet(0x13); finish_out(); f.advance(1); finish_out();
    assert(f.host.ffb_state()==4 && !f.host.ffb_request(kFfbBenchPrepare));
  }
  // Timeout OUT : annuler/drainer, récupérer endpoint puis STOP sans autoriser de force.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(1));
    f.advance(100); assert(f.host.ffb_state()==4 && out && !halted);
    f.advance(20); assert(out && halted && flushed);
    finish_out(USB_TRANSFER_STATUS_ERROR); f.advance(20); assert(clears==1);
    assert_packet(0x13); finish_out(); f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.ffb_state()==4 && !f.host.ffb_request(kFfbBenchPrepare));
  }
  // READY expire sans force; pédales et fenêtre de position bloquent un nouveau départ.
  {
    Fixture f; f.ready();
    for (unsigned i=0;i<100;++i) { f.report(); f.advance(100); if(ctrl) finish_control(); }
    assert(f.host.ffb_state()==0 && !f.host.ffb_request(1));
    f.report(31122,249); assert(!f.host.ffb_request(kFfbBenchPrepare));
    f.report(31122); f.ready(); f.report(35115);
    assert(!f.host.ffb_request(1) && !out);
    f.report(31122); assert(f.host.ffb_request(1)); finish_out();
    f.report(38115); assert_packet(0x13); finish_out(); f.advance(1); finish_out();
    assert(f.host.ffb_state()==0);
  }
  // Erreur IN en plein effet : tentative de STOP avant libération du device.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(1)); finish_out();
    finish_input(31122,255,USB_TRANSFER_STATUS_ERROR);
    f.advance(1); assert(!closed && f.host.ffb_state()==4); assert_packet(0x13);
    finish_out(); f.advance(1); assert_packet(0xf5); finish_out();
    f.advance(1); assert(closed && f.host.ffb_state()==4);
  }
  // Callback incomplet = défaut verrouillé, récupération et STOP.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(1)); finish_out(USB_TRANSFER_STATUS_COMPLETED,6);
    f.advance(20); assert(f.host.ffb_state()==4 && clears==1);
    assert_packet(0x13); finish_out(); f.advance(1); assert_packet(0xf5); finish_out();
    assert(f.host.ffb_state()==4);
  }
  // Retrait pendant OUT : aucun nouveau paquet, fermeture seulement après callbacks.
  {
    Fixture f; f.ready(); assert(f.host.ffb_request(-1)); const auto count=packets.size();
    const auto data=sample();
    for (unsigned i=0;i<40;++i)
      assert(f.transport.input(f.transport.epoch(),data.data(),data.size(),f.t)==Error::None);
    assert(f.transport.hid_dropped()>0);
    event(false); f.advance(1); assert(!closed);
    finish_out(USB_TRANSFER_STATUS_NO_DEVICE); finish_input(31122,255,USB_TRANSFER_STATUS_NO_DEVICE);
    f.advance(1); assert(closed && packets.size()==count && f.host.ffb_state()==4);
    closed=false; event(true); f.advance(1); finish_control(); f.advance(1);
    finish_control(USB_TRANSFER_STATUS_ERROR); f.advance(1);
    assert(f.transport.hid_dropped()>0); // no new input yet
    assert(out); assert_packet(0x13); finish_out(); f.advance(1);
    assert_packet(0xf5); finish_out(); f.advance(1);
    assert(!out && packets.size()==count+2 && f.host.ffb_state()==4);
    assert(!f.host.ffb_request(kFfbBenchPrepare));
  }
#endif
}
