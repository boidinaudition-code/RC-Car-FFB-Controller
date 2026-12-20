#pragma once
#ifdef G29_FFB_DRIVE_V5
#include "drive5.hpp"
#endif
#include <cstdint>
#include <string_view>
namespace rc::usb {
struct Pulse4 {
  enum Phase { Idle, Left, Right, Center, Ready, Before, Playing, Stopping, After, Done, Abort };
  Phase phase=Idle;
  unsigned epoch{}, prepared{}, begin{}, last{}, sent{}, stop_ms{}, ack_ms{}, baseline{};
  unsigned pre{}, samples{}, post{}, gap{};
  int center{}, origin{}, low{}, high{}, sign{};
  bool played{}, play_ack{}, stop_ack{}, cancelled{};
  unsigned check_start{}, last_check{}, stable_start{}, hits{}, stable_count{};
  int raw{}, anchor{};
  bool verified{};
#ifdef G29_FFB_DRIVE_V5
  drive5::Run drive{};
#ifdef G29_FFB_DRIVE_V5_1
  drive5::Limits limits{};
#endif
#endif
  struct Settings {
    unsigned level=1, ms=60;
    bool spring=false, newlg=false;
    unsigned overlay=0; // constant level on top of a configured spring
    bool enable_only=false; // 0x14 with unknown stored gain, motor supply disconnected
#ifdef G29_FFB_DRIVE_V5
#ifdef G29_FFB_DRIVE_V5_2
    Tuning tune{};
#endif
#ifdef G29_FFB_DRIVE_V5_3
    center53::Axis axis{};
#endif
    DriveMode mode=DriveMode::None;
    unsigned first{}, cap=defaultDriveCap;
    const char* method() const { return drive5::name(mode); }
#else
    const char* method() const { return enable_only?"enable_only":spring && !overlay?"center":newlg?"new-lg4ff":"linux"; }
#endif
    bool valid() const {
#ifdef G29_FFB_DRIVE_V5
      return !spring && !enable_only && !newlg && !overlay && level==1 && ms==60 &&
#ifdef G29_FFB_DRIVE_V5_2
             tune.valid() &&
#endif
#ifdef G29_FFB_DRIVE_V5_3
             (mode==DriveMode::None || mode==DriveMode::Spring) &&
#endif
             validDriveCap(cap) && (mode==DriveMode::None || drive5::direction(mode)!=0);
#else
      if (enable_only) return spring && !level && ms==60 && !newlg && !overlay;
      if (!level || level>(spring?5u:6u) || ms<30 || ms>150 || ms%10) return false;
      if (!overlay) return !(spring && newlg);
      // Conservative budget in command units, not measured shaft torque.
      return spring && ms>=60 && overlay<=6 && 127*level+100*overlay<=5*127;
#endif
    }
  };
  Settings settings{};
  std::uint8_t play_bytes[7]{}; // copied only from a completed and verified transfer
  unsigned seq{}, series{}, stable_since{};
  bool configured{}, config_ack{}, overlay_sent{}, overlay_ack{};
  unsigned overlay_delay{};
  std::uint8_t overlay_bytes[7]{};
  bool can_overlay(unsigned now) const {
    return settings.valid() && settings.overlay && phase==Playing && played &&
      configured && config_ack && play_ack && !overlay_sent && !cancelled &&
      now-sent<30 && now-last<=15 && now-prepared<ready_ms+1000;
  }
  static bool preview(std::string_view input,unsigned& pct) {
    constexpr std::string_view prefix="center_preview ";
    if (input.substr(0,prefix.size())!=prefix) return false;
    input.remove_prefix(prefix.size());
    if (input.empty() || input.size()>2 || input.front()=='0') return false;
    pct=0;
    for (char c:input) {
      if (c<'0' || c>'9') return false;
      pct=pct*10+unsigned(c-'0');
    }
    return pct<=15;
  }
  static unsigned slope(unsigned pct) { return 6*(65535*pct/100)/43690; }
  static unsigned gain(unsigned pct) { return 128*(65535*pct/100)/43690; }
  static int parse(std::string_view line, Settings& out) {
    out=Settings{};
    if (line=="center native 24V_OFF") {
      out={0,60,true,false,0,true};
      return 1;
    }
    if (line=="center on") line="center 1 60";
    if (line.substr(0,4)!="mix ") return parse_single(line,out);
    // mix S p+ N T [linux|new]. A malformed line never falls back to a pulse.
    if (line.size()<13 || line[4]<'1' || line[4]>'5' || line.substr(5,2)!=" p") return 9;
    Settings single;
    const int sign=parse_single(line.substr(6),single);
    if ((sign!=1 && sign!=-1) || single.spring || line[8]!=' ') return 9;
    out={unsigned(line[4]-'0'),single.ms,true,single.newlg,single.level};
    return out.valid()?sign:9;
  }
  static int parse_single(std::string_view line, Settings& out) {
    out=Settings{};
    if (line=="pulse_prepare") return 0;
    if (line=="pulse_run + MOTOR_CONFIRM") return 1;
    if (line=="pulse_run - MOTOR_CONFIRM") return -1;
    bool newlg=false;
    if (line.size()>8 && line.substr(0,1)=="p") {
      const auto sep=line.rfind(' ');
      if (sep!=7 && sep!=8) return 9;
      const auto mode=line.substr(sep+1);
      if (mode!="linux" && mode!="new") return 9;
      newlg=mode=="new";
      line=line.substr(0,sep);
    }
    if (line.substr(0,7)=="center ") {
      line.remove_prefix(4); // same offsets as p+ N MS
      out.spring=true;
    }
    if (!out.spring && (line.size()<2 || line[0]!='p' || (line[1]!='+' && line[1]!='-'))) return 9;
    const int direction=out.spring || line[1]=='+'?1:-1;
    if (line.size()==2) return out.spring?9:direction;
    if ((line.size()!=7 && line.size()!=8) || line[2]!=' ' || line[4]!=' ' ||
        line[3]<'1' || line[3]>'6' || line[5]=='0') return 9;
    unsigned ms=0;
    for (char c:line.substr(5)) {
      if (c<'0' || c>'9') return 9;
      ms=ms*10+unsigned(c-'0');
    }
    out={unsigned(line[3]-'0'),ms,out.spring,newlg};
    return out.valid()?direction:9;
  }
  static int command(std::string_view line) { Settings s; return parse(line,s); }
#ifdef G29_FFB_DRIVE_V5_3
  unsigned requested_gain() const { return played?drive.native.demand:settings.cap; }
  bool stopped_before_play() const {
    return phase==Abort && drive.manual && !played && !play_ack && stop_ack && !cause && !cancelled;
  }
#endif
  bool complete() const {
    return phase==Done && played && play_ack && stop_ack && !cancelled && (!settings.overlay || overlay_ack);
  }
  bool can_prepare() const {
#ifdef G29_FFB_DRIVE_V5_3
    if (stopped_before_play()) return true;
#endif
    return complete() || ((phase==Idle || phase==Abort) && !sign && !played && !play_ack);
  }
#ifdef G29_FFB_DRIVE_V5
  bool follow() const { return false; }
#ifdef G29_FFB_DRIVE_V5_3
  bool inside(int value) const {
    if (played) return settings.axis.inside(center,value);
    return value>=center-200 && value<=center+200;
  }
#else
  int travel() const { return checking()?2500:(!played?200:(drive5::spring(settings.mode)?1800:800)); }
#endif
#else
  bool follow() const { return !settings.enable_only && complete() && verified && series<3; }
#endif
  bool first_ready() const {
    return phase==Ready && verified && !seq && !series && !sign && !played;
  }
  bool can_queue(int direction) const {
    return direction==0 ? can_prepare() :
        (direction==1 || direction==-1) && ((phase==Ready && verified && !played && !sign) || follow());
  }
  static constexpr unsigned step_ms=5000;
#ifdef G29_FFB_DRIVE_V5_3
  static constexpr unsigned ready_ms=1500;
#else
  static constexpr unsigned ready_ms=30000;
#endif
  const char* cause=nullptr;
  const char* reason() const {
    return cause?cause:(phase==Abort?"stop_or_interlock":"none");
  }
  unsigned step_remaining(unsigned now) const {
    return checking() && now-check_start<step_ms ? step_ms-(now-check_start) : 0;
  }
  bool timely(unsigned now) {
    if (now-last_check>=60) cause="hid_gap";
    else if (!step_remaining(now)) cause="step_timeout";
    else return true;
    return false;
  }
  bool checking() const { return phase>=Left && phase<=Center; }
  bool proof(unsigned now) const {
    return verified && (phase==Ready || phase==Before) && now-prepared<ready_ms+1000;
  }
  unsigned remaining(unsigned now) const {
    const unsigned age=now-prepared;
    const bool subsequent=follow() && now-stable_since>=500 && now-stable_since<ready_ms;
    return ((phase==Ready && proof(now)) || subsequent) && age<ready_ms ? ready_ms-age : 0;
  }
  bool check_sample(unsigned now,int value) {
    const unsigned dt=now-last_check;
    if (!timely(now)) return false;
    if (value-center>2500 || value-center< -2500) { cause="travel_limit"; return false; }
    // Multiple reports can be delivered in one USB service tick.
    // Count at most once, but never ignore evidence against stability.
    if (!dt) {
      const int delta=value-center;
      if ((phase==Left && delta> -900) || (phase==Right && delta<900)) hits=0;
      if (phase==Center && (delta< -200 || delta>200 || value-anchor>48 || value-anchor< -48))
        stable_count=0;
      return true;
    }
    last_check=now;
    const int d=value-center;
    raw=value;
    if (phase==Left || phase==Right) {
      const bool reached=phase==Left ? d<=-900 : d>=900;
      hits=reached ? hits+1 : 0;
      if (hits>=3) { phase=phase==Left?Right:Center; hits=0; check_start=now; }
    } else if (phase==Center) {
      if (d< -200 || d>200) stable_count=0;
      else {
        if (!stable_count || value-anchor>48 || value-anchor< -48) {
          anchor=value; stable_start=now; stable_count=0;
        }
        if (++stable_count>=20 && now-stable_start>=500) {
          verified=true; prepared=now; phase=Ready;
        }
      }
    }
    return true;
  }
  bool active() const { return phase>=Left && phase<=After; }
  bool collecting() const { return phase>=Before && phase<=After; }
  const char* name() const {
    constexpr const char* labels[]={"idle","turn_left","turn_right","center","ready","before","playing","stopping","after","done","abort"};
    return labels[phase];
  }
};
}
