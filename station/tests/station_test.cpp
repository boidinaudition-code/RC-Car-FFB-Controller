#include "steering.hpp"
#include "proto_ffb.hpp"
#include "tuning_store.hpp"
#include "radio/esp_now_backend.hpp"
#include <cassert>
#include <cstdio>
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
  assert(normalize(0)==1000 && normalize(26483)==1000);
  assert(normalize(65535)==-1000 && normalize(39899)==-1000);
  for (int i=1;i<=65535;++i) assert(normalize(i)<=normalize(i-1));
  for (int i=32607;i<=33407;++i) assert(normalize(i)==0);
  assert(normalize(29545)==500 && normalize(36653)==-500);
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

// Session v5 des deux côtés et vrai backend station, pilote Wi-Fi simulé.
struct Rig {
  explicit Rig(radio::EspNowBackend& peer) : bridge(peer) {
    t.state=State::Disarmed;
    t.firmware_version=0x70000;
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

  void step(usb::UsbRuntimeSnapshot u,unsigned delay=0) {
    auto now=static_cast<std::uint32_t>(clock_ms);
    clock_ms+=delay;
    car.tick(now);
    if (!car.observation(now).session.valid) {
      t.state=State::Disarmed;
      car.set_local_telemetry(t);
    }
    u.hid_dropped=dropped;
    last=bridge.step(u,now);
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
  pedals(0,255,true); assert(!r.sent);
  pedals(0,255);
  assert(r.command && r.command->brake==1000 && !r.command->accelerator);
  pedals(0,255); pedals(0,255);
  assert(r.command && r.command->brake==1 && !r.command->accelerator);
  pedals(255,255); pedals(255,255);
  assert(r.command && !r.command->brake && !r.command->accelerator);
  pedals(0,255); pedals(0,255);
  assert(r.command && !r.command->brake && r.command->accelerator==100);

  // Une perte RF du seul paquet portant l'appui bref ne doit pas rendre les gaz.
  pedals(0,255,true);
  r.lost=true;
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
    r.wheel(kLeft); assert(!r.sent);
    r.wheel(kLeft); assert(r.command && r.command->steering==1000);
    r.wheel(kRight); assert(!r.sent);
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
  assert(peer.tx_failed()==3);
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

int main() {
  test_gain();
  test_hid();
  radio::LocalPairing cfg{};
  cfg.peer=remote; cfg.channel=6; cfg.pmk.fill(1); cfg.lmk.fill(2);
  cfg.isolated=cfg.outputs_safe=cfg.operator_attested=cfg.entropy_verified=true;
  auto* peer=radio::EspNowBackend::start_local(cfg);
  assert(peer && peer->encrypted_peer_ready());
  test_filter(*peer);
  test_session(*peer);
  std::puts("G29 HID, steering, pedals, brake priority, CYD, ESP-NOW mock, V6 ARM, STOP, reconnect OK");
}
