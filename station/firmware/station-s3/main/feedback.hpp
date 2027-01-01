#pragma once
#include "steering.hpp"
#include "proto_ffb.hpp"
#include "ffb_diag.hpp"

namespace rc::steer {
// The USB driver owns native reports and independently expires wheel commands.
// This task owns the one-session preference and feeds the motion model only.
class Feedback {
 public:
  FeedbackLog log{};
  bool usb_ready(const usb::UsbRuntimeSnapshot& u) const { return driver_.ready(u); }
  // Les trois profils utilisent le même modèle IMU de la V10.1.
  static constexpr bool imu_effects=true;
  static constexpr unsigned fresh_ms=60, lock_ms=100;
  unsigned pauses{},max_gap{};
  unsigned motion_age(std::uint32_t now) const { return driver_.motion_age(now); }
  int anchor10() const { return driver_.anchor10(); }
  int offset10() const { return driver_.offset10(); }
  int wall_pct() const { return driver_.wall_pct(); }
  int reference_pct() const { return driver_.reference_pct(); }
  unsigned requested_k() const { return driver_.requested_k(); }
  int drive_state(const Status& s) const { return driver_.drive_state(s.now,imu_effects); }
  unsigned current_effect() const { return driver_.dynamic_pct(); }
  void step(const usb::UsbRuntimeSnapshot& u,Status& s,bool startup=false) {
    const auto& w=s.wheel;
    const auto& r=s.radio;
    const bool armed=s.local==State::Armed;
    const bool idle=s.local==State::Disarmed;
    const bool healthy=w.valid && !w.stop && s.linked() && r.remote_state_valid &&
        !r.remote_fault && (r.remote_state==State::Armed || r.remote_state==State::Disarmed);
    const auto rx=healthy ? s.now-r.link_health.last_valid_ms : 0xffffffffu;
    const bool valid_sample=healthy && (r.telemetry->validity&33u)==33u &&
        r.telemetry->imu_age_ms<15;
    s.imu_ok=valid_sample && rx<fresh_ms;
    if (startup) return; // Keep CYD telemetry live during the startup spring.
    // Never open a session on old telemetry. Only an existing ON session
    // may keep its R3 request, at zero output, during a short RX gap.
    const bool live=requested_ && was_armed_ && armed && r.remote_state==State::Armed;
    const auto received=r.link_health.last_valid_ms;
    // If a packet arrived just before this tick, also check how long the
    // previous silence actually lasted. Unsigned subtraction tolerates wrap.
    const unsigned span=live && healthy ? received-last_rx_ : 0u;
    if (healthy) last_rx_=received;
    const bool pause=live && valid_sample && rx>=fresh_ms && rx<lock_ms;
    const bool requested_before=requested_;
    const bool generation_ok=u.proto_generation && u.proto_generation==usb::proto::generation.load();
    const bool safe=(s.imu_ok || pause) && span<lock_ms && s.spring.gain_pct && driver_.ready(u) && u.ffb_state!=1 &&
        generation_ok &&
        s.now-u.last_report_ms<usb::proto::lease_ms && !(w.buttons&kSquare) &&
        (idle || armed || s.local==State::ArmPending);
    const bool new_session=session_.station_nonce!=r.session.station_nonce ||
        session_.car_epoch!=r.session.car_epoch;
    const bool new_epoch=epoch_!=u.usb_epoch;
    const auto previous_token=token_;
    const bool new_token=token_!=u.proto_generation;
    const bool changed=new_session || new_epoch || new_token;
    if (!safe || changed || (was_armed_ && !armed)) reset();
    session_=r.session;
    epoch_=u.usb_epoch;
    token_=u.proto_generation;
    was_armed_=armed;
    s.ffb_available=safe && !pause;
    if (safe && idle && s.page==1 && r.remote_state==State::Disarmed && r.telemetry->esc_pwm_us==1500) {
      // R3 must be observed up first. No hold spanning a loss or USB reset.
      if(!w.r3_neutral || (w.r3_interrupted && holding_)) {
        up_=holding_=false;
      } else if(!w.r3) {
        if(holding_ && u.last_report_ms-since_>=kHoldMs) requested_=true;
        holding_=false;
        up_=true;
      } else if(up_ && !holding_) {
        holding_=true;
        since_=u.last_report_ms;
        up_=false;
      }
    } else {
      up_=holding_=false;
    }

    if (holding_ && w.r3)
      s.hold=progress(HoldAction::Ffb,u.last_report_ms-since_);
    FfbInput input{};
    input.now_ms=s.now;
    input.allowed=safe && requested_ && armed && r.remote_state==State::Armed;
    if (input.allowed) {
      const auto& t=*r.telemetry;
      input.rx_valid=input.imu_age_valid=!pause;
      input.rx_age_ms=rx;
      input.imu_age_ms=t.imu_age_ms;
      input.wheel.valid=true;
      input.wheel.input_epoch=u.usb_epoch;
      input.wheel.received_ms=u.last_report_ms;
      input.wheel.steering_permille=w.steering;
      constexpr float rad=3.14159265359f/1800.f;
      input.imu={!pause,s.now-rx-t.imu_age_ms,0,t.ax*.01f,t.ay*.01f,t.az*.01f,
                 t.gx*rad,t.gy*rad,t.gz*rad};
      input.settings=s.spring;
      input.cap_permille=usb::proto::max_permille;
    }
    const auto output=driver_.step(u,input,r.session,armed,kCenter,imu_effects,pause,
        s.imu_ok?int(r.telemetry->roll_ddeg):0);
    const bool accepted=input.allowed && output.valid && !output.stop_requested;
    s.ffb_active=accepted && !pause;
    if (armed && !accepted) requested_=false;
    s.ffb_requested=requested_;
    if (!requested_before && requested_) pauses=max_gap=0;
    if (accepted && pause && !was_paused_) ++pauses;
    if (live && healthy) max_gap=std::max(max_gap,std::max(unsigned(rx),span));
    was_paused_=accepted && pause;
    s.force=s.ffb_active?std::int16_t((output.command_permille+
        (output.command_permille<0?-5:5))/10):0;
    log.observe(u,s,requested_before,new_epoch,new_session,new_token || !generation_ok,
                input.allowed,output.valid,driver_.dynamic_pct(),span>=lock_ms ? span : 0u,
                usb::proto::trip_for(previous_token));
  }
 private:
  void reset() {
    up_=holding_=requested_=false;
    driver_.stop();
  }
  prototype::Ffb driver_{};
  bool holding_{},up_{},requested_{},was_armed_{},was_paused_{};
  unsigned token_{},epoch_{};
  std::uint32_t since_{},last_rx_{};
  SessionIdentity session_{};
};
} // namespace rc::steer
