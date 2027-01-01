#pragma once
#include "steering.hpp"
#include "proto_ffb.hpp"

namespace rc::steer {
// A single, low-clip, position-dependent spring after native USB init.
// This is never an R3 request, a steering trim, or a radio drive command.
class StartupCenter {
 public:
  enum class Phase { Inactive, Wait, Seek, Ok, Cancel, Timeout };
  bool linked_once() const { return linked_; }
  SessionIdentity session() const { return session_; }
  Phase phase() const { return phase_; }
  bool busy() const { return phase_==Phase::Wait || phase_==Phase::Seek; }
  const char* name() const {
    switch (phase_) {
      case Phase::Wait: return "WAIT";
      case Phase::Seek: return "SEEK";
      case Phase::Ok: return "OK";
      case Phase::Timeout: return "TIMEOUT";
      case Phase::Cancel: return "CANCEL";
      default: return nullptr;
    }
  }
  int raw() const { return last_raw_; }
  const char* reason() const { return reason_; }
  int command() const { return command_; }
  int bias_raw() const { return bias_raw_; }
  int speed10() const { return speed_; }
  unsigned acknowledged() const { return ack_>>8; }
  unsigned peak_clip() const { return ack_&255u; }
  void step(const usb::UsbRuntimeSnapshot& u,const Status& s,bool ready) {
    namespace p=usb::proto;
    const auto now=s.now;
    const auto& w=s.wheel;
    if (busy() && (epoch_!=u.usb_epoch || u.state!=usb::UsbHostState::NativeReady))
      return finish(Phase::Cancel,"USB");
    if (epoch_!=u.usb_epoch && u.usb_epoch && u.state==usb::UsbHostState::NativeReady &&
        u.stop_sequence && u.stop_epoch==u.usb_epoch) {
      *this=StartupCenter{};
      epoch_=u.usb_epoch;
      phase_=Phase::Wait;
      boot_=now;
    }
    if (!busy()) return;
    const bool seek=phase_==Phase::Seek;
    if (seek) ack_=p::spring_ack.load();
    last_raw_=w.valid ? int(w.raw) : -1;
    if (s.local!=State::Disarmed || s.page!=1 || s.ffb_requested || s.ffb_active ||
        w.stop || w.buttons || (w.valid && !w.feet_off))
      return finish(Phase::Cancel,"INPUT");
    if (u.ffb_errors || u.ffb_state==4 || u.hid_dropped || u.last_error!=usb::Error::None)
      return finish(Phase::Cancel,"USB");
    if (s.linked()) {
      if (!s.radio.remote_state_valid || s.radio.remote_fault ||
          s.radio.remote_state!=State::Disarmed || !(s.radio.telemetry->validity&8) ||
          s.radio.telemetry->esc_pwm_us!=1500 || now-s.radio.link_health.last_valid_ms>=100 ||
          (linked_ && (session_.station_nonce!=s.radio.session.station_nonce ||
                       session_.car_epoch!=s.radio.session.car_epoch)))
        return finish(Phase::Cancel,"RADIO");
      linked_=true;
      session_=s.radio.session;
    } else if (linked_) return finish(Phase::Cancel,"RADIO");
    if (!seek && now-boot_>=16000) return finish(Phase::Timeout,reason_);
    if (!ready || !w.valid || !u.proto_generation || u.proto_generation!=p::generation.load() ||
        now-u.last_report_ms>=p::lease_ms || (u.ffb_state && !(seek && u.ffb_state==3))) {
      if (seek || token_) return finish(Phase::Cancel,"USB");
      reason_="USB";
      return;
    }
    if (token_ && token_!=u.proto_generation) return finish(Phase::Cancel,"USB");
    if ((u.last_report_bytes[0]&15)!=8 || pedal(u.last_report_bytes[8]))
      return finish(Phase::Cancel,"INPUT");
    for(const auto& e:u.hid_batch)
      if ((e.data[0]&15)!=8 || pedal(e.data[8])) return finish(Phase::Cancel,"INPUT");

    const int angle=g29range::angle10(last_raw_);
    const int dist=std::abs(angle);
    // HID spans the native mechanical range. During calibration, the G29
    // can report a rail value for seconds before a usable angle appears.
    // The driving range and its virtual walls do not apply to this spring.
    const bool rail=last_raw_==0 || last_raw_==65535;
    if (!seek) {
      bool shifted=!token_ || std::abs(last_raw_-anchor_)>24;
      for (const auto& e:u.hid_batch)
        shifted|=std::abs(p::raw(e.data.data())-anchor_)>24;
      // A rail at boot can be an uncalibrated sensor. Accept a full
      // physical stop only after a real sweep through usable values.
      if(last_raw_>2048 && last_raw_<63487) {
        min_raw_=std::min(min_raw_,last_raw_);
        max_raw_=std::max(max_raw_,last_raw_);
      }
      const bool blind=rail && max_raw_-min_raw_<8000;
      if (shifted || blind) {
        token_=u.proto_generation;
        anchor_=last_raw_;
        quiet_=now;
      }
      if (blind) { reason_="RANGE"; return; }
      if (now-boot_<4000) { reason_="INIT"; return; }
      if (now-quiet_<800) { reason_="STILL"; return; }
      // Leave another second after the observed end of the calibration
      // sweep, before the very first Download & Play packet.
      if (now-quiet_<1800) { reason_="GUARD"; return; }
      if (dist<=15) return finish(Phase::Ok,"DONE");
      p::spring_ack.store(0);
      far_start_=launch_=dist>=610;
      rail_start_=rail;
      phase_=Phase::Seek;
      started_=progress_=sample_=control_=now;
      from_left_=angle<0;
      best_=dist;
      prior_=angle;
    }
    // Keep an independent travel budget for long returns. No extension
    // for a jam, a loss of USB feedback or a wheel moving the wrong way.
    if (now-started_>=14000) return finish(Phase::Timeout,"LIMIT");
    if (!rail) rail_start_=false;
    if ((rail && (!rail_start_ || angle*prior_<=0)) || dist>best_+(launch_?15:180)) return finish(Phase::Cancel,"AWAY");
    // The observed first 0.5 deg are progress for jam detection only.
    // They never reset the running ramp. Hand off once, after tapering.
    if (dist<=610) launch_=false;
    if (dist+5<=best_) {
      moved_=true;
      best_=dist;
      progress_=now;
    }
    if (dist<=15) {
      if (!settling_ || std::abs(last_raw_-anchor_)>14) {
        settling_=true;
        anchor_=last_raw_;
        quiet_=now;
      }
      if (now-quiet_>=300) return finish(Phase::Ok,"DONE");
    } else {
      settling_=false;
      if (now-progress_>=(launch_?1500u:1100u)) return finish(Phase::Timeout,"STUCK");
    }
    const auto dt=now-sample_;
    if (dt>=40) {
      speed_=std::abs(angle-prior_)*1000/int(dt);
      prior_=angle;
      sample_=now;
    }
    // V9.7 reached -36.2 degrees but could not finish at 14%.
    // Meter extra effort only on a slow inward approach. Keep the
    // original jam clock and the absolute timeout independent.
    const unsigned step=std::min<unsigned>(10,now-control_);
    control_=now;
    if(dist<=15 || (angle<0)!=from_left_) crossed_=true;
    // Inside 3 deg start a fresh gradual take-up after any motion above
    // 3.5 deg/s. Never let a slow-down inherit a full boost from a faster pass.
    if(crossed_ || launch_ || dist>600 || speed_>=180 ||
       (dist<30 && speed_>35) || dist>best_+5)
      slow_ms_=0;
    else if(speed_<=100) slow_ms_=std::min(700u,slow_ms_+step);
    else slow_ms_-=std::min(slow_ms_,step*4u);
    const unsigned assist=slow_ms_>=150 ? slow_ms_ : 0u;
    // While the wheel is almost stationary and still on the original
    // side, add only the authority lost to the V9.8 near-centre taper.
    // Wait 200 ms without 0.5 deg of progress, then blend over 500 ms.
    // Progress, speed or a crossing drop the extra request immediately.
    // No extension of STUCK or LIMIT, even on a completely jammed axis.
    const unsigned still=std::min<unsigned>(assist,now-progress_);
    const unsigned takeup=dist>15 && dist<80 && speed_<=35 && still>200 ?
        (still-200)/5 : 0;
    const int elapsed=int(now-started_);
    const int ramp=far_start_ ? 60+elapsed/4 : 30+elapsed/6;
    const int ceiling=std::min(ramp,launch_ ? p::approach_cap(dist)
                                           : p::finish_cap(dist,assist,takeup));
    const int speed_limit=p::takeup(std::min(1050,180+dist*2),328,dist,takeup);
    const int effort=settling_ ? 0 : std::clamp((speed_limit-speed_)/2,0,ceiling);
    reason_=settling_?"SETTLE":assist?"ASSIST":(launch_ && !moved_)?"START":"MOVE";
    bias_raw_=p::finish_bias(dist,assist,takeup)*(angle<0?1:-1);
    command_=angle>0?effort:-effort;
    p::mailbox.publish({token_,epoch_,now,linked_?s.radio.link_health.last_valid_ms:0u,
                        u.last_report_ms,kCenter,command_,15,false,!linked_,launch_,assist,takeup});
  }
 private:
  void finish(Phase p,const char* why) {
    if (phase_==Phase::Seek && token_ && token_==usb::proto::generation.load())
      usb::proto::revoke();
    phase_=p;
    reason_=why;
    command_=bias_raw_=0;
  }
  const char* reason_{"INIT"};
  int command_{};
  unsigned ack_{};
  bool launch_{},rail_start_{},far_start_{},moved_{},crossed_{},from_left_{};
  unsigned slow_ms_{};
  std::uint32_t control_{};
  int bias_raw_{};
  int min_raw_{65535},max_raw_{};
  Phase phase_{Phase::Inactive};
  SessionIdentity session_{};
  unsigned epoch_{},token_{},boot_{},quiet_{},started_{},progress_{},sample_{};
  int last_raw_{-1},anchor_{},best_{},prior_{},speed_{};
  bool settling_{},linked_{};
};
} // namespace rc::steer
