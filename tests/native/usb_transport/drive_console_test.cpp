#include "drive_console.hpp"
#include <cassert>
#include <cstring>

namespace rc::supervised {
bool locked=false;
bool latched() { return locked; }
bool permit4(const usb::UsbRuntimeSnapshot& u,unsigned now,int sign) {
  return !locked && u.pulse.can_queue(sign) && (!sign || u.pulse.remaining(now));
}
}

namespace {
using namespace rc::usb;
struct Station {
  unsigned left=0,right=65535;
  bool steering_qualified=true, cyd=true;
  const Station& params() const { return *this; }
  const Station& calibration() const { return *this; }
  const Station& qualification() const { return *this; }
  bool valid() const { return true; }
  bool waiting_stop() const { return false; }
  bool is_dirty() const { return false; }
  bool is_editing() const { return false; }
  int ui_mode() const { return 0; }
  bool cyd_ok(unsigned) const { return cyd; }
  BenchSpring spring() const { return {32672,0,0,0}; }
};
struct Service {
  UsbRuntimeSnapshot u;
  unsigned starts=0,stops=0;
  bool accept=true;
  Pulse4::Settings settings{};
  Service() {
    u.usb_epoch=u.stop_epoch=3; u.stop_sequence=1;
    u.interface_claimed=u.last_report_valid=true;
    u.device.vid=0x046d; u.device.pid=0xc24f; u.device.bcd_device=0x6401;
    u.state=UsbHostState::NativeReady;
    u.last_report_bytes={8,0,0,0,160,127,255,255,255,128,128,16};
  }
  UsbRuntimeSnapshot snapshot() const { return u; }
  bool queue4(int sign,unsigned epoch,int center,Pulse4::Settings s) {
    assert(center==32672 && epoch==3 && s.valid());
    if (!accept) return false;
    if (sign) {
      assert(drive5::direction(s.mode)==sign && drive5::held(epoch,s.first,s.first));
      ++starts; settings=s;
    } else {
      u.pulse.center=center;
      u.pulse.phase=Pulse4::Ready;
      u.pulse.prepared=u.last_report_ms;
      u.pulse.verified=true; u.pulse.epoch=epoch;
    }
    return true;
  }
  void request_ffb_bench(int command) { assert(command==0); ++stops; drive5::cancel(); }
};
struct Rig {
  DriveConsole d;
  Station app;
  Service usb;
  bool storage_ok=true,writing=false;
  unsigned now=100;
  const std::string token=std::string(32,'a');
  Rig() { drive5::cancel(); drive5::checked_epoch=0; rc::supervised::locked=false; }
  std::string send(std::string_view line,unsigned age=0) {
    usb.u.last_report_ms=now;
    return d.command(*this,line,now-age,[&]{return now;},
       [](void* data,unsigned n) { std::memset(data,0xaa,n); });
  }
  void confirm(std::string mode) {
    assert(send("drive prepare "+mode)=="{\"drive\":\"prepared\",\"token\":\""+token+"\"}");
    now+=100;
    assert(send("drive confirm "+token).empty());
    assert(!usb.starts);
  }
  std::string hold(unsigned n) { return send("drive hold "+token+" "+std::to_string(n)); }
  void life(unsigned n) {
    const std::string event=n==1?"active":"held";
    assert(hold(n)=="{\"drive\":\""+event+"\",\"seq\":"+std::to_string(n)+"}");
    now+=50;
  }
  void qualify() {
    confirm("check");
    for (unsigned i=1;i<=27;++i) life(i);
    assert(!usb.starts && !drive5::checked_epoch);
    assert(send("drive checked "+token)==R"({"drive":"checked"})");
    assert(drive5::checked_epoch==3);
    assert(send("pulse_prepare")==R"({"queued":true})");
  }
};
}
int main() {
  constexpr auto refused=R"({"drive":"refused"})";
#ifdef G29_FFB_DRIVE_V5_3
  for (auto mode:{"check","spring 10%","offset 10%","positive 10%","negative 10%","return 530 10%",
                 "center","center 00","center 0","center 101","center 9%","center -1","center 3 "}) {
    Rig r;
    assert(r.send("pulse_prepare")==R"({"queued":true})");
    assert(r.send(std::string("drive prepare ")+mode)==refused);
    assert(!r.usb.starts);
  }
  for (unsigned fault=0;fault<9;++fault) {
    Rig r;
    assert(r.send("pulse_prepare")==R"({"queued":true})");
    r.confirm("center 10");
    const auto line="drive hold "+r.token+" ";
    if (fault==1) { assert(r.send(line+"1 100")==refused && !r.usb.starts); continue; }
    assert(r.send(line+"1 10")==R"({"drive":"active","seq":1,"angle10":0,"live":0,"clip":0})");
    assert(r.usb.starts==1 && r.usb.settings.cap==100 && r.usb.settings.mode==DriveMode::Spring);
    auto& p=r.usb.u.pulse;
    p.phase=Pulse4::Playing; p.settings=r.usb.settings;
    p.drive.native.live=true; p.drive.native.acknowledged=10;
    rc::supervised::locked=true; r.usb.u.ffb_state=3;
    r.now+=50;
    if (fault==2) ++r.usb.u.usb_epoch;
    if (fault==3) r.app.cyd=false;
    if (fault==4) r.now+=200;
    if (fault==5) ++r.app.right;
    if (fault==6) ++p.settings.first;
    if (fault) {
      assert(r.send(line+(fault==7?"2 0":fault==8?"3 100":"2 25"))==refused);
      assert(r.usb.stops && drive5::gate==drive5::Closed);
    } else {
      assert(r.send(line+"2 100")==R"({"drive":"held","seq":2,"angle10":0,"live":1,"clip":10})");
      assert(center53::requested==1000);
      for (unsigned i=3;i<570;++i) {
        r.now+=50;
        assert(r.send(line+std::to_string(i)+" 1").find("held")!=std::string::npos);
      }
      assert(center53::requested==10);
      assert(r.send("STOP")==R"({"drive":"stopped"})" && drive5::gate==drive5::Released);
    }
  }
#else
  {
    Rig r;
    assert(r.send("drive prepare positive")==refused);
    assert(r.send("pulse_prepare").find("false")!=std::string::npos);
    assert(!r.usb.starts);
  }
#ifdef G29_FFB_DRIVE_V5_1
#ifdef G29_FFB_DRIVE_V5_2
  constexpr auto offset="return 530 7.5%", negative="negative 5%";
  for (auto mode:{"dynamic 300 32.5%","dynamic 5a0 15%","spring 10%","return 99 5%"}) {
    Rig r; r.qualify(); assert(r.send(std::string("drive prepare ")+mode)==refused);
  }
  {
    Rig r; r.qualify(); r.confirm("dynamic 731 30%"); r.life(1);
    const auto& s=r.usb.settings;
    assert(s.cap==300 && s.tune.k==7 && s.tune.damping==3 && s.tune.friction==1);
  }
#else
  constexpr auto offset="offset 7.5%", negative="negative 5%";
#endif
  constexpr unsigned expected=75;
  for (auto mode:{"positive","positive 6","positive 0%","negative 5.0%","spring 10%",
                 "positive 20%","positive 20.1%","positive 22.5%","positive 30%","positive 32.5%","check 5%","offset 7,5%"}) {
    Rig r; r.qualify();
    assert(r.send(std::string("drive prepare ")+mode)==refused);
    assert(!r.usb.starts);
  }
  for (int fault=0;fault<=4;++fault) {
    Rig r; r.qualify(); r.confirm("positive 7.5%"); r.life(1);
    if (fault==1) r.now+=200;
    if (fault==2) ++r.usb.u.usb_epoch;
    if (fault==3) r.app.cyd=false;
    const auto reply=r.send("drive release "+(fault==4?std::string(32,'b'):r.token));
    if (fault) {
      assert(reply==refused && drive5::gate==drive5::Closed && r.usb.stops);
    } else {
      assert(reply==R"({"drive":"stopped"})" && drive5::gate==drive5::OperatorUp);
      assert(r.send("drive release "+r.token)==refused);
    }
  }
#else
  constexpr auto offset="offset 4", negative="negative";
  constexpr unsigned expected=4;
#endif
  for (int fault=0;fault<=12;++fault) {
    Rig r; r.qualify(); r.confirm(offset);
    switch(fault) {
      case 1: r.app.cyd=false; break;
      case 2: r.app.steering_qualified=false; break;
      case 3: ++r.usb.u.usb_epoch; break;
      case 4: r.usb.u.stop_epoch=0; break;
      case 5: r.usb.u.device.pid=0xc294; break;
      case 6: r.usb.u.hid_dropped=1; break;
      case 7: r.usb.accept=false; break;
      case 8: r.now+=250; break;
      case 9: rc::supervised::locked=true; break;
      case 10: r.writing=true; break;
      case 11: r.usb.u.ffb_errors=1; break;
      case 12: r.usb.u.pulse.verified=false; break;
    }
    if (fault) {
      assert(r.hold(1)==refused);
      assert(r.usb.stops && !r.usb.starts && drive5::gate==drive5::Closed);
    } else {
      r.life(1);
      assert(r.usb.starts==1 && r.usb.settings.mode==DriveMode::SpringOffset && r.usb.settings.cap==expected);
      r.usb.u.ffb_state=3; rc::supervised::locked=true; // Trial latch
      for (unsigned i=2;i<=65;++i) r.life(i);
      assert(r.send("STOP")==R"({"drive":"stopped"})");
      assert(drive5::gate==drive5::Released && !drive5::held(3,r.usb.settings.first,r.now));
      assert(r.hold(66)==refused && r.usb.starts==1);
    }
  }
  for (int fault=0;fault<4;++fault) {
    Rig r; r.qualify(); r.confirm(negative); r.life(1);
    if (fault==0) assert(r.hold(3)==refused);
    if (fault==1) { r.app.cyd=false; assert(r.hold(2)==refused); }
    if (fault==2) { r.now+=200; assert(r.hold(2)==refused); }
    if (fault==3) assert(r.send("drive hold "+r.token+" 2",250)==refused);
    assert(drive5::gate==drive5::Closed && r.usb.stops==1);
  }
#endif
}
