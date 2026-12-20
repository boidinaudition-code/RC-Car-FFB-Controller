#pragma once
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
  static int command(std::string_view line) {
    if (line=="pulse_prepare") return 0;
    if (line=="p+" || line=="pulse_run + MOTOR_CONFIRM") return 1;
    if (line=="p-" || line=="pulse_run - MOTOR_CONFIRM") return -1;
    return 9;
  }
  bool can_prepare() const {
    return (phase==Idle || phase==Abort) && !sign && !played && !play_ack;
  }
  bool can_queue(int direction) const {
    return direction==0 ? can_prepare() :
        (direction==1 || direction==-1) && phase==Ready && verified && !played && !sign;
  }
  static constexpr unsigned step_ms=5000;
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
    return verified && (phase==Ready || phase==Before) && now-prepared<6000;
  }
  unsigned remaining(unsigned now) const {
    const unsigned age=now-prepared;
    return phase==Ready && proof(now) && age<5000 ? 5000-age : 0;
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
