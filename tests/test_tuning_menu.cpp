// G29 natif simulé -> décodeur HID -> menu station -> trame UART du CYD.
#include "tuning_menu.hpp"
#include <cassert>
#include <cstdio>

namespace {
using namespace rc;
using namespace rc::steer;
constexpr unsigned up=0,right=2,down=4,left=6,idle=8;
constexpr unsigned cross=1,circle=4,triangle=8,plus=1u<<19,minus=1u<<20;
constexpr unsigned cw=1u<<21,ccw=1u<<22,enter=1u<<23;
struct Storage {
  Tuning flash{};
  unsigned attempts{};
  bool fail{};
  bool begin(Tuning& t) { t=flash; return true; }
  bool save(const Tuning& t) {
    ++attempts;
    if(fail) return false;
    flash=t;
    return true;
  }
};

struct Rig {
  Storage store;
  TuningMenu menu;
  usb::UsbRuntimeSnapshot u;
  Status s;
  Snapshot screen;
  std::uint32_t seq=0;
  bool display=true;
  Rig() {
    menu.begin(store);
    s.radio.session={true,2,3};
    s.radio.telemetry=Telemetry{};
    s.radio.remote_state_valid=true;
    s.radio.ack_health={true,true,0,0};
    u.state=usb::UsbHostState::NativeReady;
    u.interface_claimed=u.hid_batch_valid=u.last_report_valid=true;
    u.usb_epoch=u.stop_epoch=u.stop_sequence=1;
    u.device={0x046d,0xc24f,0x6401,true,0x81,1,16,64};
    tick();
  }
  static std::array<std::uint8_t,16> report(unsigned b,unsigned hat) {
    const unsigned bits=(b<<4)|hat;
    return {std::uint8_t(bits),std::uint8_t(bits>>8),std::uint8_t(bits>>16),
            std::uint8_t(bits>>24),std::uint8_t(kCenter),std::uint8_t(kCenter>>8),
            255,255,255,0x80,0x80,0x10};
  }
  void batch(unsigned b) {
    u.hid_batch.push_back({report(b,idle),12,s.now,u.usb_epoch});
  }
  void tick(unsigned b=0,unsigned hat=idle) {
    s.now+=10;
    s.radio.link_health={true,true,s.now,s.now};
    s.radio.remote_state=s.radio.telemetry->state=s.local;
    s.armable=s.local==State::Disarmed;
    const auto r=report(b,hat);
    u.last_report_bytes.assign(r.begin(),r.begin()+12);
    u.last_report_ms=s.now;
    s.wheel=sample(u,s.now);
    assert(s.wheel.valid);
    menu.step(u,s,display);
    u.hid_batch.clear();
    assert(menu.drive_page()==(s.page==1 && !s.edit));
    assert(!s.armable || menu.drive_page());
    wire::Codec codec;
    std::array<std::uint8_t,256> data{};
    UartFrame frame{{UartType::Snapshot,1,2,++seq},panel_snapshot(s,display)};
    const auto n=codec.encode_uart(frame,Direction::StationToCyd,{data.data(),data.size()});
    assert(n.value && *n.value>1 && data[*n.value-1]==0);
    const auto decoded=codec.decode_uart({data.data(),*n.value-1},Direction::StationToCyd);
    assert(decoded.value);
    screen=std::get<Snapshot>(decoded.value->payload);
    assert(screen.page==s.page && screen.selection==s.row && screen.edit_param==s.edit);
    assert(screen.ui_mode==unsigned(s.edit!=0) && screen.candidate==s.candidate);
    assert(screen.profile_id==menu.values().active && screen.profile_id<3);
    const auto& p=menu.values().profiles[screen.profile_id];
    assert(screen.gain_pct==p.gain_pct && screen.center_pct==p.center_pct &&
           screen.damping_pct==p.damping_pct && screen.lateral_pct==p.lateral_pct &&
           screen.yaw_pct==p.yaw_pct && screen.road_pct==p.road_pct);
    assert(screen.saved_revision==s.saved && screen.param_revision==s.revision);
    assert(bool(screen.flags&256)==menu.dirty());
  }
  void hat(unsigned h) { tick(0,h); tick(); }
  void button(unsigned b) { tick(b); tick(); }
  void persist() { menu.persist(store,s,u); }
};

void edits() {
  Rig m;
  assert(m.screen.page==1 && m.screen.profile_id==0 && !m.menu.dirty());
  m.hat(left); assert(m.s.page==4);
  m.hat(left); assert(m.s.page==3 && !m.s.row);
  m.button(cross); assert(m.s.edit==5 && m.s.candidate==5);
  m.tick(cw); m.tick(cw); m.tick(cw); m.tick();
  assert(m.s.candidate==10); // Un seul cran, malgré les rapports répétés.
  m.batch(cw); m.batch(0); m.batch(cw); m.batch(0); m.tick();
  assert(m.s.candidate==20 && m.screen.center_pct==5);
  m.button(circle); assert(!m.s.edit && !m.menu.dirty());
  m.button(enter); m.button(plus); m.button(triangle);
  assert(m.s.page==1 && !m.menu.dirty());
  m.hat(right); m.hat(right);
  constexpr unsigned ids[]={5,6,7,8,9,1};
  for(unsigned i=0;i<6;++i) {
    assert(m.s.row==i);
    m.button(enter);
    assert(m.s.edit==ids[i] && m.s.candidate==5);
    m.button(ccw); m.button(minus); assert(!m.s.candidate);
    for(int j=5;j<=100;j+=5) {
      m.button(cw);
      assert(m.s.candidate==j);
    }
    m.hat(right); assert(m.s.candidate==100);
    m.button(cross);
    m.button(cross); assert(m.s.candidate==100);
    for(int j=95;j>=0;j-=5) {
      m.button(minus);
      assert(m.s.candidate==j);
    }
    m.button(enter);
    m.hat(down);
  }
  assert(m.s.row==0 && m.s.revision==13);
  assert(!(m.screen.gain_pct || m.screen.center_pct || m.screen.damping_pct ||
           m.screen.lateral_pct || m.screen.yaw_pct || m.screen.road_pct));
  m.hat(up); assert(m.s.row==5);
  m.hat(left); m.hat(down); m.button(cross);
  assert(m.s.edit==2 && !m.s.candidate);
  m.button(cw); m.button(enter);
  assert(m.s.profile==1 && m.screen.gain_pct==5 && m.screen.center_pct==100);
  assert(!m.screen.damping_pct && !m.screen.lateral_pct && !m.screen.yaw_pct && !m.screen.road_pct);
  m.hat(up); m.button(cross); m.hat(up); m.button(cross);
  assert(m.screen.gain_pct==10);
  m.hat(down); m.button(enter); m.button(plus); m.button(plus); m.button(cross);
  assert(m.s.profile==2 && m.screen.gain_pct==5);
  m.button(cross); m.hat(left); m.hat(left); m.hat(left); m.button(cross);
  assert(m.s.profile==0 && !m.screen.gain_pct);
  m.s.now+=400; m.persist();
  TuningMenu restored;
  restored.begin(m.store);
  assert(!restored.dirty() && restored.values().active==0);
  assert(restored.values().profiles[0].gain_pct==0 &&
         restored.values().profiles[1].gain_pct==10 &&
         restored.values().profiles[2].gain_pct==5);
}

void loss() {
  Rig m;
  m.hat(right); m.button(cross); m.button(cw);
  m.display=false; m.tick(enter);
  assert(m.menu.drive_page() && !m.menu.dirty());
  m.display=true; m.tick(0,right); m.tick();
  assert(m.menu.drive_page());
  m.hat(right); m.button(enter); m.button(cw);
  ++m.u.usb_epoch; ++m.u.stop_epoch;
  m.tick(enter); m.tick();
  assert(m.menu.drive_page() && !m.menu.dirty());
  m.hat(right); m.button(enter); m.button(plus);
  m.batch(kSquare); m.tick(enter); m.tick();
  assert(m.menu.drive_page() && !m.menu.dirty());
  m.hat(right); m.button(enter); m.button(cw);
  m.s.radio.ack_health.progressing=false; m.tick(enter);
  m.s.radio.ack_health.progressing=true; m.tick();
  assert(m.menu.drive_page() && !m.menu.dirty());
}

void live_and_save() {
  Rig m;
  m.hat(right); m.hat(right); m.button(enter); m.button(cw);
  m.s.local=State::Armed; m.tick();
  assert(m.menu.drive_page() && !m.menu.dirty());
  m.hat(right); m.hat(down); assert(m.s.page==2 && !m.s.row);
  m.hat(right); assert(m.s.page==4);
  m.hat(left); m.button(cross);
  for(unsigned i=0;i<10;++i) m.button(plus);
  assert(m.s.candidate==10 && m.s.edit==1 && m.screen.gain_pct==5);
  m.button(enter); assert(m.screen.gain_pct==10 && m.menu.dirty());
  m.button(enter); m.button(ccw); m.button(ccw); m.button(cross);
  assert(m.screen.gain_pct==5);
  m.button(enter); m.button(cw); m.button(enter);
  assert(m.screen.gain_pct==10 && m.menu.dirty());
  m.s.now+=1000; m.persist(); assert(!m.store.attempts);
  m.s.local=State::Disarmed; m.tick(kOptions); m.persist();
  m.tick(); m.s.ffb_active=true; m.persist(); m.s.ffb_active=false;
  m.u.ffb_state=1; m.persist(); m.u.ffb_state=0;
  m.s.radio.remote_state=State::Armed; m.persist();
  m.s.radio.remote_state=State::Disarmed; m.s.radio.session.valid=false; m.persist();
  m.s.radio.session.valid=true;
  assert(!m.store.attempts);
  m.store.fail=true; m.persist();
  assert(m.store.attempts==1 && m.menu.dirty() && m.menu.save_error());
  m.tick(); assert(m.screen.reason==Reason::SaveFailed);
  m.store.fail=false;
  m.s.now+=4989; m.persist(); assert(m.store.attempts==1);
  ++m.s.now; m.persist();
  m.tick(); assert(!m.menu.dirty() && !m.menu.save_error() && m.store.attempts==2);
  assert(m.store.flash.profiles[0].gain_pct==10);
  m.s.now=0xffffff00u;
  m.hat(right); m.button(cross); m.button(cw); m.button(cross);
  m.s.now+=389; m.persist(); assert(m.store.attempts==2);
  ++m.s.now; m.persist(); assert(m.store.attempts==3 && !m.menu.dirty());
  assert(m.store.flash.profiles[0].gain_pct==15);
}
}

int main() {
  edits();
  loss();
  live_and_save();
  std::puts("Menu CYD V8 : navigation G29, 3 profils, 6 réglages de 0 à 100 %, gain armé, pertes, UART et sauvegarde OK");
}
