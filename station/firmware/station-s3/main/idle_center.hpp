#pragma once
#include "auto_center.hpp"

namespace rc::steer {
// After calibration, own only the native spring while disarmed. The normal
// Feedback driver is called first so it can still read R3 and accept the
// Armed edge. Never write to the mailbox once it owns a driving token.
class IdleCenter {
 public:
  bool owns() const { return token_!=0; }
  int command() const { return command_; }
  const char* reason() const { return reason_; }
  bool update_log(unsigned now) {
    if (!changed_ && (!token_ || now-last_log_<(command_?250u:1000u))) return false;
    changed_=false;
    last_log_=now;
    return true;
  }
  void step(const usb::UsbRuntimeSnapshot& u,const Status& s,const StartupCenter& boot,
            bool ready,bool save_pending) {
    namespace p=usb::proto;
    const auto now=s.now;
    const auto& w=s.wheel;
    const auto& r=s.radio;
    if(epoch_!=u.usb_epoch) {
      release();
      *this=IdleCenter{};
      epoch_=u.usb_epoch;
    }
    if(!epoch_ || boot.phase()!=StartupCenter::Phase::Ok) return;
    if(!started_) {
      started_=true; linked_=boot.linked_once(); session_=boot.session();
      // The final SEEK call may have revoked the generation read in u.
      // Let the USB task finish that STOP before taking ownership.
      return;
    }
    // A drive handoff uses the same generation. Revocation here would
    // erase R3 or stop the NEW owner's first drive packet.
    if(s.local==State::Armed) {
      if(s.ffb_active && token_) { changed_=true; token_=0; }
      release();
      drove_=true;
      waiting_=false;
      blocked_=false;
      return;
    }
    const bool stop=w.stop || (w.buttons&kSquare);
    if(stop) {
      release();
      // Only a deliberate SHARE disarm can initiate the next idle cycle.
      if(w.valid && w.buttons==(1u<<8) && (drove_ || waiting_)) {
        waiting_=true;
        rest_=now;
        linked_=true;
      } else {
        waiting_=false;
        blocked_=true;
      }
      drove_=false;
      return;
    }
    if(drove_) { drove_=false; blocked_=true; }
    if(blocked_) return;
    const bool usb_good=ready && w.valid && u.proto_generation &&
        u.proto_generation==p::generation.load() && now-u.last_report_ms<p::lease_ms;
    const bool pending=s.local==State::ArmPending;
    const bool linked=s.linked();
    const bool neutral=linked && r.remote_state_valid && !r.remote_fault &&
        (r.remote_state==State::Disarmed || (pending && r.remote_state==State::Armed)) &&
        (r.telemetry->validity&8) && r.telemetry->esc_pwm_us==1500 &&
        now-r.link_health.last_valid_ms<100;
    if(waiting_) {
      if(!usb_good || u.ffb_state || !neutral || pending || !w.feet_off) {
        rest_=now;
        if(u.ffb_errors || u.last_error!=usb::Error::None || r.remote_fault)
          blocked_=true;
        return;
      }
      if(now-rest_<650) return;
      session_=r.session;
      waiting_=false;
    }
    if(!token_ && (u.ffb_state==1 || u.proto_generation!=p::generation.load()) &&
       w.valid && !u.ffb_errors) return;
    if(!usb_good || (linked && !neutral) || (linked_ && (!linked ||
        session_.station_nonce!=r.session.station_nonce || session_.car_epoch!=r.session.car_epoch)) ||
        (token_ && token_!=u.proto_generation) || (s.local!=State::Disarmed && !pending)) {
      release();
      blocked_=true;
      return;
    }
    if(linked) { session_=r.session; linked_=true; }
    // Drain the local lease before a synchronous NVS write. Driving
    // requests take priority and postpone saving until the next disarm.
    if(save_pending && !s.ffb_requested && !pending && !w.r3 && !w.options) {
      release();
      return;
    }
    if(!token_) {
      if(u.ffb_state || pending) return;
      token_=u.proto_generation;
      previous_=now;
      reason_="HOLD";
      changed_=true;
    }
    const auto dt=std::min<unsigned>(10,now-previous_);
    previous_=now;
    const int delta=int(w.raw)-kCenter;
    const int distance=std::abs(g29range::angle10(w.raw));
    // Fixed centre, no virtual endstops and no IMU in standby. End
    // torque at the centre, renew monitoring indefinitely on fresh HID.
    // OPTIONS is a long gesture: send F0 OFF early enough for its ACK.
    const bool handoff=pending || (w.options && w.neutral);
    const bool quiet=handoff || distance<=(command_?5:9);
    const int target=quiet?0:std::min(140,40+distance/3);
    const int prior=command_*delta>0 ? std::abs(command_) : 0;
    const int strength=std::min(target,prior+int(dt));
    command_=delta>0?strength:-strength;
    reason_=handoff?"RELEASE":command_?"MOVE":"CENTER";
    // A zero lease keeps freshness checks valid and the slot off, without
    // revoking the driver's generation between R3 and OPTIONS.
    p::mailbox.publish({token_,epoch_,now,linked_?r.link_health.last_valid_ms:0u,
                        u.last_report_ms,kCenter,command_,15,false,!linked_,false});
  }
 private:
  void release() {
    if(token_ && token_==usb::proto::generation.load()) usb::proto::revoke();
    if(token_ || command_) changed_=true;
    command_=0; token_=0; reason_="RELEASE";
  }
  SessionIdentity session_{};
  const char* reason_{"HOLD"};
  std::uint32_t rest_{},previous_{},last_log_{};
  unsigned token_{},epoch_{};
  int command_{};
  bool started_{},linked_{},blocked_{},waiting_{},drove_{},changed_{};
};
} // namespace rc::steer
