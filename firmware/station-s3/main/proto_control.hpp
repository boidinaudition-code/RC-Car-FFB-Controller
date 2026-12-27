#pragma once

#include "radio/session.hpp"
#include "safety/safety.hpp"
#include <algorithm>
#include <cstdlib>

namespace rc::prototype {
using namespace contracts;
using safety::bit;
constexpr unsigned square=1u<<1, share=1u<<8, options=1u<<9, r3=1u<<10, ps=1u<<24;

inline bool driving(State s) { return s==State::Armed || s==State::ArmPending; }

inline int deadzone(int magnitude,int threshold) {
  return 1000*std::max(0,std::min(1000,magnitude)-threshold)/(1000-threshold);
}

// G29 in its physical 900 degree mode. One normalization serves both the
// safety layer and the FFB model. Apply response curves only in drive().
inline WheelInput axes(unsigned raw,unsigned left,unsigned center,unsigned right,
                       int degrees,int acc,int brake) {
  WheelInput w{};
  if (raw>65535 || right>65535 || !(left<center && center<right) ||
      degrees<180 || degrees>900 || acc<0 || acc>1000 || brake<0 || brake>1000) return w;
  const auto dx=int(center)-int(raw);
  const auto span=dx>0?center-left:right-center;
  const int mag=int(std::abs(dx)*900000LL/(span*degrees));
  w.steering_permille=(dx>=0?1:-1)*deadzone(mag,20);
  w.accelerator_permille=deadzone(acc,30);
  w.brake_permille=deadzone(brake,30);
  w.valid=true;
  return w;
}
inline Command drive(const WheelInput& w,const Snapshot& s,int local_cap) {
  const std::int64_t x=w.steering_permille,p=w.accelerator_permille;
  const int e=s.steering_expo_pct,b=s.accel_progress_pct;
  const int cap=std::clamp(std::min<int>(s.accel_limit_pct,local_cap),0,20);
  Command c{};
  c.flags=kCommandRun;
  c.steering=((100-e)*x*1000000+e*x*x*x)/100000000;
  c.brake=w.brake_permille;
  c.accelerator=c.brake?0:((100-b)*p*1000+b*p*p)*cap/10000000;
  return c;
}

class Display {
 public:
  std::uint64_t epoch{};
  Health health{};
  bool hello(std::uint64_t id) {
    if (!id || id==epoch) return false;
    *this={}; epoch=id; return true;
  }
  void sent(unsigned seq,unsigned ms) { history_[idx_++%history_.size()]={true,seq,ms}; }
  bool status(const UartHeader& h,const UiStatus& u,std::uint64_t boot,unsigned ms) {
    if (!epoch || h.station_boot!=boot || h.cyd_epoch!=epoch || h.type!=UartType::UiStatus)
      return false;
    if (u.render_fault) { health={}; return true; }
    if (seen_ && (!sequence_newer(h.seq,seq_) ||
                  !sequence_newer(u.render_counter,render_) ||
                  !sequence_newer(u.rendered_snapshot_seq,snapshot_))) return false;
    for (auto v:history_) {
      if (!v.valid || v.seq!=u.rendered_snapshot_seq || ms-v.ms>=500) continue;
      seen_=true; seq_=h.seq; render_=u.render_counter; snapshot_=u.rendered_snapshot_seq;
      health={true,true,ms,ms}; return true;
    }
    return false;
  }
 private:
  struct Sent { bool valid{}; unsigned seq{},ms{}; };
  std::array<Sent,12> history_{};
  bool seen_{};
  unsigned seq_{},render_{},snapshot_{},idx_{};
};

struct Frame {
  unsigned now{},held{},pressed{},released{},observed{};
  WheelInput wheel{};
  Snapshot panel{};
  radio::Observation link{};
  Health ui{};
  bool configured{},busy{},save_failed{},calibration{},stop_verified{},transport_fault{};
  bool controls_qualified{},ffb_qualified{},button_block{},batch_neutral{true},lost{};
  int offset{};
};
inline bool linked(const Frame& f) {
  return safety::token_session_valid(f.link.session) && f.link.remote_state_valid &&
    f.link.telemetry && safety::fresh(f.link.link_health,f.now,150) &&
    safety::fresh(f.link.ack_health,f.now,150,true);
}
inline bool imu_ok(const Frame& f) {
  return linked(f) && (f.link.telemetry->validity&33)==33 &&
      f.link.telemetry->imu_age_ms<15; // present data, separate from the sticky fault mask
}
inline bool can_service(const Frame& f) {
  return linked(f) && (f.link.remote_state==State::Disarmed || f.link.remote_state==State::Failsafe) &&
      !(f.link.remote_fault&~(bit(Fault::ConfigInvalid)|bit(Fault::ImuInvalid))) &&
      safety::fresh(f.ui,f.now,1000,true) && f.wheel.valid && !f.busy &&
      f.stop_verified && !f.transport_fault && !(f.observed&(ps|share|options|square));
}
struct Output {
  SafetyOutput safety{};
  Command command{};
  FfbInput model{};
  bool invalidate{},authorized{},admissible{};
};
class Control {
 public:
  State state() const { return state_.core.state; }
  Output step(const Frame& f) {
    const auto& l=f.link;
    const auto& p=f.panel;
    const auto& w=f.wheel;
    const auto t=l.telemetry.value_or(Telemetry{});
    const bool active=driving(state());
    const bool stable=safety::same_session(state_.session,l.session) && w.input_epoch==epoch_;
    const bool neutral=safety::neutral(w) && f.batch_neutral;
    const auto buttons=f.held|f.observed|f.pressed;
    const bool local_stop=(buttons&ps)!=0;
    const bool disarm=(buttons&share)!=0;
    const bool square_off=(buttons&square)!=0;
    const bool link=linked(f),imu=imu_ok(f);
    const bool ui=safety::fresh(f.ui,f.now,1000,true);
    const bool vehicle=link && imu && (t.validity&64) && !l.remote_fault;
    if (!stable || !w.valid || f.lost || !ui || !link || local_stop || disarm ||
        f.calibration || f.transport_fault || !f.stop_verified ||
        (!active && (!vehicle || !f.configured || p.page!=1 || p.ui_mode!=0 ||
                     p.subpage!=0 || f.busy || f.save_failed))) {
      moved_=false; authorized_=false; r3_tracking_=false; excursion_=0;
    } else if (!active) {
      // The unpowered G29 can keep returning the same HID position. In
      // particular, 500 raw counts can still be neutral at a 900° range.
      // Prove an actual trip back into neutral on a different report.
      if (moved_ && f.now-moved_ms_>=30000) {
        moved_=false; authorized_=false; r3_tracking_=false;
      }
      if (excursion_ && f.now-excursion_ms_>=30000) excursion_=0;
      if (w.steering_permille!=0 && std::abs(f.offset)>=400 &&
          (!excursion_ || (excursion_>0)!=(f.offset>0) ||
           std::abs(f.offset)>std::abs(excursion_))) {
        excursion_=f.offset; excursion_ms_=f.now; report_ms_=w.received_ms;
      } else if (excursion_ && !w.steering_permille && w.received_ms!=report_ms_ &&
                 std::abs(excursion_-f.offset)>=400) {
        moved_=true; moved_ms_=f.now; excursion_=0;
      }
    }
    epoch_=w.input_epoch;
    if (square_off || !vehicle || !f.configured || !f.ffb_qualified) authorized_=false;
    SafetyInput i{};
    i.now_ms=f.now; i.wheel=w;
    if (square_off) i.wheel.buttons|=1u<<static_cast<unsigned>(Button::Square);
    i.config_valid=f.configured;
    i.local_stop_clear=!local_stop; i.gt_level=local_stop;
#ifdef RC_D1_RADIO_BENCH
    // D1 reports active | latched faults, not the D5 level. Hold only this
    // indication across gaps: a missing tuple is not a falling edge. Let
    // station_step handle the first STOP and all other causes as usual.
    if (link) d1_nc_reported_=(l.remote_fault&bit(Fault::StopNc))!=0;
    i.nc_clear=!d1_nc_reported_;
#else
    i.nc_clear=!(l.remote_fault&bit(Fault::StopNc));
#endif
    i.select_level=disarm;
    i.start_level=(f.held&options) && !(f.released&options);
    i.start_press=i.start_level && (f.pressed&options);
    i.start_released=!i.start_level;
    i.link_health=l.link_health; i.ack_health=l.ack_health;
    i.session=l.session; i.remote_state_valid=l.remote_state_valid;
    i.remote_state=l.remote_state; i.remote_fault=l.remote_fault;
    i.arm_confirmation=l.arm_confirmation; i.arm_request=l.arm_request;
    i.ui_health=f.ui;
    i.usb_health={w.valid,w.valid,w.received_ms,w.received_ms};
    i.ffb_health.valid=f.stop_verified && !f.transport_fault;
    i.calibration_active=f.calibration;
    i.dirty=(p.flags&256)!=0; i.save_failed=f.save_failed; i.commit_busy=f.busy;
    if (active && !imu) i.local_fault|=bit(Fault::ImuInvalid);
    if (active && (!f.controls_qualified || !(t.validity&64) || f.busy || i.dirty || f.save_failed))
      i.local_fault|=bit(Fault::ConfigInvalid);
    if (active && f.lost) i.local_fault|=bit(Fault::SessionLost);
    if (state()==State::ArmPending && !f.batch_neutral) i.local_fault|=bit(Fault::UsbInvalid);
    if (!f.batch_neutral) state_.core.neutral_tracking=false;
    const bool admission=stable && vehicle && moved_ && f.controls_qualified && f.batch_neutral &&
        !f.button_block && !(buttons&~(options|r3));
    i.admission={admission && !(buttons&r3),static_cast<Page>(p.page),p.ui_mode!=0 || p.subpage!=0};
    i.ffb_qualified=f.ffb_qualified;
    // The verified station record encodes OFF only. This grant exists in RAM
    // for a single session and cannot be recovered from NVS after any reset.
    i.ffb_marker_verified=f.configured && !i.dirty && !f.busy && !f.save_failed;
    const bool grant=state()==State::Disarmed && admission && l.remote_state==State::Disarmed &&
        p.page==1 && !i.admission.edit_active && neutral && !f.calibration &&
        f.ffb_qualified && buttons==r3 && f.held==r3 && !(f.released&r3);
    if (!grant) r3_tracking_=false;
    else if (f.pressed&r3) { r3_tracking_=true; r3_since_=f.now; }
    if (r3_tracking_ && f.now-r3_since_>=1000) {
      r3_tracking_=false;
      i.ffb_preference=true; i.ffb_locked=false;
      authorized_=safety::acknowledge_ffb(state_,i);
    }
    i.ffb_locked=!authorized_; i.ffb_preference=authorized_;
    Output out{};
    auto& o=out.safety;
    o=safety::station_step(state_,i);
    out.invalidate=state_.session_invalidated;
    if (out.invalidate || o.state==State::Failsafe || (active && !driving(o.state))) {
      authorized_=false; moved_=false; excursion_=0;
    }
    out.authorized=authorized_;
    out.admissible=admission && o.state==State::Disarmed && l.remote_state==State::Disarmed &&
        !i.admission.edit_active && i.admission.valid && p.page==1 && ui &&
        i.ffb_health.valid && i.config_valid && !i.calibration_active && !i.dirty &&
        !i.commit_busy && !i.save_failed && neutral && !state_.core.start_release_required &&
        state_.core.neutral_tracking && f.now-state_.core.neutral_since_ms>=500;
    if (o.request_stop) out.command.flags=kCommandStop;
    else if (o.request_disarm) out.command.flags=kCommandDisarm;
    else if (o.request_arm) out.command.flags=kCommandArm;
    else if (o.run_allowed) out.command=drive(w,p,t.local_accel_cap_pct);
    auto& m=out.model;
    m.wheel=w; m.now_ms=f.now; m.allowed=o.ffb_allowed;
    m.settings={p.gain_pct,p.center_pct,p.damping_pct,p.lateral_pct,p.yaw_pct,p.road_pct};
    m.rx_valid=link; m.rx_age_ms=f.now-l.link_health.last_valid_ms;
    m.imu_age_valid=imu; m.imu_age_ms=t.imu_age_ms;
    constexpr float radians=3.14159265359f/1800.f;
    m.imu={imu,f.now-m.rx_age_ms-t.imu_age_ms,0,t.ax*.01f,t.ay*.01f,t.az*.01f,
           t.gx*radians,t.gy*radians,t.gz*radians};
    m.cap_permille=f.ffb_qualified?50:0;
    return out;
  }
 private:
  safety::StationState state_{};
#ifdef RC_D1_RADIO_BENCH
  bool d1_nc_reported_{};
#endif
  unsigned epoch_{},moved_ms_{},r3_since_{};
  int excursion_{};
  unsigned excursion_ms_{},report_ms_{};
  bool moved_{},authorized_{},r3_tracking_{};
};

inline Snapshot project(const Frame& f,const Output& out,FfbOutput force,std::optional<unsigned> rtt) {
  auto s=f.panel;
  const auto& o=out.safety;
  s.local_state=o.state; s.local_fault=o.fault_mask;
  const bool local_cal=s.subpage==2 || s.subpage==3;
  const bool feedback=local_cal && (o.reason==Reason::Config || o.reason==Reason::Imu);
  const bool expired_refusal=!o.fault_mask && o.state==State::Disarmed &&
      ((o.reason==Reason::Link && linked(f)) || (o.reason==Reason::NotNeutral && safety::neutral(f.wheel)) ||
       (o.reason==Reason::NotDrivePage && s.page==1));
  if (o.reason!=Reason::None && !feedback && !expired_refusal) s.reason=o.reason;
  s.flags&=256; // dirty is owned by StationApp
  s.validity=0; s.ffb_permille=0; s.ffb_cap_permille=out.model.cap_permille;
  s.ffb_preference=out.authorized;
  if (f.wheel.valid) {
    s.flags|=1; s.validity|=2;
    s.steering=f.wheel.steering_permille;
    s.accel=f.wheel.accelerator_permille; s.brake=f.wheel.brake_permille;
  } else s.steering=s.accel=s.brake=0;
  if (safety::fresh(f.ui,f.now,1000,true)) s.flags|=32;
  if (f.configured) s.flags|=64;
  if (!out.authorized) s.flags|=2048;
  if (linked(f)) {
    const auto& t=*f.link.telemetry;
    s.flags|=2; s.validity|=65;
    s.telemetry_age_ms=f.now-f.link.link_health.last_valid_ms;
    s.car_state=t.state; s.car_fault=t.fault_mask;
    if (t.validity&1) { s.validity|=16; s.ay_cms2=t.ay; s.yaw_ddeg_s=t.gz; }
    if (imu_ok(f)) s.flags|=4;
    if (t.validity&2) { s.validity|=8; s.battery_mv=t.battery_mv; }
    if (t.validity&4) { s.validity|=256; s.steering_pwm_us=t.steering_pwm_us; }
    if (t.validity&8) { s.validity|=512; s.esc_pwm_us=t.esc_pwm_us; }
    if (t.validity&16) { s.validity|=32; s.rssi=t.rssi; }
    if (t.validity&32) { s.validity|=1024; s.imu_age_ms=t.imu_age_ms; }
    if (t.validity&64) {
      s.validity|=2048; s.car_accel_cap_pct=t.local_accel_cap_pct;
      if (imu_ok(f) && !(t.fault_mask&bit(Fault::ConfigInvalid))) s.flags|=512;
    }
    if (rtt && *rtt<65535) { s.validity|=128; s.rtt_ms=*rtt; }
  }
  if (s.subpage!=5 && !f.calibration) {
    if (out.admissible) s.flags|=4096;
    if (o.ffb_allowed && force.valid && !force.stop_requested) {
      s.flags|=8; s.validity|=4; s.ffb_permille=force.command_permille;
      if (s.ffb_permille) s.flags|=16;
    }
  }
  return s;
}
}
