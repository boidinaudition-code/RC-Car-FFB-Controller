// G29 natif simulé -> décodeur HID -> menu station -> trame UART du CYD.
#include "tuning_menu.hpp"
#include "dashboard_state.hpp"
#include <cassert>
#include <cstdio>

namespace {
using namespace rc;
using namespace rc::steer;
constexpr unsigned up=0,right=2,down=4,left=6,idle=8;
constexpr unsigned cross=1,circle=4,triangle=8,plus=1u<<19,minus=1u<<20;
constexpr unsigned l3=1u<<11,cw=1u<<21,ccw=1u<<22,enter=1u<<23;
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
  DashboardState panel;
  Dashboard screen;
  std::uint32_t seq=0;
  bool display=true;
  Rig() {
    menu.begin(store);
    s.imu_ok=true;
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
    s.dashboard=panel.step(s,StartupCenter::Phase::Ok);
    wire::Codec codec;
    std::array<std::uint8_t,256> data{};
    UartFrame frame{{UartType::Snapshot,1,2,++seq},panel_snapshot(s,display,true)};
    const auto n=codec.encode_uart(frame,Direction::StationToCyd,{data.data(),data.size()});
    assert(n.value && *n.value==62 && data[*n.value-1]==0);
    const auto decoded=codec.decode_uart({data.data(),*n.value-1},Direction::StationToCyd);
    assert(decoded.value);
    screen=std::get<Snapshot>(decoded.value->payload).dashboard;
    assert(screen.row==(s.page==3?s.row:0));
    assert(screen.edit==bool(s.edit) && screen.draft==s.candidate);
    assert(screen.profile==menu.values().active+1 && screen.profile<=3);
    const auto& p=menu.values().profiles[screen.profile-1];
    assert(screen.gain==p.gain_pct && screen.center==p.center_pct &&
           screen.damping==p.damping_pct && screen.lateral==p.lateral_pct &&
           screen.yaw==p.yaw_pct && screen.road==p.road_pct);
    assert(menu.dirty()==(s.revision!=s.saved));
  }
  void hat(unsigned h) { tick(0,h); tick(); }
  void button(unsigned b) { tick(b); tick(); }
  void persist() { menu.persist(store,s,u); }
};

// Les tests de la station traitent les gestes et la rampe en isolation.
// Ici chaque cran passe par le codec du vrai écran, dans chacun des profils.
void edits() {
  Rig m;
  assert(m.screen.screen==Screen::Ready && !m.menu.dirty());
  m.hat(left); assert(m.screen.screen==Screen::Settings);
  m.button(cross); assert(m.s.edit==1 && m.screen.draft==5);
  m.tick(cw); m.tick(cw); m.tick(cw); m.tick();
  assert(m.screen.draft==10);
  m.batch(cw); m.batch(0); m.batch(cw); m.batch(0); m.tick();
  assert(m.screen.draft==20 && m.screen.gain==5);
  m.button(circle); assert(!m.screen.edit && !m.menu.dirty());
  m.button(enter); m.button(plus); m.button(triangle);
  assert(m.screen.screen==Screen::Ready && !m.menu.dirty());

  constexpr unsigned ids[]={1,5,6,7,8,9};
  for(unsigned profile=1;profile<=3;profile++) {
    m.hat(right); assert(m.screen.screen==Screen::Settings);
    assert(m.screen.profile==profile);
    for(unsigned i=0;i<6;++i) {
      m.button(enter);
      assert(m.screen.row==i && m.s.edit==ids[i]);
      for(int j=0;j<21;++j) m.button(ccw);
      assert(!m.screen.draft);
      for(int j=5;j<=100;j+=5) {
        m.button(cw);
        assert(m.screen.draft==j);
      }
      m.hat(right); assert(m.screen.draft==100);
      m.button(cross); m.button(enter); assert(m.screen.draft==100);
      for(int j=95;j>=0;j-=5) {
        m.button(minus);
        assert(m.screen.draft==j);
      }
      m.hat(left); assert(!m.screen.draft);
      for(unsigned j=0;j<profile+i;++j) m.button(plus);
      m.button(cross); m.hat(down);
    }
    assert(m.screen.row==0);
    m.hat(up); assert(m.screen.row==5);
    m.hat(left);
    m.button(l3); assert(m.screen.screen==Screen::Profile);
  }
  m.s.now+=400; m.persist();
  TuningMenu restored;
  restored.begin(m.store);
  assert(!restored.dirty() && restored.values().active==0);
  for(unsigned i=0;i<3;i++) {
    const auto p=restored.values().profiles[i];
    unsigned n=i;
    for(auto v:{p.gain_pct,p.center_pct,p.damping_pct,p.lateral_pct,p.yaw_pct,p.road_pct})
      assert(v==5*++n);
  }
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
  m.hat(right); m.button(enter); m.button(cw);
  m.s.local=State::Armed; m.tick();
  assert(m.menu.drive_page() && !m.menu.dirty());
  m.hat(right); m.hat(down);
  assert(m.screen.screen==Screen::Drive && m.screen.power==Power::Armed);
  m.button(plus); assert(m.screen.gain==10 && m.menu.dirty());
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
  m.tick(); assert(m.screen.screen==Screen::SaveError);
  m.store.fail=false;
  m.s.now+=4989; m.persist(); assert(m.store.attempts==1);
  ++m.s.now; m.persist();
  m.tick(); assert(!m.menu.dirty() && !m.menu.save_error() && m.store.attempts==2);
  assert(m.store.flash.profiles[0].gain_pct==10);
  m.s.now=0xffffff00u;
  m.hat(right); m.button(cross); m.button(cw); m.button(cross);
  m.s.now+=389; m.persist(); assert(m.store.attempts==2);
  ++m.s.now; m.persist(); assert(m.store.attempts==3 && !m.menu.dirty());
  m.tick(); assert(m.screen.screen==Screen::Saved);
  assert(m.store.flash.profiles[0].gain_pct==15);
}
}

int main() {
  edits();
  loss();
  live_and_save();
  std::puts("CYD V11, 3 profils × 6 réglages de 0 à 100 %, pertes, UART et sauvegarde OK");
}
