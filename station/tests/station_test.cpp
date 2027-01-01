#include "steering.hpp"
#include "proto_ffb.hpp"
#include "idle_center.hpp"
#include "feedback.hpp"
#include "tuning_menu.hpp"
#include "radio/esp_now_backend.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <vector>

using namespace rc;
using namespace rc::steer;
namespace {
radio::Mac local{{2,0,0,0,0,1}}, remote{{2,0,0,0,0,2}};
esp_now_recv_cb_t rx{};
esp_now_send_cb_t tx{};
esp_now_peer_info_t stored{};
std::uint64_t clock_ms{};
std::vector<std::uint8_t> packet;
bool fail_send{};
}

int esp_now_init() { return ESP_OK; }
int esp_now_deinit() { return ESP_OK; }
int esp_now_set_pmk(const std::uint8_t*) { return ESP_OK; }
int esp_now_add_peer(const esp_now_peer_info_t* peer) { stored=*peer; return ESP_OK; }
int esp_now_get_peer(const std::uint8_t*,esp_now_peer_info_t* p) { *p=stored; return ESP_OK; }
int esp_now_register_recv_cb(esp_now_recv_cb_t cb) { rx=cb; return ESP_OK; }
int esp_now_register_send_cb(esp_now_send_cb_t cb) { tx=cb; return ESP_OK; }
int esp_now_unregister_recv_cb() { rx=nullptr; return ESP_OK; }
int esp_now_unregister_send_cb() { tx=nullptr; return ESP_OK; }
int esp_now_send(const std::uint8_t* mac,const std::uint8_t* data,std::size_t n) {
  assert(std::equal(remote.begin(),remote.end(),mac) && stored.encrypt && packet.empty());
  if (fail_send) return -1;
  packet.assign(data,data+n);
  return ESP_OK;
}
int esp_wifi_get_channel(std::uint8_t* c,wifi_second_chan_t* s) {
  *c=6; *s=WIFI_SECOND_CHAN_NONE; return ESP_OK;
}
int esp_wifi_get_mac(wifi_interface_t,std::uint8_t* m) {
  std::copy(local.begin(),local.end(),m); return ESP_OK;
}
void esp_fill_random(void* out,std::size_t size) {
  static unsigned char serial=0;
  std::fill_n(static_cast<unsigned char*>(out),size,++serial);
}
std::int64_t esp_timer_get_time() { return static_cast<std::int64_t>(clock_ms*1000); }

namespace {
class Remote final : public radio::Backend {
 public:
  bool encrypted_peer_ready() const override { return true; }
  bool fresh_nonce(std::uint64_t& n) override { n=++id_; return true; }
  bool try_send(Bytes b) override {
    esp_now_recv_info_t info{remote.data(),local.data(),nullptr};
    rx(&info,b.data,static_cast<int>(b.size));
    return true;
  }
 private:
  std::uint64_t id_{};
};

usb::UsbRuntimeSnapshot native(unsigned now, int raw=kCenter) {
  usb::UsbRuntimeSnapshot u;
  u.state=usb::UsbHostState::NativeReady;
  u.interface_claimed=u.hid_batch_valid=u.last_report_valid=true;
  u.usb_epoch=u.stop_epoch=u.stop_sequence=1;
  u.device={0x046d,0xc24f,0x6401,true,0x81,1,16,64};
  u.last_report_ms=now;
  u.last_report_bytes={8,0,0,0,std::uint8_t(raw),std::uint8_t(raw>>8),255,255,255,0x80,0x80,0x10};
  return u;
}

void test_hid() {
  assert(normalize(0)==1000 && normalize(23221)==1000);
  assert(normalize(65535)==-1000 && normalize(43345)==-1000);
  for (int i=1;i<=65535;++i) assert(normalize(i)<=normalize(i-1));
  static_assert(kDeadLeft==109 && kDeadRight==115);
  for (int i=kCenter-kDeadLeft;i<=kCenter+kDeadRight;++i) assert(normalize(i)==0);
  assert(normalize(kCenter-kDeadLeft-6)>0 && normalize(kCenter+kDeadRight+6)<0);
  assert(normalize(28059)==500 && normalize(38234)==-500);
  assert(pedal(0)==1000 && pedal(123)==502 && pedal(246)==4);
  for (int i=1;i<=255;++i) assert(pedal(i)<=pedal(i-1));
  for (int i=247;i<=255;++i) assert(!pedal(i));
  auto p=native(3);
  p.last_report_bytes[8]=0; // embrayage sans effet
  assert(!sample(p,4).accelerator && !sample(p,4).brake);
  p.last_report_bytes[6]=0;
  assert(sample(p,4).accelerator==1000 && !sample(p,4).brake);
  p.last_report_bytes[7]=123;
  assert(sample(p,4).brake==502 && sample(p,4).peak_brake==502);
  p.hid_batch.push_back({{8,0,0,0,0,0,255,0,255},12,2,1});
  assert(sample(p,4).brake==502 && sample(p,4).peak_brake==1000);
  assert(sample(native(3),102).valid && !sample(native(3),103).valid);
  assert(sample(native(UINT32_MAX-90),8).valid && !sample(native(UINT32_MAX-90),9).valid);
  auto u=native(3);
  u.compat_mode=true;
  assert(!sample(u,4).valid);
  u=native(3); u.device.pid=0xc294;
  assert(!sample(u,4).valid);
  u=native(3); u.device.bcd_device=0x6400;
  assert(!sample(u,4).valid);
  u=native(3); u.last_report_bytes.resize(8);
  assert(!sample(u,4).valid);
  u=native(3); u.last_report_bytes[0]=15;
  assert(!sample(u,4).valid);
  u=native(3); u.last_report_bytes[3]=0x20;
  assert(!sample(u,4).valid);
  u=native(3); u.last_report_bytes[3]=0x10;
  assert(sample(u,4).stop);
  u=native(3); u.last_report_bytes[1]=0x10;
  assert(sample(u,4).stop);
  u=native(3); u.hid_batch.push_back({{8,0x10},12,2,1});
  assert(sample(u,4).stop);
  u.hid_batch[0].epoch=2;
  assert(!sample(u,4).valid);
}

void test_menu() {
  using namespace rc::contracts;
  constexpr unsigned l3=1u<<11, plus=1u<<19, minus=1u<<20, dial=1u<<21;
  constexpr unsigned triangle=1u<<3, cross=1, circle=1u<<2;
  struct Store {
    Tuning data{};
    unsigned writes{};
    bool good=true;
    bool begin(Tuning& values) { values=data; return true; }
    bool save(const Tuning& values) { ++writes; if(good) data=values; return good; }
  } store;
  store.data.profiles[0]={10,20,30,40,50,60};
  store.data.profiles[1]={90,80,70,60,50,40};
  store.data.profiles[2]={15,15,15,15,15,15};
  TuningMenu menu;
  menu.begin(store);
  Status s;
  s.radio.session={true,2,3};
  s.radio.telemetry=Telemetry{};
  s.radio.link_health.valid=s.radio.ack_health.valid=s.radio.ack_health.progressing=true;
  s.radio.remote_state_valid=true;
  std::uint32_t now=UINT32_MAX-400;
  bool shown=true,armed=false;
  auto feed=[&](const usb::UsbRuntimeSnapshot& u) {
    s.local=s.radio.remote_state=armed?State::Armed:State::Disarmed;
    s.now=now;
    s.wheel=sample(u,now);
    s.armable=!armed;
    menu.step(u,s,shown);
    menu.persist(store,s,u);
  };
  auto send=[&](unsigned b=0,unsigned step=5,unsigned hat=8,unsigned gas=255) {
    now+=step;
    auto u=native(now);
    const auto word=(b<<4)|hat;
    for(int i=0;i<4;++i) u.last_report_bytes[i]=std::uint8_t(word>>(8*i));
    u.last_report_bytes[6]=gas;
    feed(u);
  };
  auto tap=[&](unsigned b,unsigned hat=8) { send(b,5,hat); send(); };
  // Bloquer les touches tenues à l'initialisation. Seul un maintien
  // continu d'une seconde ouvre le diagnostic, même au bouclage de millis.
  send(l3); send(l3); send(); assert(!s.profile);
  send(triangle); assert(!s.armable && s.menu_event==Screen::HoldDiag);
  for(unsigned i=1;i<=9;++i) send(triangle,90);
  assert(s.diag_progress==81 && s.page==1);
  send(triangle,90); send(triangle,90); send(triangle,9);
  assert(s.diag_progress==99 && s.page==1);
  send(triangle,1); send(triangle); send();
  assert(s.page==4 && !s.armable && s.menu_event==Screen::Offline);
  tap(plus); tap(l3); tap(0,6); assert(s.page==4 && !s.profile && !menu.dirty());
  tap(triangle); assert(s.page==1 && s.armable);
  send(triangle); send(triangle,500); send();
  assert(s.page==1 && s.menu_event==Screen::Offline);
  send(triangle); send(triangle,500); shown=false; send(triangle);
  shown=true; send(triangle,1000); send(); assert(s.page==1);
  // Un cran par front. +/− fonctionnent depuis Conduite, la molette
  // reste sans effet tant qu'aucun champ n'est en cours d'édition.
  tap(dial); tap(plus|minus); tap(plus,2); tap(l3|kOptions);
  assert(!menu.dirty());
  send(plus); send(plus,80); send();
  assert(s.target.gain_pct==15 && s.menu_event==Screen::GainUp);
  tap(minus); assert(s.spring.gain_pct==10 && s.menu_event==Screen::GainDown);
  tap(0,6); assert(s.page==3 && !s.armable && s.row==0);
  tap(cross); tap(0,0); tap(dial);
  assert(s.edit==1 && s.candidate==20 && s.spring.gain_pct==10);
  tap(circle); assert(!s.edit && s.spring.gain_pct==10);
  const unsigned ids[]={1,5,6,7,8,9};
  for(unsigned i=0;i<6;++i) {
    tap(cross); assert(s.edit==ids[i] && s.row==i);
    tap(0,4); tap(cross); tap(0,4);
  }
  assert(!s.row && s.spring.gain_pct==5 && s.spring.center_pct==15 &&
         s.spring.damping_pct==25 && s.spring.lateral_pct==35 &&
         s.spring.yaw_pct==45 && s.spring.road_pct==55);
  store.good=false; send(0,450); send();
  assert(menu.dirty() && s.save_error && s.menu_event==Screen::SaveError);
  const auto writes=store.writes;
  store.good=true;
  send(0,4900); assert(store.writes==writes);
  send(0,100); send();
  assert(!menu.dirty() && !s.save_error && s.menu_event==Screen::Saved);
  tap(triangle); assert(menu.drive_page());
  // Un appui puis un relâchement dans le même lot HID. Un contact de
  // frein dans ce lot empêche tout changement, même une fois relâché.
  now+=5;
  auto u=native(now);
  u.hid_batch.push_back({{8,128,0,0,0xef,0x80,255,200,255},12,now-1,1});
  feed(u); assert(s.menu_event==Screen::ProfilePedals && s.profile==0);
  send(l3,10,8,100); send(l3); send();
  assert(s.profile==0 && !menu.dirty());
  u.hid_batch[0].data[7]=255;
  feed(u); assert(s.profile==1 && s.menu_event==Screen::Profile);
  tap(l3); tap(l3); assert(!s.profile);
  send(0,1194); assert(s.menu_event==Screen::Profile);
  send(0,1); assert(s.menu_event==Screen::Offline);
  // En conduite, interdire les menus et repartir de la valeur instantanée
  // si L3 est pressé une seconde fois avant la fin des 500 ms.
  armed=true; send(); tap(0,2); send(triangle); send(triangle,1200); send();
  assert(s.page==1 && s.menu_event==Screen::Offline);
  const auto before=store.writes;
  now=UINT32_MAX-100;
  send(l3); assert(s.spring.gain_pct==5 && s.target.gain_pct==90);
  send(l3,250); assert(s.spring.gain_pct==45 && s.spring.center_pct==45);
  send(0,5); send(l3,5);
  assert(s.profile==2 && s.target.gain_pct==15 && s.spring.gain_pct==45);
  shown=false; send(0,250); assert(s.spring.gain_pct==30);
  shown=true; send(0,249); assert(s.spring.gain_pct==20);
  send(0,1); assert(s.spring.gain_pct==15 && !s.edit);
  for(int n=0;n<25;n++) tap(plus);
  assert(s.spring.gain_pct==100);
  for(int n=0;n<25;n++) tap(minus);
  assert(s.spring.gain_pct==0 && store.writes==before && menu.dirty());
  armed=false; send(0,500); assert(!menu.dirty() && store.data.active==2);
  assert(store.data.profiles[2].gain_pct==0 && store.data.profiles[1].gain_pct==90);
  std::puts("V11 menu, triangle, ±5, L3, refus, 500 ms, lot USB, bouclage et NVS OK");
}

void test_filter(radio::EspNowBackend& backend) {
  SteeringBackend gate(backend);
  wire::Codec codec;
  for (auto c:{Command{0,101,0,0},Command{0,1,1,0},Command{0,0,5,kCommandRun},
               Command{1,0,0,0},Command{0,101,0,kCommandRun},Command{0,1,1,kCommandRun},Command{0,0,0,kCommandDisarm},
               Command{0,1,0,kCommandStop},Command{0,0,1,kCommandStop},
               Command{1,0,0,kCommandStop},Command{0,0,0,kCommandRun|kCommandStop}}) {
    RadioFrame f{{RadioType::Command,10,20,2,1,true},c};
    std::array<std::uint8_t,kMaxDecodedBytes> data{};
    auto n=codec.encode_radio(f,Direction::StationToCar,{data.data(),data.size()});
    assert(n.value && !gate.try_send({data.data(),*n.value}) && packet.empty());
  }
}

// Session radio v6 des deux côtés et vrai backend station, pilote Wi-Fi simulé.
struct Rig {
  explicit Rig(radio::EspNowBackend& peer) : bridge(peer) {
    t.state=State::Disarmed;
    t.firmware_version=0x90000;
    t.steering_pwm_us=1500;
    t.esc_pwm_us=1500;
    t.validity=12;
    car.set_local_telemetry(t);
    car.set_outputs_safe(true);

  }
  Telemetry t{};
  Remote remote_peer;
  radio::Session car{radio::Role::Car,remote_peer};
  Bridge<radio::EspNowBackend> bridge;
  std::optional<Command> command;
  std::optional<RadioType> sent;
  Status last{};
  bool lost{}, silent{}, refuse{}, drop_ack{};
  unsigned arm_count{}, run_count{};
  std::uint32_t dropped{};

  void step(usb::UsbRuntimeSnapshot u,unsigned delay=0,bool drive=true) {
    auto now=static_cast<std::uint32_t>(clock_ms);
    clock_ms+=delay;
    car.tick(now);
    if (!car.observation(now).session.valid) {
      t.state=State::Disarmed;
      car.set_local_telemetry(t);
    }
    u.hid_dropped=dropped;
    last=bridge.step(u,now,drive);
    command.reset();
    sent.reset();
    if (!packet.empty()) {
      wire::Codec codec;
      const Bytes bytes{packet.data(),packet.size()};
      const auto f=codec.decode_radio(bytes,Direction::StationToCar);
      assert(f.value);
      sent=f.value->header.type;
      tx(remote.data(),lost?ESP_NOW_SEND_FAIL:ESP_NOW_SEND_SUCCESS);
      if (!lost && !silent) {
        car.receive(bytes,now);
        command=car.take_command();
        if (command) {
          assert(command->accelerator<=100 && command->brake<=1000);
          assert(!command->accelerator || !command->brake);
          if (command->flags==kCommandArm) {
            assert(!command->accelerator && !command->steering && !command->brake);
            ++arm_count;
            if (!refuse) t.state=State::Armed;
          } else if (command->flags==kCommandRun) {
            assert(t.state==State::Armed);
            ++run_count;
          } else assert(!command->accelerator && !command->steering && !command->brake && !command->flags);
          car.set_local_telemetry(t);
          if (!drop_ack || command->flags!=kCommandArm) assert(car.send_telemetry(now));
        }
      }
      packet.clear();
    }
    const auto s=panel_snapshot(last,true);
    UartFrame frame{{UartType::Snapshot,1,2,3},s};
    wire::Codec codec;
    std::array<std::uint8_t,kMaxCobsBytes+1> bytes{};
    auto n=codec.encode_uart(frame,Direction::StationToCyd,{bytes.data(),bytes.size()});
    assert(n.value);
    assert(s.accel==last.wheel.accelerator && s.brake==last.wheel.brake && s.accel_limit_pct==10);
    assert(!s.ffb_permille && s.local_state==last.local);
    assert(((s.flags&4096)!=0)==last.armable);
    if (last.linked()) {
      assert(s.steering_pwm_us==1500 && (s.validity&256));
      assert(s.esc_pwm_us==1500 && (s.validity&512));
    }
    clock_ms+=10;
  }

  void wheel(int raw=kCenter) { step(native(clock_ms,raw)); }
  void hold(unsigned ticks) {
    for (unsigned i=0;i<ticks;++i) {
      auto u=native(clock_ms);
      u.last_report_bytes[1]=0x20;
      step(u);
    }
  }
  void wait(unsigned ticks) { while(ticks--) wheel(); }
  void arm() {
    wait(60);
    assert(last.armable);
    const auto old=arm_count;
    hold(100);
    assert(arm_count==old);
    for(unsigned i=0;i<20;++i) {
      wheel();
      if (command && command->flags==kCommandRun) {
        assert(!command->brake && !command->accelerator && !command->steering);
        assert(arm_count==old+1 && last.local==State::Armed);
        return;
      }
    }
    assert(false);
  }
  void resume() {
    for (unsigned i=0;i<120;++i) {
      wheel();
      if (command) {
        assert(!command->steering && last.linked());
        return;
      }
    }
    assert(false);
  }
  void stopped() {
    assert(!last.linked() && sent==RadioType::Command && car.take_received_stop());
  }
};

void test_startup_drive(radio::EspNowBackend& peer) {
  Rig rig(peer);
  StartupCenter center;
  Feedback f;
  rig.t.validity=45;
  rig.t.az=981;
  rig.t.imu_age_ms=4;
  rig.t.roll_ddeg=0;
  rig.car.set_local_telemetry(rig.t);
  auto cycle=[&](int position,unsigned key=0,unsigned state=0) {
    auto u=native(clock_ms,position);
    u.last_report_bytes[1]=key;
    u.proto_generation=usb::proto::generation.load();
    u.ffb_state=state;
    rig.step(u,0,!center.busy());
    center.step(u,rig.last,f.usb_ready(u));
    f.step(u,rig.last,center.busy());
    if(center.busy()) {
      assert(!rig.last.armable && !rig.last.ffb_requested && !rig.last.ffb_active);
      assert(!rig.arm_count && !rig.run_count);
    }
    if(rig.last.linked()) assert(rig.last.imu_ok);
  };
  const int left=9994; // V9.2 captured plateau at -317.4 degrees
  for(unsigned ms=0;ms<=4000;ms+=10) cycle(left);
  assert(center.phase()==StartupCenter::Phase::Seek && rig.last.imu_ok);
  for(int i=1;i<=200;++i) cycle(left+(kCenter-left)*i/200,0,3);
  for(int i=1;i<=35;++i) cycle(kCenter);
  assert(center.phase()==StartupCenter::Phase::Ok);
  usb::proto::revoke();
  cycle(kCenter,0,1);
  for(int i=0;i<80;i++) cycle(kCenter);
  assert(rig.last.armable && !rig.last.ffb_requested);
  for(int i=0;i<110;i++) cycle(kCenter,0x40);
  cycle(kCenter);
  assert(rig.last.ffb_requested && !rig.last.ffb_active);
  for(int i=0;i<80;i++) cycle(kCenter);
  for(int i=0;i<110;i++) cycle(kCenter,0x20);
  for(int i=0;i<20;i++) cycle(kCenter);
  assert(rig.last.local==State::Armed && rig.last.ffb_active && !f.log.cut.why);
  assert(rig.arm_count==1 && rig.run_count);
  cycle(kCenter,0x10);
  assert(!rig.last.ffb_active && !rig.last.ffb_requested);
  assert(center.phase()==StartupCenter::Phase::Ok);
  rig.stopped();
  std::puts("V9.4 startup + ESP-NOW, no drive during centering, IMU, R3, OPTIONS, FFB, SHARE OK");
}

void test_session(radio::EspNowBackend& peer) {
  clock_ms=UINT32_MAX-35;
  Rig r(peer);
  r.step({});
  assert(!r.sent);
  r.wheel(); assert(r.sent==RadioType::Hello);
  r.wheel(); assert(r.sent==RadioType::Confirm);
  r.wheel();
  assert(r.command && !r.command->steering && !r.command->accelerator && !r.command->brake);
  auto pedals=[&](unsigned acc,unsigned brake,bool tap=false) {
    auto u=native(clock_ms,kLeft);
    u.last_report_bytes[6]=acc;
    u.last_report_bytes[7]=brake;
    if (tap) u.hid_batch.push_back({{8,0,0,0,0,0,0,0,255},12,std::uint32_t(clock_ms),1});
    r.step(u);
  };
  r.hold(120); r.wait(60); // OPTIONS maintenu dès la connexion
  assert(!r.arm_count && r.last.armable);
  r.hold(99); r.wait(60); assert(!r.arm_count); // 990 ms
  r.hold(100); pedals(0,255); r.wait(60);
  assert(!r.arm_count && !r.run_count);
  r.hold(60);
  auto interrupted=native(clock_ms);
  interrupted.last_report_bytes[1]=0x20;
  interrupted.hid_batch.push_back({{8,0x20,0,0,0xef,0x80,255,0,255},12,std::uint32_t(clock_ms),1});
  r.step(interrupted); r.hold(55); r.wait(60);
  assert(!r.arm_count && !r.run_count);
  r.hold(100); r.wait(2);
  assert(r.arm_count==1 && !r.run_count);
  pedals(255,0); r.stopped(); // frein lors de l'acquittement
  r.resume();
  r.refuse=true;
  r.wait(60); r.hold(105); r.wait(40);
  assert(r.arm_count==2 && !r.run_count);
  r.refuse=false;
  r.resume();
  r.drop_ack=true; // Acquittement de la trame neutre suivant ARM
  r.arm();
  r.drop_ack=false;
  for (unsigned raw=0;raw<256;++raw) {
    pedals(raw,255); pedals(raw,255);
    assert(r.command && r.command->steering==1000 && !r.command->brake);
    assert(r.command->accelerator==(pedal(raw)+5)/10);
    pedals(0,raw); pedals(0,raw);
    assert(r.command && r.command->brake==(raw<247 ? std::max<unsigned>(1,percent(pedal(raw))*10u) : 0u));
    assert(r.command->accelerator==(raw<247 ? 0 : 100));
    pedals(255,255); pedals(255,255);
    assert(r.command && !r.command->brake && !r.command->accelerator);
  }
  pedals(0,255,true); assert(r.command && r.command->brake==1000 && !r.command->accelerator);
  pedals(0,255);
  assert(r.command && r.command->brake==1000 && !r.command->accelerator);
  pedals(0,255); pedals(0,255);
  assert(r.command && r.command->brake==1 && !r.command->accelerator);
  pedals(255,255); pedals(255,255);
  assert(r.command && !r.command->brake && !r.command->accelerator);
  pedals(0,255); pedals(0,255);
  assert(r.command && !r.command->brake && r.command->accelerator==100);

  // Une perte RF des deux paquets portant l’appui bref l'appui bref ne doit pas rendre les gaz.
  r.lost=true;
  pedals(0,255,true);
  pedals(0,255);
  assert(r.sent==RadioType::Command && !r.command);
  r.lost=false;
  for (int i=0;i<8;++i) {
    pedals(0,255); pedals(0,255);
    assert(r.command && r.command->brake==1 && !r.command->accelerator);
    assert(r.last.wheel.accelerator==1000 && r.last.wheel.brake==0);
  }
  pedals(255,0); pedals(255,0); // seule la pédale de frein reste appuyée
  assert(r.command && r.command->brake==1000 && !r.command->accelerator);
  pedals(0,255); pedals(0,255); // pas de passage commun au repos
  assert(r.command && r.command->brake==1 && !r.command->accelerator);
  pedals(255,255); pedals(255,255);
  assert(r.command && !r.command->brake && !r.command->accelerator);
  pedals(0,255); pedals(0,255);
  assert(r.command && !r.command->brake && r.command->accelerator==100);
  for (int i=0;i<15;++i) {
    r.wheel(kLeft); assert(r.command && r.command->steering==1000);
    r.wheel(kLeft); assert(r.command && r.command->steering==1000);
    r.wheel(kRight); assert(r.command && r.command->steering==-1000);
    r.wheel(kRight); assert(r.command && r.command->steering==-1000);
  }
  auto u=native(clock_ms);
  u.hid_batch.push_back({{8,0,0,0x10},12,std::uint32_t(clock_ms),1});
  r.step(u); r.stopped();
  u=native(clock_ms); u.last_report_bytes[1]=0x10;
  r.step(u); assert(!r.sent);
  r.resume();
  r.step(native(clock_ms-100)); r.stopped();
  r.resume();
  r.step(native(clock_ms-99),1); r.stopped();
  r.resume();
  r.step({}); r.stopped();
  r.resume();
  ++r.dropped;
  r.wheel(); r.stopped();
  r.resume();
  u=native(clock_ms); u.usb_epoch=u.stop_epoch=2;
  r.step(u); r.stopped();
  r.resume();
  r.hold(110); r.wait(5); assert(r.last.local!=State::Armed);
  r.arm();
  r.lost=true;
  r.wheel(); r.wheel();
  r.lost=false;
  r.wheel(); assert(r.last.linked());
  r.wheel(kLeft); assert(r.last.linked() && r.command && r.command->steering==1000);
  fail_send=true;
  r.wheel(); r.wheel();
  fail_send=false;
  r.resume();
  assert(peer.tx_failed()==6); // two lost brake frames, two lost driving frames, then two failed sends
  assert(r.last.local==State::Disarmed);
  r.arm();
  r.silent=true;
  for (int i=0;i<30;++i) r.wheel();
  assert(!r.last.linked());
  r.silent=false;
  r.resume();
  assert(r.last.local==State::Disarmed);
  r.arm();
  u=native(clock_ms); u.last_report_bytes[1]=0x10;
  r.step(u); r.stopped(); // Share
}
}

// Exercise the actual S3 model -> native USB lease -> packet, not only
// the slider display. The bench angle motion also enables the movement gate.
void test_gain() {
  using namespace rc::usb::proto;
  static_assert(max_permille==1000);
  for(unsigned gain=0;gain<=100;gain+=5) {
    prototype::Ffb driver;
    contracts::FfbInput i{};
    i.cap_permille=1000;
    i.settings=Tuning{}.profiles[1];
    i.settings.gain_pct=std::uint8_t(gain);
    i.imu_age_ms=0;
    i.allowed=i.wheel.valid=i.imu.valid=i.rx_valid=i.imu_age_valid=true;
    i.wheel.input_epoch=1;
    auto tick=[&](int pos,bool armed=true) {
      auto u=native(i.now_ms+=10,pos);
      u.proto_generation=generation.load();
      i.wheel.received_ms=i.now_ms;
      i.wheel.steering_permille=normalize(pos);
      auto out=driver.step(u,i,{true,1,1},armed,kCenter);
      assert(out.valid && out.stop_requested!=armed);
      Lease l{};
      mailbox.read(l);
      if(armed) assert(l.current(1) && l.valid(i.now_ms));
      else assert(!l.current(1));
      return rc::usb::proto::packet(l,pos,false);
    };
    tick(kCenter,false);
    for(int n=0;n<100;n++) assert(tick(kCenter)[0]==0x13);
    unsigned prev=0;
    for(int n=0;n<535;n++) {
      auto b=tick(n%2?37500:37516);
      assert(b[6]>=prev && b[6]<=prev+1 && b[6]<=gain*255/100);
      prev=b[6];
    }
    assert(prev==gain*255/100);
    auto b=tick(37500);
    assert(b[4]==17*(15*prev/255));
    if(gain==55) assert(b[4]==0x88 && b[6]==140);
    if(gain==60) {
      assert(b[4]==0x99 && b[6]==153);
      for(int n=0;n<30;n++) assert(tick(37500)[6]==153); // >250 ms without motion
      i.settings.gain_pct=65;
      for(int n=0;n<100;n++) assert(tick(37500)[6]<=153);
      for(int n=0;n<110;n++) b=tick(n%2?37500:37516);
      assert(b[6]==165);
      i.settings.gain_pct=60;
      assert(tick(37500)[6]==153);
    }
    assert(tick(kCenter)[0]==0x13);
    for(int n=0;n<100;n++) b=tick(n%2?29000:29016);
    assert(b[6]==prev);
    i.settings.gain_pct=0;
    assert(tick(29000)[0]==0x13);
    tick(kCenter,false);
  }
  ffb::Input i{};
  i.cap_permille=1000;
  i.x=-.5;
  i.allowed=i.input_valid=i.imu_valid=true;
  i.imu_age_ms=0;
  i.settings=kSpring;
  ffb::Model m;
  auto go=[&]() { i.now_ms+=10; return m.step(i); };
  for(int n=0;n<50;n++) go();
  assert(clip(go().command_permille,kCenter,37000)==1);
  i.settings={60,5,0,0,0,0};
  for(int n=0;n<100;n++) go();
  assert(go().command_permille==30); // 60% of 5%
  i.settings={60,0,0,0,0,0};
  assert(go().command_permille==0);
  i.settings.yaw_pct=100;
  i.yaw_rad_s=-3;
  for(int n=0;n<100;n++) go();
  assert(go().command_permille==180);
  i.imu_age_ms=30;
  assert(go().stop_requested);
  i.imu_age_ms=0;
  i.cap_permille=1001;
  assert(go().stop_requested);
}

// Fixed wheel, pure yaw. Verify the USB spring, including the zero-to-nonzero
// case that a monotonically shrinking clip could not reproduce.
void test_held_imu() {
  using namespace rc::usb::proto;
  for (int side : {-1,1}) for (bool p3 : {false,true}) for(int center : {0,5}) {
    prototype::Ffb f;
    contracts::FfbInput i{};
    i.now_ms=0xfffff900u;
    i.cap_permille=1000;
    i.settings={100,static_cast<std::uint8_t>(center),100,100,100,100};
    i.imu_age_ms=4; i.rx_age_ms=10;
    i.wheel.valid=i.imu.valid=i.rx_valid=i.imu_age_valid=true;
    i.wheel.input_epoch=1;
    auto tick=[&](int pos,bool arm=true) {
      auto u=native(i.now_ms+=10,pos);
      u.proto_generation=generation.load();
      i.wheel.received_ms=i.now_ms;
      i.wheel.steering_permille=normalize(pos);
      i.allowed=arm;
      const auto out=f.step(u,i,{true,1,1},arm,kCenter,p3);
      assert(out.valid && out.stop_requested!=arm);
      if(!arm) return 0;
      Lease lease{};
      mailbox.read(lease);
      assert(lease.current(1) && lease.valid(i.now_ms));
      if (lease.command*i.wheel.steering_permille>0)
        assert(p3 && lease.turn_ok() && !lease.wall);
      assert(!lease.command || lease.command*(pos-lease.target_raw())>0);
      assert(std::abs(lease.command)<=10*i.settings.gain_pct);
      const auto p=rc::usb::proto::packet(lease,pos,false);
      assert(p[0]==(lease.command?0x11:0x13));
      assert(std::abs(out.command_permille)==int(p[6]*1000/255));
      return -side*lease.command;
    };
    const int held=kCenter-3000*side;
    tick(kCenter,false);
    i.imu.gz_rad_s=side*3.f;
    for(int n=0;n<100;n++) assert(!tick(kCenter));
    i.imu.gz_rad_s=0;
    for(int n=1;n<=150;n++) tick(kCenter-side*n*20);
    for(int n=0;n<65;n++) tick(held);
    const int base=tick(held);
    assert(base==center*10);
    auto yaw=[&](float gz) {
      i.imu.gz_rad_s=gz*side;
      int cmd=0;
      for(int n=0;n<50;n++) {
        const int next=tick(held);
        assert(next>=(p3?-1000:0) && next<=(p3?1000:base));
        if(n) assert(std::abs(next)<=((next*cmd>0)?std::abs(cmd):0)+(p3?100:10));
        cmd=next;
      }
      return cmd;
    };
    const int high=yaw(3.f);
    assert(high==(p3?1000:base)); // P3 dynamic slew capped at gain
    const int away=yaw(-3.f); assert(away==(p3?base-1000:0));
    const int next_high=yaw(3.f); assert(p3?next_high==1000:!next_high);
    assert(yaw(0.f)==(p3?base:0));
    i.settings.gain_pct=5;
    assert(yaw(3.f)<=50);
    i.settings.gain_pct=100;
    assert(yaw(3.f)<=50);
    for(int n=0;n<200;n++) tick(held);
    const int expired=tick(held);
    // Previous gain cut to 5%, only its static contribution may remain.
    assert(expired>=0 && expired<=center*5/10);
    assert(yaw(-3.f)==expired && yaw(3.f)==expired);
    assert(!tick(kCenter));
    tick(kCenter,false);
  }
  std::puts("P3 left/right, zero center, wheel hold, gain, time wrap, expiry and USB spring OK");
}

void test_v9_formats() {
  using namespace rc::contracts;
  static_assert(kRadioVersion==6 && kWireVersion==6);
  wire::Codec codec;
  Telemetry t{};
  t.state=State::Disarmed;
  t.firmware_version=0x90001;
  t.validity=33;
  t.imu_age_ms=4;
  std::array<std::uint8_t,kMaxDecodedBytes> data{};
  for(int roll : {-901,-900,-125,0,124,900,901}) {
    t.roll_ddeg=roll;
    RadioFrame f{{RadioType::Telemetry,10,20,2,1,true},t};
    auto n=codec.encode_radio(f,Direction::CarToStation,{data.data(),data.size()});
    if(std::abs(roll)>900) { assert(!n.value); continue; }
    assert(n.value && *n.value==kRadioHeaderBytes+36+2 && data[2]==6);
    auto got=codec.decode_radio({data.data(),*n.value},Direction::CarToStation);
    assert(got.value && std::get<Telemetry>(got.value->payload).roll_ddeg==roll);
    data[2]=5;
    const auto crc=wire::crc16({data.data(),*n.value-2});
    data[*n.value-2]=std::uint8_t(crc); data[*n.value-1]=std::uint8_t(crc>>8);
    assert(codec.decode_radio({data.data(),*n.value},Direction::CarToStation).error==Reject::Version);
  }
  t.validity=0; t.imu_age_ms=65535; t.roll_ddeg=1;
  RadioFrame f{{RadioType::Telemetry,10,20,2,1,true},t};
  assert(!codec.encode_radio(f,Direction::CarToStation,{data.data(),data.size()}).value);
  std::puts("V9 radio length, roll, validity and old version rejection OK");
}

void test_wall_curve() {
  using namespace rc::usb::proto;
  using namespace rc::g29range;
  int previous=-1000;
  for (int pos=0;pos<=65535;pos++) {
    int w=wall(pos);
    assert(w>=previous && w>=-1000 && w<=1000);
    previous=w;
    if(pos<=left(full) || pos>=right(full)) assert(std::abs(w)==1000);
    if(pos>=left(onset) && pos<=right(onset)) assert(w==0);
    const Lease l{1,1,1,1,1,center,w,0,true};
    const auto pkt=rc::usb::proto::packet(l,pos,false);
    if(w) {
      assert(pkt[0]==0x11 && pkt[1]==0x0b && pkt[4]==0xff && pkt[6]>0);
      assert((pkt[2]*8+((pkt[5]>>1)&7))==(left(119)>>5));
      assert((pkt[3]*8+(pkt[5]>>5))==(right(119)>>5));
      assert(rc::usb::proto::packet(l,center,true)[0]==0x13);
      assert(rc::usb::proto::packet(l,65535-pos,true)[0]==0x13);
    } else assert(pkt[0]==0x13);
  }
  std::puts("Wall sign, packet, release and monotonicity over all 65536 positions OK");
}

static void test_fast_bank() {
  // Both polarities of the mixed roll / lateral / yaw incident. A stable
  // bank wins even when the strongest lateral component points against it.
  for (int side : {-1,1}) {
    ffb::Input x{};
    x.allowed=x.input_valid=x.imu_valid=x.boost=true;
    x.cap_permille=1000; x.settings={30,20,0,20,20,20};
    x.imu_age_ms=4; x.rx_age_ms=5; x.now_ms=150;
    ffb::Model model;
    auto tick=[&]() {
      x.now_ms+=5;
      const auto y=model.step(x);
      assert(y.valid && !y.stop_requested && std::abs(y.command_permille)<=300);
      return side*y.command_permille;
    };
    x.roll_rate_rad_s=side*2;
    for(int n=0;n<10;++n) assert(tick()==0); // Gyro alone cannot pull.
    x.roll_ddeg=side*5;
    assert(tick()==50 && model.trace().roll*side>.06);
    x.roll_rate_rad_s=-side*2; assert(tick()==0); // Do not lead a return.
    x.roll_ddeg=side*709; x.ay_m_s2=side*3.67; x.yaw_rad_s=-side*.274;
    for(int n=0;n<70;++n) assert(tick()>0);
    assert(tick()>=194 && model.trace().lateral*side<0);
    x.settings.lateral_pct=0;
    x.yaw_rad_s=0;
    for(int n=0;n<50;++n) tick();
    assert(tick()==0 && model.trace().roll==0);
    x.settings.lateral_pct=20;
    x.settings.gain_pct=0;
    assert(tick()==0);
  }
  std::puts("V9.5 opposite lateral, measured roll, gyro lead, zero controls OK");
}
void test_v91_scale() {
  using namespace rc::usb::proto;
  for (int sign:{-1,1}) {
    // SI input. Verify the four signed components independently before saturation.
    for (int effect=0;effect<4;++effect) {
      ffb::Input x{};
      x.allowed=x.input_valid=x.imu_valid=x.boost=true;
      x.imu_age_ms=4; x.rx_age_ms=8;
      x.cap_permille=1000; x.settings={30,20,0,10,25,10};
      ffb::Model model;
      double peak=0;
      for(int n=0;n<100;n++) {
        x.now_ms+=10;
        if(effect==0) x.roll_ddeg=120*sign;
        if(effect==1) x.yaw_rad_s=-.5*sign;
        if(effect==2) x.ay_m_s2=-sign;
        if(effect==3 && n==60) x.az_m_s2=2.*sign;
        auto y=model.step(x);
        const auto& tr=model.trace();
        assert(y.valid && !y.stop_requested && std::abs(y.command_permille)<=300);
        assert(std::abs(tr.dynamic-5.*tr.reference)<1e-8);
        peak=std::max(peak,tr.dynamic*sign);
      }
      assert(peak>.005);
    }
    prototype::Ffb f;
    contracts::FfbInput i{};
    i.cap_permille=1000; i.settings={30,20,0,50,50,10};
    i.imu_age_ms=4; i.rx_age_ms=10;
    i.wheel.valid=i.imu.valid=i.rx_valid=i.imu_age_valid=true;
    i.wheel.input_epoch=1;
    auto tick=[&](int pos,int roll,bool arm=true) {
      auto u=native(i.now_ms+=10,pos);
      u.proto_generation=generation.load();
      i.wheel.received_ms=i.now_ms;
      i.wheel.steering_permille=normalize(pos);
      i.allowed=arm;
      const auto out=f.step(u,i,{true,1,1},arm,kCenter,true,false,roll);
      assert(out.valid && out.stop_requested!=arm);
      if(!arm) return 0;
      Lease lease{}; mailbox.read(lease);
      assert(lease.valid(i.now_ms) && lease.current(1));
      const auto pkt=rc::usb::proto::packet(lease,pos,false);
      assert(pkt[6]<=76 && (pkt[4]&15)==f.requested_k());
      return lease.command;
    };
    tick(kCenter-100,0,false);
    for(int n=0;n<80;n++) assert(!tick(kCenter-100,sign*120));
    assert(f.drive_state(i.now_ms,true)==0 && !f.requested_k());
    for(int n=1;n<=90;n++) tick(kCenter+n*sign*20,0);
    for(int n=0;n<60;n++) tick(kCenter+sign*1800,0);
    assert(tick(kCenter+sign*1800,0)==sign*60); // unchanged 6% static return
    for(int n=0;n<35;n++) tick(kCenter-100,0);
    for(int n=0;n<80;n++) tick(kCenter-100,21*sign);
    assert(f.drive_state(i.now_ms,true)==1 && f.reference_pct()==10*sign);
    assert(f.dynamic_pct()==50 && tick(kCenter-100,21*sign)==150*sign);
    assert(f.requested_k()==14);
    for(int n=0;n<50;n++) tick(kCenter-100,120*sign);
    assert(tick(kCenter-100,120*sign)==300*sign && f.requested_k()==15);
    for(int n=0;n<390;n++) tick(kCenter-100,120*sign);
    assert(!tick(kCenter-100,120*sign) && f.drive_state(i.now_ms,true)==2);
    tick(kCenter-100,0,false);
  }
  std::puts("V9.5 P3 IMU x5, 2.1 deg bank 15%, 6% restoring, 30% cap, expiry OK");
}

static void test_startup_center() {
  using P=StartupCenter::Phase;
  namespace p=usb::proto;
  const auto step=[](StartupCenter& c,usb::UsbRuntimeSnapshot u,unsigned now,bool radio_ok=false,
                     State local_state=State::Disarmed) {
    u.proto_generation=p::generation.load();
    Status s{};
    s.now=now; s.wheel=sample(u,now); s.local=local_state;
    if(radio_ok) {
      auto& r=s.radio;
      r.session={true,42,92};
      r.link_health=r.ack_health={true,true,now-7,now-7};
      r.remote_state_valid=true;
      r.remote_state=State::Disarmed;
      r.telemetry.emplace();
      r.telemetry->validity=8;
      r.telemetry->esc_pwm_us=1500;
    }
    c.step(u,s,prototype::Ffb{}.ready(u));
    assert(!s.ffb_requested && !s.ffb_active && !s.armable);
  };
  auto tick=[&](StartupCenter& c,unsigned now,int raw,bool link=false) {
    auto u=native(now,raw);
    if(c.phase()==P::Seek) u.ffb_state=3;
    step(c,u,now,link);
  };
  auto cap=[](int raw) {
    const int d=std::abs(g29range::angle10(raw));
    return std::min(300,140+std::max(0,d-610)/4);
  };
  for(int start:{9987,9994,g29range::right(317),g29range::left(337),g29range::right(337),1,65534,g29range::left(180),g29range::right(180),kCenter-355,kCenter+355}) {
    for(bool radio:{false,true}) {
      p::revoke();
      StartupCenter c;
      const unsigned base=radio?0xfffff931u:0u;
      const auto token=p::generation.load();
      for(unsigned dt=0;dt<4000;dt+=10) {
        tick(c,base+dt,start,radio);
        assert(c.phase()==P::Wait);
      }
      p::Lease l{};
      p::mailbox.read(l);
      assert(!l.current(1));
      for(int i=0;i<200;++i) {
        const int angle=kCenter+(start-kCenter)*(200-i)/200;
        const auto ms=base+4000+i*10;
        tick(c,ms,angle,radio);
        if(c.phase()==P::Ok) break;
        assert(c.phase()==P::Seek);
        p::mailbox.read(l);
        assert(l.valid(ms) && l.current(1) && l.token==token && !l.wall && l.center==kCenter);
        assert(l.local_start==!radio && (!radio || (ms-l.rx_ms==7)));
        assert((angle-kCenter)*l.command>=0 && std::abs(l.command)<=cap(angle));
        const auto out=p::timed_packet(l,angle,i!=0,ms);
        assert(out[6]<=cap(angle)*255/1000);
        if(!i) {
          assert(out[0]==0x11 && out[1]==0x0b && out[6]==(l.launch?15:7) && out[4]==0xff);
          assert(p::timed_packet(l,kCenter,false,ms)[0]==0x13);
        }
      }
      for(unsigned i=6000;i<=6400;i+=10) tick(c,base+i,kCenter,radio);
      assert(c.phase()==P::Ok && !l.current(1));
      for(unsigned j=0;j<=8000;j+=10) tick(c,base+6410+j,start,radio);
      assert(c.phase()==P::Ok && p::generation.load()==token+1);
      auto u=native(base+15000,start);
      u.usb_epoch=u.stop_epoch=2;
      step(c,u,base+15000,radio);
      assert(c.phase()==P::Wait);
    }
  }
  for(int event=0;event<14;event++) {
    StartupCenter c;
    const auto start=g29range::right(180);
    const bool radio=event==9;
    for(unsigned t=0;t<=4000;t+=10) tick(c,t,start,radio);
    assert(c.phase()==P::Seek);
    p::Lease active{};
    p::mailbox.read(active);
    assert(active.current(1));
    auto u=native(4010,start);
    switch(event) {
      case 0: u.last_report_bytes[1]=0x10; break;
      case 1: u.last_report_bytes[0]=0x28; break;
      case 2: u.last_report_bytes[1]=0x20; break;
      case 3: u.last_report_bytes[1]=0x40; break;
      case 4: u.hid_batch.push_back({{8,0,0,0,0,0,255,0,255},12,4008,1}); break;
      case 5: u.last_report_bytes[6]=0; break;
      case 6: u.last_report_ms-=40; break;
      case 7: p::revoke(); break;
      case 8: u.state=usb::UsbHostState::Disconnected; break;
      case 9: break; // lost link
      case 10: u.last_report_bytes[8]=0; break;
      case 11: u.hid_dropped=1; break;
      case 12: u.ffb_state=4; break;
      case 13: break; // armed
    }
    step(c,u,4010,false,event==13?State::Armed:State::Disarmed);
    assert(c.phase()==P::Cancel && !active.current(1));
    tick(c,8500,start);
    assert(c.phase()==P::Cancel);
  }
  // One USB session per scenario. The generation belongs to the USB task.
  StartupCenter frozen,stable,sweep,far,slow;
  for(unsigned t=0;t<=5500;t+=10) tick(frozen,t,g29range::left(180));
  assert(frozen.phase()==P::Timeout);
  for(unsigned t=0;t<=5100;t+=10) tick(stable,t,kCenter+5);
  assert(stable.phase()==P::Ok);
  for(unsigned t=0;t<=6300;t+=10) {
    tick(sweep,t,t<4500?int(t%1000)*60:g29range::left(180));
    if(t==6290) assert(sweep.phase()==P::Wait);
  }
  assert(sweep.phase()==P::Seek);
  for(unsigned t=6310;t<6630;t+=10) tick(sweep,t,kCenter+100-int((t-6310)/2));
  assert(sweep.phase()==P::Seek); // coasting across centre
  for(unsigned t=6630;t<=7000;t+=10) tick(sweep,t,kCenter+10);
  assert(sweep.phase()==P::Ok);
  for(unsigned t=0;t<=18000;t+=10) tick(slow,t,g29range::right(180)-std::max(0,int(t)-4000)/10);
  assert(slow.phase()==P::Timeout);
  for(unsigned t=0;t<16000;t+=10) tick(far,t,65535);
  assert(far.phase()==P::Wait);
  tick(far,16000,65535);
  assert(far.phase()==P::Timeout);
  assert(!std::strcmp(far.reason(),"RANGE"));
  assert(!std::strcmp(frozen.reason(),"STUCK"));
  assert(!std::strcmp(slow.reason(),"LIMIT"));
  // Replay the observed initialization up to the static plateau. During
  // the remainder of the run the input is a synthetic return trajectory.
  for(bool right:{false,true}) {
    StartupCenter c;
    p::revoke();
    const int rail=right?65535:0;
    const int plateau=right?g29range::right(317):9994;
    for(unsigned t=0;t<5600;t+=10) {
      const int raw=t<2800?rail:t<3800?(right?g29range::right(323):9603):plateau;
      tick(c,t,raw,true);
      assert(c.phase()==P::Wait && !c.command());
    }
    tick(c,5600,plateau,true);
    assert(c.phase()==P::Seek && !std::strcmp(c.reason(),"START"));
    assert(c.command()==(right?60:-60));
    p::Lease l{};
    p::mailbox.read(l);
    assert(l.current(1) && l.valid(5600) && !l.wall && l.center==kCenter);
    assert(p::timed_packet(l,plateau,false,5600)[6]==15);
    for(int i=1;i<=950;++i) {
      const int raw=kCenter+(plateau-kCenter)*(950-i)/950;
      tick(c,5600+i*10,raw,true);
      assert(std::abs(c.command())<=cap(raw) && c.command()*(raw-kCenter)>=0);
      assert(c.phase()==P::Seek);
    }
    for(unsigned i=15110;i<=15440;i+=10) tick(c,i,kCenter,true);
    assert(c.phase()==P::Ok && !c.command() && !l.current(1));
  }
  // The two captured starts both moved by ~1 degree, only to stop
  // immediately after 0.5 degrees. Interpolate the actual 5-ms input
  // between USB-UART snapshots. Continue on a synthetic trajectory or
  // leave the shaft blocked. Never assert a physical torque from these.
  for(bool second:{false,true}) for(bool radio:{false,true})
      for(bool blocked:{false,true}) for(bool mirror:{false,true}) {
    p::revoke();
    StartupCenter c;
    const int origin=second?9998:10033;
    const int observed[]={origin,origin,second?10007:10041,second?10029:10067,
                          second?10056:10108,second?10063:10108,second?10065:10108,
                          second?10066:10108,second?10067:10108,second?10067:10108,
                          second?10068:10108};
    const int times[]={0,second?205:202,second?407:411,second?450:456,
        second?653:653,second?851:854,second?1053:1060,second?1254:1264,
        second?1457:1468,second?1661:1650,second?1859:1850};
    auto pos=[&](int raw) {return mirror?2*kCenter-raw:raw;};
    for(unsigned now=0;now<4000;now+=5) tick(c,now,pos(origin),radio);
    for(int t=0;t<=1000;t+=5) {
      int i=0;
      while(t>times[i+1]) ++i;
      int raw=observed[i]+(observed[i+1]-observed[i])*(t-times[i])/(times[i+1]-times[i]);
      tick(c,4000+t,pos(raw),radio);
      p::Lease l{}; p::mailbox.read(l);
      assert(l.current(1) && l.valid(4000+t) && l.launch && c.phase()==P::Seek);
      assert(c.command()*(mirror?1:-1)==std::min(300,60+t/4));
      assert(p::timed_packet(l,pos(raw),true,4000+t)[6]==std::abs(c.command())*255/1000);
      if(t==1000) {
        assert(p::timed_packet(l,pos(raw),true,5000)[6]==76);
        // Newer HID data cannot carry the full command inside the taper.
        for(int deg=125;deg>=0;--deg) {
          int x=mirror?g29range::right(deg):g29range::left(deg);
          auto packet=p::timed_packet(l,x,true,5000);
          assert(packet[6]<=cap(x)*255/1000);
          if(deg<60) assert(packet[0]==0x13);
        }
      }
    }
    const int stalled=pos(second?10065:10108);
    if(blocked) {
      for(unsigned now=5005;now<6650;now+=5) tick(c,now,stalled,radio);
      assert(c.phase()==P::Timeout && !std::strcmp(c.reason(),"STUCK") && !c.command());
      p::Lease l{};p::mailbox.read(l);assert(!l.current(1));
    } else {
      int previous=300;
      for(int n=1;n<=1400;++n) {
        const int raw=kCenter+(stalled-kCenter)*(1400-n)/1400;
        tick(c,5000+n*5,raw,radio);
        assert(c.phase()==P::Seek && std::abs(c.command())<=cap(raw));
        const int d=std::abs(g29range::angle10(raw));
        if(d>580 && d<1270) assert(std::abs(previous-std::abs(c.command()))<=3);
        previous=std::abs(c.command());
      }
      for(unsigned now=12005;now<=12350;now+=5) tick(c,now,kCenter,radio);
      assert(c.phase()==P::Ok && !c.command());
    }
  }
  std::puts("V9.7 captured first degree, mirrored/linked/local, 30% ramp, USB taper, continued travel and STUCK OK");
  StartupCenter late;
  for(unsigned t=0;t<13000;t+=10) tick(late,t,0);
  for(unsigned t=13000;t<=14800;t+=10) tick(late,t,9994);
  assert(late.phase()==P::Seek);
  tick(late,14810,65535);
  assert(late.phase()==P::Cancel && !std::strcmp(late.reason(),"AWAY"));
  std::puts("V9.4 G29: raw 0 -> 9603 -> 9994, -317.4 degrees, SEEK and mirrored return OK");
  // Last trace: raw 9987 to 9995 is 8 counts, not a successful start.
  // Simulate a wheel requiring 21% to overcome initial friction. Verify
  // distance taper remains active and cannot restart near centre.
  for(bool right:{false,true}) for(bool radio:{false,true}) {
    StartupCenter c;
    p::revoke();
    const int origin=right?g29range::right(337):9987;
    const int dir=right?1:-1;
    for(unsigned t=0;t<4000;t+=10) tick(c,t,origin,radio);
    unsigned last=0;
    for(unsigned dt=0;dt<=650;dt+=10) {
      const auto now=4000+dt;
      tick(c,now,origin-dir*int(dt/80),radio);
      p::Lease l{};
      p::mailbox.read(l);
      assert(c.phase()==P::Seek && l.launch && l.current(1) && l.valid(now));
      assert(l.local_start==!radio && c.command()*dir==60+int(dt)/4);
      const auto packet=p::timed_packet(l,origin,dt!=0,now);
      assert(packet[6]>=last && packet[6]<=76);
      last=packet[6];
      if(!(dt%20)) p::note_spring_ack(last);
      // The final USB check independently prevents high launch at small angles.
      assert(p::timed_packet(l,kCenter+dir*3500,false,now)[0]==0x13);
      assert(p::timed_packet(l,kCenter-dir*25000,false,now)[0]==0x13);
    }
    assert(last>53);
    for(int i=1;i<=360;++i) {
      const int raw=kCenter+(origin-kCenter)*(360-i)/360;
      tick(c,4650+10*i,raw,radio);
      p::Lease l{};
      p::mailbox.read(l);
      assert(std::abs(l.command)<=cap(raw) && std::abs(c.command())<=cap(raw));
      if(std::abs(g29range::angle10(raw))<=610) assert(!l.launch);
      assert(l.command*(raw-kCenter)>=0 && l.center==kCenter && !l.wall);
    }
    for(unsigned t=8260;t<=8600;t+=10) tick(c,t,kCenter,radio);
    assert(c.phase()==P::Ok && c.acknowledged()==33 && c.peak_clip()>53);
  }
  for(int mode=0;mode<4;++mode) {
    StartupCenter c;
    for(unsigned t=0;t<4000;t+=10) tick(c,t,9987);
    for(unsigned t=4000;t<5500;t+=10) {
      tick(c,t,t<4500?9987:9995);
      assert(c.phase()==P::Seek && c.command()<0 && c.command()>=-300);
      if(t>=4960) assert(c.command()==-300);
    }
    p::Lease l{};
    p::mailbox.read(l);
    assert(l.launch && l.valid(5490) && l.command==-300 && l.current(1));
    assert(p::timed_packet(l,9995,true,5490)[6]==76);
    auto u=native(5500,9995);
    if(mode==1) u.last_report_bytes[1]=0x10;
    if(mode==2) u=native(5500,9800);
    if(mode==3) u.last_report_ms-=40;
    step(c,u,5500);
    assert(!l.current(1) && !c.command() && !c.acknowledged());
    const char* cause=mode==0?"STUCK":mode==1?"INPUT":mode==2?"AWAY":"USB";
    assert(!std::strcmp(c.reason(),cause));
    for(unsigned t=5510;t<=8000;t+=10) tick(c,t,9995);
    assert(!c.busy() && !c.command());
  }
  std::puts("V9.4 G29: 8 counts at rest, launch ramp, direction, peak, USB confirmation, abort and no retry OK");
  p::Lease local_only{p::generation.load(),1,5000,0,4989,kCenter,140,15,false,true};
  assert(local_only.valid(5000));
  local_only.command=141; assert(!local_only.valid(5000));
  local_only.command=-140; local_only.center++; assert(!local_only.valid(5000));
  local_only.center=kCenter; local_only.wall=true; assert(!local_only.valid(5000));
  local_only.wall=false; local_only.local_start=false; assert(!local_only.valid(5000));
  local_only.local_start=true; local_only.launch=true;
  local_only.command=-300; assert(local_only.valid(5000));
  local_only.command=-301; assert(!local_only.valid(5000));
  local_only.command=300; assert(local_only.valid(5000));
  local_only.command=301; assert(!local_only.valid(5000));
  local_only.command=300; local_only.center++; assert(!local_only.valid(5000));
  local_only.center=kCenter; local_only.wall=true; assert(!local_only.valid(5000));
  std::puts("V9.4 bootstrap G29: +/-180, +/-5, settle, cancellation, timeout, link, rollover, single shot OK");
}

static void test_slow_finish() {
  using P=StartupCenter::Phase;
  namespace p=usb::proto;
  // V9.7 sample times relative to first SEEK (ms) and raw G29 position.
  // Interpolation supplies inputs, not predicted motor motion.
  struct Point { int ms,raw; };
  constexpr Point samples[]={
    {0,10069},{203,10069},{406,10081},{450,10106},{657,10790},{862,11870},
    {1069,13017},{1263,14031},{1463,15212},{1664,16971},{1873,18181},{2079,19333},
    {2286,20694},{2481,22121},{2683,23304},{2891,24508},{3088,25788},{3292,26847},
    {3501,27716},{3705,28507},{3912,28871},{4111,29044},{4313,29110},{4515,29179},
    {4716,29385},{4928,29535},{5126,29623},{5325,29689},{5523,29752},{5724,29779},
    {5926,29799},{6129,29804},{6329,29809},{6531,29820},{6730,29846},{6933,29945},
    {7137,30114},{7339,30315},{7546,30373},{7745,30380},{7948,30381},{8154,30381},
    {8357,30381},{8558,30382}
  };
  auto tick=[](StartupCenter& c,unsigned now,int raw,bool link,bool stop=false) {
    auto u=native(now,raw);
    if(stop) u.last_report_bytes[0]=0x28;
    u.proto_generation=p::generation.load();
    if(c.phase()==P::Seek) u.ffb_state=3;
    Status s{}; s.now=now; s.wheel=sample(u,now);
    if(link) {
      auto& r=s.radio; r.session={true,42,92};
      r.link_health=r.ack_health={true,true,now-7,now-7};
      r.remote_state_valid=true; r.remote_state=State::Disarmed;
      r.telemetry.emplace(); r.telemetry->validity=8; r.telemetry->esc_pwm_us=1500;
    }
    c.step(u,s,now==u.last_report_ms);
  };
  for(int side:{-1,1}) for(bool radio:{false,true}) for(int run:{0,1,2}) {
    p::revoke();
    StartupCenter c;
    auto pos=[&](int raw) { return kCenter+side*(kCenter-raw); };
    const unsigned origin=0xfffff301u;
    for(int t=0;t<4000;t+=5) tick(c,origin+t,pos(samples[0].raw),radio);
    unsigned index=0, boosted=0, peak=0, shifted=0;
    int first=-1;
    for(int t=0;t<=8180;t+=5) {
      while(samples[index+1].ms<t) ++index;
      const auto a=samples[index], b=samples[index+1];
      const int raw=pos(a.raw+(b.raw-a.raw)*(t-a.ms)/(b.ms-a.ms));
      unsigned now=origin+4000+t;
      tick(c,now,raw,radio);
      assert(c.phase()==P::Seek);
      p::Lease l{}; p::mailbox.read(l);
      assert(l.current(1) && l.valid(now) && l.local_start==!radio);
      assert(l.center==kCenter && !l.wall && l.command*side>=0);
      if(!l.finish_ms) continue;
      assert(!l.launch && l.finish_ok() && c.speed10()<180);
      const auto pkt=p::timed_packet(l,raw,false,now);
      assert(pkt[0]==0x11 && pkt[1]==0x0b && pkt[4]==0xff && pkt[6]<=56);
      const int center=((int(pkt[2])<<3)|((pkt[5]>>1)&7))<<5;
      assert(std::abs(center-(kCenter+c.bias_raw()))<32);
      assert(pkt[3]==pkt[2] && c.bias_raw()*side<=0);
      assert(std::abs(c.bias_raw())<=720);
      if(pkt[6]>35) {++boosted; if(first==-1) first=t;}
      peak=std::max(peak,unsigned(pkt[6]));
      if(c.bias_raw()) ++shifted;
      for(int crossed:{kCenter,kCenter+side*40,kCenter-side*800,kCenter+side*5500})
        assert(p::timed_packet(l,crossed,true,now)[0]==0x13);
      assert(p::timed_packet(l,raw,true,now+40)[0]==0x13);
      assert(p::timed_packet(l,kCenter+side*156,true,now)[6]<=21);
    }
    assert(boosted && shifted && peak==56 && first>0 && first<7450);
    if(side<0 && !run && !radio)
      std::printf("V9.8 replay: first clip above 35 at %d ms in slow sector, peak %u/255, samples %u, shifted %u\n",first,peak,boosted,shifted);
    // Continue with a synthetic jam, an explicit stop or a smooth return.
    for(int n=1;n<=400;++n) {
      const int raw=pos(run!=2?30382:kCenter-(kCenter-30382)*std::max(0,240-n)/240);
      tick(c,origin+12180+n*5,raw,radio,run==1 && n==1);
      if(run==2 && n>=16) assert(!c.bias_raw());
    }
    assert(!c.command() && !c.bias_raw());
    assert(c.phase()==(run==2?P::Ok:run==1?P::Cancel:P::Timeout));
    assert(!std::strcmp(c.reason(),run==2?"DONE":run==1?"INPUT":"STUCK"));
    p::Lease l{}; p::mailbox.read(l); assert(!l.current(1));
  }
  for(int delta : {-2625,-436,436,2625}) {
    p::revoke();
    StartupCenter c;
    for(unsigned t=0;t<=4800;t+=5) tick(c,t,kCenter+delta,false);
    assert(c.phase()==P::Seek && c.bias_raw()*delta<0);
    p::Lease l{}; p::mailbox.read(l);
    assert(l.finish_ok() && l.valid(4800));
    // Bound the USB target even if the latest snapshot differs.
    for(int raw=0; raw<=65535; ++raw) {
      const auto pkt=p::timed_packet(l,raw,true,4800);
      const int d=g29range::angle10(raw);
      if(d*delta<=0 || std::abs(d)<=15 || std::abs(d)>600) assert(pkt[0]==0x13);
      if(pkt[0]!=0x13) {
        const int center=((int(pkt[2])<<3)|((pkt[5]>>1)&7))<<5;
        assert(pkt[6]<=56 && std::abs(center-kCenter)<=751);
        assert((raw-center)*l.command>0);
        if(std::abs(d)<=20 && !l.takeup_pct) assert(std::abs(center-kCenter)<32);
      }
    }
    for(int kind=0;kind<6;++kind) {
      auto bad=l;
      if(kind==0) bad.launch=true;
      if(kind==1) bad.wall=true;
      if(kind==2) ++bad.center;
      if(kind==3) bad.command=221;
      if(kind==4) bad.finish_ms=701;
      if(kind==5) bad.extra_k=14;
      assert(!bad.valid(4800) && p::packet(bad,kCenter+delta,true)[0]==0x13);
    }
    for(unsigned t=4805;t<5100;t+=5) tick(c,t,kCenter+delta,false);
    tick(c,5100,kCenter+delta,false);
    assert(c.phase()==P::Timeout);
  }
  std::puts("V9.8 slow approach replay, both sides, crossing, idle, radio, rollover, STUCK OK");
}

static void test_final_degrees() {
  using P=StartupCenter::Phase;
  namespace p=usb::proto;
  // V9.8 SEEK timestamps (ms) and raw G29 reports, ending at -4.4 degrees.
  // Replay inputs only. Jam, cancellation and free return are separate cases.
  struct Point { int ms, raw; };
  constexpr Point samples[]={
    {0,10089},{102,10089},{202,10089},{303,10090},{411,10096},{468,10125},{577,10378},
    {681,10905},{779,11332},{889,12072},{997,12480},{1096,13429},{1204,14369},{1301,14780},
    {1409,15601},{1511,16161},{1617,16855},{1717,17793},{1820,18245},{1926,19008},{2027,19848},
    {2132,20247},{2233,21111},{2335,21735},{2441,22221},{2542,23121},{2647,23647},{2754,24294},
    {2853,25000},{2957,25419},{3056,26133},{3166,26623},{3269,27148},{3374,27633},{3472,28059},
    {3576,28417},{3681,28682},{3784,28847},{3883,28960},{3986,29051},{4085,29104},{4166,29138},
    {4264,29223},{4278,29244},{4375,29436},{4476,29572},{4577,29671},{4679,29747},{4785,29806},
    {4867,29831},{4967,29894},{5003,29950},{5108,30133},{5209,30283},{5313,30394},{5416,30425},
    {5480,30444},{5588,30515},{5607,30551},{5714,30681},{5814,30752},{5917,30806},{5961,30838},
    {5987,30866},{6094,31004},{6199,31113},{6299,31182},{6383,31228},{6469,31284},{6573,31345},
    {6601,31361},{6703,31420},{6730,31440},{6835,31531},{6941,31616},{7042,31678},{7136,31726},
    {7234,31765},{7339,31890},{7436,31969},{7538,31968},{7578,31968},{7678,31968},{7777,32008},
    {7867,32106},{7967,32139},{8066,32139},{8090,32139},{8190,32140},{8292,32176},{8373,32260},
    {8478,32261},{8512,32261},{8612,32261},{8715,32275},{8824,32347},{8926,32378},{9034,32420},
    {9140,32468},{9240,32509},{9340,32562},{9444,32592},{9550,32605},{9651,32628},{9757,32648},
    {9858,32668},{9957,32669},{10058,32677},{10160,32681},{10260,32681},{10361,32681},{10465,32681},
    {10567,32681},{10666,32681},{10767,32681},{10872,32681},{10973,32681},{11072,32681},{11172,32681}
  };
  auto tick=[](StartupCenter& c,unsigned now,int raw,bool link,bool stop=false) {
    auto u=native(now,raw);
    if(stop) u.last_report_bytes[0]=0x28;
    u.proto_generation=p::generation.load();
    if(c.phase()==P::Seek) u.ffb_state=3;
    Status s{}; s.now=now; s.wheel=sample(u,now);
    if(link) {
      auto& r=s.radio; r.session={true,42,92};
      r.link_health=r.ack_health={true,true,now-7,now-7};
      r.remote_state_valid=true; r.remote_state=State::Disarmed;
      r.telemetry.emplace(); r.telemetry->validity=8; r.telemetry->esc_pwm_us=1500;
    }
    c.step(u,s,now==u.last_report_ms);
  };
  assert(p::finish_cap(44,700)==132 && p::finish_bias(44,700)==288);
  for(unsigned pct=1;pct<=100;++pct) {
    for(int d:{0,15,80,440,620}) {
      assert(p::finish_cap(d,700,pct)==p::finish_cap(d,700));
      assert(p::finish_bias(d,700,pct)==p::finish_bias(d,700));
    }
    assert(p::finish_cap(44,700,pct)>=p::finish_cap(44,700,pct-1));
    assert(p::finish_bias(44,700,pct)>=p::finish_bias(44,700,pct-1));
  }
  for(int side:{-1,1}) for(bool radio:{false,true}) for(int run:{0,1,2}) {
    p::revoke();
    StartupCenter c;
    auto pos=[&](int raw) { return kCenter+side*(kCenter-raw); };
    const unsigned origin=0xfffff301u;
    for(int t=0;t<4000;t+=5) tick(c,origin+t,pos(samples[0].raw),radio);
    unsigned index=0;
    int first=-1;
    for(int t=0;t<=10825;t+=5) {
      while(samples[index+1].ms<t) ++index;
      const auto a=samples[index], b=samples[index+1];
      const int raw=pos(a.raw+(b.raw-a.raw)*(t-a.ms)/(b.ms-a.ms));
      unsigned now=origin+4000+t;
      tick(c,now,raw,radio);
      assert(c.phase()==P::Seek);
      p::Lease l{}; p::mailbox.read(l);
      assert(l.current(1) && l.valid(now) && l.local_start==!radio);
      if(!l.takeup_pct) continue;
      if(first<0) first=t;
      assert(l.finish_ok() && !l.launch && !l.wall && c.speed10()<=35);
      assert(l.center==kCenter && l.command*side>=0 && c.bias_raw()*side<=0);
      assert(std::abs(c.bias_raw())<=720);
      const auto pkt=p::timed_packet(l,raw,false,now);
      assert(pkt[0]==0x11 && pkt[1]==0x0b && pkt[4]==0xff && pkt[6]<=56);
      for(int crossed:{kCenter,kCenter+side*40,kCenter-side*326})
        assert(p::timed_packet(l,crossed,true,now)[0]==0x13);
      assert(p::timed_packet(l,raw,true,now+40)[0]==0x13);
    }
    p::Lease l{}; p::mailbox.read(l);
    assert(first>0 && l.takeup_pct==100);
    assert(std::abs(c.command())==164 && std::abs(c.bias_raw())==720);
    const int raw_end=pos(32681);
    const auto pkt=p::timed_packet(l,raw_end,false,origin+14825);
    assert(pkt[6]==41);
    if(side<0 && !run && !radio)
      std::printf("V9.9 replay: assistance at %d ms, command %d, bias %d, clip %u/255\n",first,c.command(),c.bias_raw(),unsigned(pkt[6]));
    l.takeup_pct=101;
    assert(!l.valid(origin+14825) && p::packet(l,raw_end,true)[0]==0x13);
    l.takeup_pct=100; l.finish_ms=699;
    assert(!l.valid(origin+14825) && p::packet(l,raw_end,true)[0]==0x13);
    for(int n=1;n<=220;++n) {
      const int raw=run!=2?raw_end:kCenter+(raw_end-kCenter)*std::max(0,40-n)/40;
      tick(c,origin+14825+n*5,raw,radio,run==1 && n==1);
      if(run==2 && n>=10) {
        p::mailbox.read(l);
        assert(!l.takeup_pct);
        if(n>=16) assert(!c.bias_raw());
      }
    }
    assert(!c.command() && !c.bias_raw());
    assert(c.phase()==(run==2?P::Ok:run==1?P::Cancel:P::Timeout));
    assert(!std::strcmp(c.reason(),run==2?"DONE":run==1?"INPUT":"STUCK"));
    p::mailbox.read(l); assert(!l.current(1));
  }
}

static void test_still_finish_v10() {
  using P=StartupCenter::Phase;
  namespace p=usb::proto;
  // V9.9 G29 trace, milliseconds from SEEK. Only the positions are replayed.
  // Continued travel and the final settle are synthetic, not a G29 measurement.
  struct Point { int ms,raw; };
  constexpr Point samples[]={
    {0,10082},{101,10082},{202,10082},{305,10084},{407,10090},{460,10116},{560,10314},
    {661,10818},{768,11288},{872,11907},{974,12299},{1075,13224},{1179,14101},{1285,14449},
    {1389,15334},{1494,15908},{1599,16353},{1698,17463},{1797,18078},{1904,18547},{2006,19543},
    {2110,20058},{2210,20714},{2317,21928},{2416,22647},{2519,23072},{2632,23811},{2731,24273},
    {2831,25039},{2935,25674},{3036,26180},{3134,26740},{3240,27170},{3340,27709},{3445,28171},
    {3551,28529},{3654,28777},{3753,28932},{3859,29064},{3964,29140},{4064,29224},{4171,29370},
    {4271,29500},{4375,29598},{4483,29680},{4579,29747},{4684,29801},{4740,29820},{4847,29883},
    {4868,29913},{4972,30088},{5076,30229},{5175,30356},{5281,30411},{5374,30418},{5477,30460},
    {5525,30514},{5626,30658},{5727,30741},{5825,30802},{5929,30897},{6026,31031},{6135,31135},
    {6242,31208},{6337,31264},{6370,31280},{6474,31352},{6501,31384},{6606,31475},{6703,31552},
    {6807,31631},{6909,31694},{6922,31701},{7026,31756},{7107,31859},{7211,31956},{7310,31957},
    {7351,31957},{7453,31957},{7562,31997},{7637,32086},{7740,32112},{7818,32112},{7917,32112},
    {8018,32133},{8119,32244},{8224,32252},{8244,32252},{8346,32252},{8452,32270},{8556,32346},
    {8660,32377},{8769,32433},{8865,32468},{8963,32518},{9063,32552},{9167,32595},{9265,32610},
    {9367,32642},{9465,32645},{9567,32653},{9668,32668},{9767,32677},{9869,32681},{9975,32683},
    {10080,32697},{10182,32697},{10281,32697},{10384,32697},{10488,32705},{10596,32713},{10703,32729},
    {10799,32741},{10901,32741},{11002,32741},{11100,32741},{11203,32741},{11305,32757},{11404,32776},
    {11505,32776},{11608,32776},{11713,32776},{11817,32776},{11918,32777},{12018,32808},{12118,32813},
    {12220,32813},{12324,32813},{12420,32813},{12522,32814},{12627,32817},{12726,32818},{12828,32818},
    {12928,32818},{13030,32818}
  };
  auto tick=[](StartupCenter& c,unsigned now,int raw,bool link,bool stop=false) {
    auto u=native(now,raw);
    if(stop) u.last_report_bytes[0]=0x28;
    u.proto_generation=p::generation.load();
    if(c.phase()==P::Seek) u.ffb_state=3;
    Status s{}; s.now=now; s.wheel=sample(u,now);
    if(link) {
      auto& r=s.radio; r.session={true,42,92};
      r.link_health=r.ack_health={true,true,now-7,now-7};
      r.remote_state_valid=true; r.remote_state=State::Disarmed;
      r.telemetry.emplace(); r.telemetry->validity=8; r.telemetry->esc_pwm_us=1500;
    }
    c.step(u,s,now==u.last_report_ms);
  };
  for(int side:{-1,1}) for(bool radio:{false,true}) for(int run:{0,1,2}) {
    p::revoke();
    StartupCenter c;
    auto pos=[&](int raw) { return kCenter+side*(kCenter-raw); };
    const unsigned origin=0xfffff301u;
    for(int t=0;t<4000;t+=5) tick(c,origin+t,pos(samples[0].raw),radio);
    unsigned index=0;
    int first=-1;
    constexpr int end=12830;
    for(int t=0;t<=end;t+=5) {
      while(samples[index+1].ms<t) ++index;
      const auto a=samples[index], b=samples[index+1];
      const int raw=pos(a.raw+(b.raw-a.raw)*(t-a.ms)/(b.ms-a.ms));
      unsigned now=origin+4000+t;
      tick(c,now,raw,radio);
      assert(c.phase()==P::Seek);
      p::Lease l{}; p::mailbox.read(l);
      assert(l.current(1) && l.valid(now) && l.local_start==!radio);
      if(std::abs(g29range::angle10(raw))>=30 || !l.takeup_pct) continue;
      assert(l.finish_ok() && !l.launch && !l.wall && c.speed10()<=35);
      assert(l.center==kCenter && l.command*side>=0 && c.bias_raw()*side<=0);
      assert(std::abs(c.bias_raw())<=720 && std::abs(l.command)<=164);
      if(std::abs(l.command)>134 && std::abs(c.bias_raw())>460 && first<0) first=t;
      const auto pkt=p::timed_packet(l,raw,false,now);
      assert(pkt[0]==0x11 && pkt[1]==0x0b && pkt[4]==0xff && pkt[6]<=41);
      for(int crossed:{kCenter,kCenter+side*110,kCenter-side*189})
        assert(p::timed_packet(l,crossed,true,now)[0]==0x13);
      assert(p::timed_packet(l,raw,true,now+40)[0]==0x13);
    }
    const auto now=origin+4000+end;
    p::Lease l{}; p::mailbox.read(l);
    assert(first>0 && l.takeup_pct==100);
    assert(c.command()==164*side && c.bias_raw()==-720*side);
    const int raw_end=pos(32818);
    const auto packet=p::timed_packet(l,raw_end,false,now);
    assert(packet[6]==41);
    if(side<0 && !run && !radio)
      std::printf("V10 replay: -2.6 deg, >13.4%% at %d ms, command %d, bias %d, clip %u/255\n",first,c.command(),c.bias_raw(),unsigned(packet[6]));
    // Hold the jam, press STOP, or release toward centre with a 200 ms return.
    for(int n=1;n<=220;++n) {
      const int raw=run!=2?raw_end:kCenter+(raw_end-kCenter)*std::max(0,40-n)/40;
      tick(c,now+n*5,raw,radio,run==1 && n==1);
      const int d=std::abs(g29range::angle10(raw));
      if(d<=15) assert(!c.command() && !c.bias_raw());
      if(run==2 && n<=90) assert(c.phase()==P::Seek);
    }
    assert(!c.command() && !c.bias_raw());
    assert(c.phase()==(run==2?P::Ok:run==1?P::Cancel:P::Timeout));
    assert(!std::strcmp(c.reason(),run==2?"DONE":run==1?"INPUT":"STUCK"));
    p::mailbox.read(l); assert(!l.current(1));
  }
  for(int d=16;d<=29;++d) for(int side:{-1,1}) {
    const int span=side<0?kCenter-g29range::left90:g29range::right90-kCenter;
    const int raw=kCenter+side*((span*d+899)/900);
    assert(g29range::angle10(raw)==d*side);
    p::revoke();
    StartupCenter c;
    int prev=0;
    for(unsigned t=0;t<5100;t+=5) {
      tick(c,t,raw,false);
      if(t<4000) continue;
      p::Lease l{}; p::mailbox.read(l);
      assert(c.phase()==P::Seek && l.valid(t));
      const unsigned expected=std::min(100u,(std::max(4200u,t)-4200u)/5);
      assert(l.takeup_pct==expected);
      const int bias=std::abs(c.bias_raw());
      assert(bias>=prev && bias<=720 && !l.wall && !l.launch);
      prev=bias;
      if(t>=4850) assert(c.command()==164*side && bias==720);
    }
    tick(c,5100,raw,false);
    assert(c.phase()==P::Timeout && !std::strcmp(c.reason(),"STUCK"));
  }
  std::puts("V10 1.6 to 2.9 deg, both directions, jam, stop, USB crossing, settle OK");
}

static void test_idle_center() {
  namespace p=usb::proto;
  using P=StartupCenter::Phase;
  for(int rail : {0,65535}) {
    p::revoke();
    StartupCenter first;
    IdleCenter hold;
    unsigned now=0xfffff450u;
    auto tick=[&](int raw,bool save=false,bool square=false,unsigned usb_state=0) {
      auto u=native(now+=5,raw);
      if(square) u.last_report_bytes[0]=0x28;
      u.proto_generation=p::generation.load(); u.ffb_state=usb_state;
      Status s{}; s.now=now; s.wheel=sample(u,now);
      first.step(u,s,true);
      hold.step(u,s,first,true,save);
      assert(!s.ffb_requested && !s.ffb_active && !s.armable);
      assert(!(hold.owns() && first.busy()));
    };
    for(int i=0;i<500;++i) tick(12000+70*i);
    for(int i=0;i<360;++i) { tick(rail);assert(first.phase()==P::Wait); }
    tick(rail);
    assert(first.phase()==P::Seek && first.command()*(rail-kCenter)>0);
    for(int i=1;i<=360;++i) tick(rail+(kCenter-rail)*i/360);
    for(int i=0;i<60;++i) tick(kCenter);
    assert(first.phase()==P::Ok && !hold.owns());
    // Simulate STOP on release of the initial spring and its second generation.
    p::revoke(); tick(kCenter,false,false,1);
    tick(kCenter);assert(hold.owns() && !hold.command());
    for(int i=0;i<=65535;++i) {
      const int raw=rail?65535-i:i;
      tick(raw);
      p::Lease l{}; p::mailbox.read(l);
      assert(l.current(1) && l.valid(now) && l.local_start && !l.launch && !l.wall);
      assert(l.center==kCenter && l.command==hold.command() && std::abs(l.command)<=140);
      assert(l.command*(raw-kCenter)>=0 && l.extra_k==15);
      const auto pkt=p::timed_packet(l,raw,false,now);
      assert(pkt[6]<=35 && (!l.command || pkt[6]>0));
      if(std::abs(raw-kCenter)>400) assert(l.command && pkt[0]==0x11);
      if(std::abs(raw-kCenter)<38) assert(!l.command && pkt[0]==0x13);
      assert(p::timed_packet(l,raw,false,now+40)[0]==0x13);
    }
    tick(kCenter,true); assert(!hold.owns());
    tick(kCenter); tick(rail); assert(hold.owns() && hold.command());
    tick(rail,false,true); assert(!hold.owns() && !hold.command());
    for(int i=0;i<2000;++i) tick(rail);
    assert(!hold.owns());
  }
  std::puts("V9.6 full sweep to both rails, all 65536 positions, idle >5 min, NVS, square, wrap OK");
}

#include "turn_test.inc"
int main() {
  test_turns();
  test_startup_center();
  test_slow_finish();
  test_final_degrees();
  test_still_finish_v10();
  test_idle_center();
  test_v91_scale();
  test_fast_bank();
  test_wall_curve();
  test_v9_formats();
  test_held_imu();
  test_gain();
  test_hid();
  test_menu();
  radio::LocalPairing cfg{};
  cfg.peer=remote; cfg.channel=6; cfg.pmk.fill(1); cfg.lmk.fill(2);
  cfg.isolated=cfg.outputs_safe=cfg.operator_attested=cfg.entropy_verified=true;
  auto* peer=radio::EspNowBackend::start_local(cfg);
  assert(peer && peer->encrypted_peer_ready());
  test_filter(*peer);
  test_session(*peer);
  test_startup_drive(*peer);
  std::puts("G29 HID, steering, pedals, brake priority, CYD, ESP-NOW mock, V6 ARM, STOP, reconnect OK");
}
