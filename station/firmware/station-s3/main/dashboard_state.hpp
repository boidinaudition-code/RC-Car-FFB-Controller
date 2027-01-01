#pragma once
#include "auto_center.hpp"
#include <cstring>

namespace rc::steer {
// Pure display state. A screen transition can never confirm an actuation.
class DashboardState {
  using Phase=StartupCenter::Phase;
  Cut last_{};
  bool had_usb_{}, had_car_{}, live_{}, prepared_{}, linked_{}, lost_{}, d5_{};
  bool ffb_lost_{}, center_notice_{}, imu_seen_{};
  Phase previous_{};
  std::uint32_t cut_at_{}, center_at_{}, linked_at_{};

  void observe(const Status& s,Phase phase,const char* why) {
    const auto& w=s.wheel;
    const bool link=s.linked(), armed=s.local==State::Armed;
    const bool d5=s.stopped_d5 || (s.radio.remote_fault&unsigned(Fault::StopNc));
    if (phase!=previous_) {
      center_notice_=(phase==Phase::Timeout || phase==Phase::Cancel) && w.valid &&
                      (!why || std::strcmp(why,"INPUT")!=0);
      center_at_=s.now;
      previous_=phase;
    }
    if (center_notice_ && (s.now-center_at_>=2200 || w.buttons || armed)) center_notice_=false;
    if (link && !linked_) { linked_at_=s.now; imu_seen_=false; }
    if (s.imu_ok) imu_seen_=true;
    if (d5) { d5_=true; last_=Cut::Stop; }
    else if (link && s.radio.remote_state==State::Disarmed && !s.radio.remote_fault) d5_=false;
    if (w.stop && !d5_) {
      last_=(w.buttons&(1u<<24))?Cut::PS:Cut::Share;
      lost_=false;
      had_car_=false;
    } else if (!d5_ && (live_ || prepared_ || linked_)) {
      if (!w.valid) { last_=Cut::Usb; had_car_=false; }
      else if (!link) { last_=Cut::Link; lost_=true; }
      else if (s.radio.remote_fault) last_=Cut::Other;
      else if (prepared_ && !s.ffb_requested) {
        const bool square=w.buttons&kSquare;
        last_=square ? Cut::Square : s.now-s.radio.link_health.last_valid_ms>=100 ? Cut::Link :
              !s.imu_ok ? Cut::Imu : Cut::Ffb;
        if (armed && !square && s.spring.gain_pct) { ffb_lost_=true; cut_at_=s.now; }
      }
    }
    if (!armed || s.ffb_requested || s.now-cut_at_>=1800) ffb_lost_=false;
    if (w.valid) had_usb_=true;
    if (link) { lost_=false; had_car_=true; }
    live_=armed;
    prepared_=s.ffb_requested;
    linked_=link;
  }

  Screen choose(const Status& s,Phase phase) const {
    const auto& w=s.wheel;
    if (d5_) return Screen::Stop;
    if (!w.valid) return had_usb_?Screen::Usb:Screen::Wheel;
    if (w.stop) return Screen::Wait;
    if (s.radio.remote_fault || s.local==State::Failsafe) return Screen::Fault;
    if (phase==Phase::Wait || phase==Phase::Seek) return Screen::Centering;
    if (center_notice_) return Screen::CenterStopped;
    if (!linked_) return (lost_ || had_car_)?Screen::Lost:Screen::Car;
    if (s.local==State::ArmPending) return Screen::Arming;
    if (s.local==State::Armed) {
      if (ffb_lost_) return Screen::FfbLost;
      if (s.gear_event!=Screen::Offline) return s.gear_event;
      return s.menu_event!=Screen::Offline ? s.menu_event:Screen::Drive;
    }
    if (s.hold.action==HoldAction::Arm && s.armable && w.options) return Screen::HoldArm;
    if (s.hold.action==HoldAction::Ffb && s.ffb_available && w.r3) return Screen::HoldFfb;
    if (s.menu_event!=Screen::Offline) return s.menu_event;
    if (s.page==3) return Screen::Settings;
    if (s.page==4) return Screen::Diagnostic;
    if (w.r3 && !s.target.gain_pct) return Screen::ZeroGain;
    if (w.r3 && !s.imu_ok) return Screen::NoImu;
    if (!w.feet_off || w.steering < -60 || w.steering>60) return Screen::Neutral;
    if (!s.imu_ok && !imu_seen_ && s.now-linked_at_<3400 && !w.options) return Screen::Imu;
    if (w.r3 || w.options) return Screen::Wait;
    if (!s.armable) return Screen::Wait;
    return Screen::Ready;
  }

 public:
  Dashboard step(const Status& s,Phase phase,const char* why=nullptr) {
    observe(s,phase,why);
    Dashboard d{};
    d.screen=choose(s,phase);
    d.power=d.screen==Screen::Stop ? Power::Stop :
      d.screen==Screen::Fault || d.screen==Screen::Lost || d.screen==Screen::Usb ? Power::Fault :
      s.local==State::Armed ? Power::Armed : s.local==State::ArmPending ? Power::Arming : Power::Disarmed;
    d.force=d.power==Power::Armed ? (s.ffb_active?Force::On:Force::Off) :
        (d.power==Power::Arming || d.power==Power::Disarmed) && s.ffb_requested ? Force::Ready:Force::Off;
    if (d.power==Power::Armed) {
      d.gear=s.confirmed_reverse?Gear::Reverse:Gear::Forward;
      d.requested=s.requested_gear;
    }
    d.last_cut=last_;
    d.profile=s.profile+1;
    const auto& p=s.target;
    d.gain=p.gain_pct; d.center=p.center_pct; d.damping=p.damping_pct;
    d.lateral=p.lateral_pct; d.yaw=p.yaw_pct; d.road=p.road_pct;
    d.edit=s.edit!=0;
    d.row=s.row<6?s.row:0;
    d.draft=d.edit?static_cast<std::uint8_t>(s.candidate):0;
    d.progress=d.screen==Screen::HoldDiag?s.diag_progress:s.hold.percent;
    d.command=s.ffb_active?s.force:0;
    if (s.wheel.valid) {
      d.gas=percent(s.wheel.accelerator);
      d.brake=percent(s.wheel.brake);
      d.angle=g29range::angle10(s.wheel.raw);
    }
    if (linked_) {
      const auto& t=*s.radio.telemetry;
      if (t.validity&4) d.steer_us=t.steering_pwm_us;
      if (t.validity&8) d.esc_us=t.esc_pwm_us;
      d.age_ms=std::min<std::uint32_t>(65534,s.now-s.radio.link_health.last_valid_ms);
      if (s.imu_ok) { d.roll=t.roll_ddeg; d.yaw_rate=t.gz; }
    }
    return d;
  }
};
} // namespace rc::steer
