#pragma once
#include "steering.hpp"
#include "proto_ffb.hpp"

namespace rc::steer {
// The USB driver owns native reports and independently expires wheel commands.
// This task owns the one-session preference and feeds the motion model only.
class Feedback {
 public:
  void step(const usb::UsbRuntimeSnapshot& u,Status& s) {
    const auto& w=s.wheel;
    const auto& r=s.radio;
    const bool armed=s.local==State::Armed;
    const bool idle=s.local==State::Disarmed;
    const bool healthy=w.valid && !w.stop && s.linked() && r.remote_state_valid &&
        !r.remote_fault && (r.remote_state==State::Armed || r.remote_state==State::Disarmed);
    const auto rx=healthy ? s.now-r.link_health.last_valid_ms : 0xffffffffu;
    s.imu_ok=healthy && (r.telemetry->validity&33u)==33u &&
        r.telemetry->imu_age_ms<15 && rx<60;
    const bool safe=s.imu_ok && s.spring.gain_pct && driver_.ready(u) && u.ffb_state!=1 &&
        u.proto_generation && u.proto_generation==usb::proto::generation.load() &&
        s.now-u.last_report_ms<usb::proto::lease_ms && !(w.buttons&kSquare) &&
        (idle || armed || s.local==State::ArmPending);
    const bool changed=session_.station_nonce!=r.session.station_nonce ||
        session_.car_epoch!=r.session.car_epoch || epoch_!=u.usb_epoch ||
        token_!=u.proto_generation;
    if (!safe || changed || (was_armed_ && !armed)) reset();
    session_=r.session;
    epoch_=u.usb_epoch;
    token_=u.proto_generation;
    was_armed_=armed;
    s.ffb_available=safe;
    if (safe && idle && s.page==1 && r.remote_state==State::Disarmed && r.telemetry->esc_pwm_us==1500) {
      // R3 must be observed up first. No hold spanning a loss or USB reset.
      if(!w.r3_neutral || (w.r3_interrupted && holding_)) {
        up_=holding_=false;
      } else if(!w.r3) {
        if(holding_ && u.last_report_ms-since_>=1000) requested_=true;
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

    FfbInput input{};
    input.now_ms=s.now;
    input.allowed=safe && requested_ && armed && r.remote_state==State::Armed;
    if (input.allowed) {
      const auto& t=*r.telemetry;
      input.rx_valid=input.imu_age_valid=true;
      input.rx_age_ms=rx;
      input.imu_age_ms=t.imu_age_ms;
      input.wheel.valid=true;
      input.wheel.input_epoch=u.usb_epoch;
      input.wheel.received_ms=u.last_report_ms;
      input.wheel.steering_permille=w.steering;
      constexpr float rad=3.14159265359f/1800.f;
      input.imu={true,s.now-rx-t.imu_age_ms,0,t.ax*.01f,t.ay*.01f,t.az*.01f,
                 t.gx*rad,t.gy*rad,t.gz*rad};
      input.settings=s.spring;
      input.cap_permille=usb::proto::max_permille;
    }
    const auto output=driver_.step(u,input,r.session,armed,kCenter);
    s.ffb_active=input.allowed && output.valid && !output.stop_requested;
    if (armed && !s.ffb_active) requested_=false;
    s.ffb_requested=requested_;
    s.force=s.ffb_active?std::int16_t((output.command_permille+
        (output.command_permille<0?-5:5))/10):0;
  }
 private:
  void reset() {
    up_=holding_=requested_=false;
    driver_.stop();
  }
  prototype::Ffb driver_{};
  bool holding_{},up_{},requested_{},was_armed_{};
  unsigned token_{},epoch_{};
  std::uint32_t since_{};
  SessionIdentity session_{};
};
} // namespace rc::steer
