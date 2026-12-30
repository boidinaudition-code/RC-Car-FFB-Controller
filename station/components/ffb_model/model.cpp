#include "ffb_model/model.hpp"
#include "contracts/parameters.hpp"
#include <algorithm>
#include <cmath>

namespace rc::ffb {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp(double x, double lo, double hi) { return std::clamp(x, lo, hi); }
double low(double y, double x, double hz, double dt) {
  return y + (1 - std::exp(-2*kPi*hz*dt))*(x-y);
}
double slew(double y, double x, double rate, double dt) {
  return y + clamp(x-y, -rate*dt, rate*dt);
}
bool valid_settings(const contracts::ProfileSettings& p) {
  return contracts::valid_parameter_value(1,p.gain_pct)
    && contracts::valid_parameter_value(5,p.center_pct)
    && contracts::valid_parameter_value(6,p.damping_pct)
    && contracts::valid_parameter_value(7,p.lateral_pct)
    && contracts::valid_parameter_value(8,p.yaw_pct)
    && contracts::valid_parameter_value(9,p.road_pct);
}
}
Coefficients coefficients(const contracts::ProfileSettings& p) {
  // Relative contributions to the native spring. The G29 itself supplies
  // the angle dependency. A pure 100% centering effect spans the full gain.
  return {{.01*p.center_pct,.005*p.damping_pct,.006*p.lateral_pct,
           .003*p.yaw_pct,.0015*p.road_pct}};
}
double blend(double source, double target, std::uint32_t elapsed_ms) {
  return source+(target-source)*std::min(1.,elapsed_ms/500.);
}
double live_ramp(double previous, double target, double limit, double dt, bool stop) {
  if (stop) return 0;
  previous=clamp(previous,-limit,limit); target=clamp(target,-limit,limit);
  if (previous*target<0) return 0;
  if (std::abs(target)<=std::abs(previous)) return target;
  return std::copysign(std::min(std::abs(target),std::abs(previous)+.05*dt),target);
}
void Model::reset() { *this = Model{envelope_}; }
bool Model::begin_transition(const contracts::ProfileSettings& target, std::uint32_t now_ms, bool qualified) {
  if (!qualified || envelope_!=Envelope::LiveV4 || !initialized_ || transitioning_
      || now_ms!=time_ms_ || !valid_settings(target)) return false;
  transition_source_=coefficients(previous_settings_); transition_target_=target;
  transition_ms_=now_ms; transitioning_=true;
  return true;
}
contracts::FfbOutput Model::step(const contracts::FfbInput& i) {
  Input in;
  in.now_ms=i.now_ms; in.rx_age_ms=i.rx_age_ms; in.imu_age_ms=i.imu_age_ms;
  in.x=i.wheel.steering_permille/1000.; in.ax_m_s2=i.imu.ax_m_s2;
  in.ay_m_s2=i.imu.ay_m_s2; in.az_m_s2=i.imu.az_m_s2; in.yaw_rad_s=i.imu.gz_rad_s;
  in.allowed=i.allowed; in.input_valid=i.wheel.valid;
  in.imu_valid=i.rx_valid && i.imu_age_valid && i.imu.valid
    && std::isfinite(i.imu.gx_rad_s) && std::isfinite(i.imu.gy_rad_s);
  in.settings=i.settings; in.cap_permille=i.cap_permille;
  return step(in);
}
contracts::FfbOutput Model::step(const Input& i) {
  // OFF prioritaire même si temps/configuration sont invalides.
  if (!i.allowed) { reset(); return {0,true,false,true}; }
  if (!i.input_valid || !i.imu_valid || !valid_settings(i.settings)
      || i.cap_permille>1000
      || !std::isfinite(i.x) || std::abs(i.x)>1
      || !std::isfinite(i.ax_m_s2) || !std::isfinite(i.ay_m_s2)
      || !std::isfinite(i.az_m_s2) || !std::isfinite(i.yaw_rad_s)
      || i.rx_age_ms>=150 || i.imu_age_ms>=30) {
    reset(); return {0,false,false,true};
  }
  const int limit_i=i.cap_permille*i.settings.gain_pct/100;
  const double limit=limit_i/1000.;
  trace_={}; trace_.limit_permille=limit_i;
  if (!initialized_) {
    initialized_=true; time_ms_=i.now_ms; prev_x_=i.x; base_z_=i.az_m_s2;
    previous_settings_=i.settings;
    return {0,true,false,false};
  }
  const std::uint32_t dt_ms=i.now_ms-time_ms_; // wrap u32 défini
  if (dt_ms<1 || dt_ms>30) {
    reset(); trace_.limit_permille=limit_i; return {0,false,false,true};
  }
  const double dt=dt_ms/1000.;
  velocity_=low(velocity_,clamp((i.x-prev_x_)/dt,-4,4),12,dt);
  ax_=low(ax_,i.ax_m_s2,10,dt); ay_=low(ay_,i.ay_m_s2,10,dt);
  yaw_=low(yaw_,i.yaw_rad_s,10,dt);
  base_z_=low(base_z_,i.az_m_s2,5,dt); road_=low(road_,i.az_m_s2-base_z_,12,dt);
  if (!std::isfinite(velocity_) || !std::isfinite(ax_) || !std::isfinite(ay_)
      || !std::isfinite(yaw_) || !std::isfinite(base_z_) || !std::isfinite(road_)) {
    reset(); return {0,false,false,true};
  }
  const auto age=i.rx_age_ms+i.imu_age_ms;
  const double freshness=clamp((100.-age)/60.,0,1), motion=std::hypot(ax_,ay_);
  if (age<=40) {
    if (!active_) {
      on_ms_=(motion>=.65 || std::abs(yaw_)>=.22)?on_ms_+dt_ms:0;
      if (on_ms_>=60) { active_=true; off_ms_=0; }
    } else {
      off_ms_=(motion<=.35 && std::abs(yaw_)<=.12)?off_ms_+dt_ms:0;
      if (off_ms_>=300) { active_=false; on_ms_=0; }
    }
  } else { active_=false; on_ms_=0; off_ms_=0; }
  gate_=slew(gate_,active_?1:0,active_?1/.15:1/.35,dt);
  auto k=coefficients(i.settings);
  const bool live_transition=transitioning_;
  if (transitioning_) {
    const auto target=coefficients(transition_target_);
    // Une édition concurrente des effets n'est jamais un nouveau switch implicite.
    if (k!=target) { reset(); return {0,false,false,true}; }
    const std::uint32_t elapsed=i.now_ms-transition_ms_;
    for (std::size_t n=0;n<k.size();++n) k[n]=blend(transition_source_[n],target[n],elapsed);
    if (elapsed>=500) transitioning_=false;
  }
  if (envelope_==Envelope::LiveV4 && i.settings.gain_pct>previous_settings_.gain_pct)
    gain_ramping_=true;
  previous_settings_=i.settings;
  trace_.center=i.x==0 ? 0 : -std::copysign(k[0],i.x);
  trace_.damp=-k[1]*clamp(velocity_/4,-1,1);
  trace_.lateral=-k[2]*clamp(ay_/5,-1,1);
  trace_.yaw=-k[3]*clamp(yaw_/3,-1,1);
  trace_.road=clamp(k[4]*clamp(road_/5,-1,1),-.25,.25);
  trace_.dynamic=clamp(gate_*freshness*(trace_.lateral+trace_.yaw+trace_.road),-.6,.6);
  if (trace_.dynamic*velocity_>0)
    trace_.dynamic*=1-clamp((std::abs(velocity_)-.5)/1.5,0,1);
  trace_.raw=trace_.center+trace_.damp+trace_.dynamic;
  // Gain multiplies the mix, including the IMU. The spring never assists
  // a turn and no effect is kept at the centre.
  const double target=i.x*trace_.raw<0 ? limit*clamp(trace_.raw,-1.,1.) : 0.;
  if (live_transition || gain_ramping_) {
    u_=live_ramp(u_,target,limit,dt);
    if (!live_transition && u_==target) gain_ramping_=false;
  } else {
    double previous=clamp(u_,-limit,limit);
    if (previous*target<=0) previous=0;
    else if (std::abs(previous)>std::abs(target)) previous=target;
    u_=clamp(slew(previous,target,1.5,dt),-limit,limit);
  }
  trace_.gate=gate_; trace_.freshness=freshness; trace_.continuous=u_;
  trace_.velocity_s_inv=velocity_; trace_.active=active_;
  time_ms_=i.now_ms; prev_x_=i.x;
  // Ne jamais réinjecter l'entier quantifié dans l'accumulateur continu.
  const auto command=std::clamp(static_cast<int>(std::round(u_*1000)),-limit_i,limit_i);
  return {static_cast<std::int16_t>(command),true,std::abs(trace_.raw)>1.,false};
}
} // namespace rc::ffb
