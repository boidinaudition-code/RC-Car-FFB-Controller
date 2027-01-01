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
contracts::FfbOutput Model::step(const contracts::FfbInput& i, bool boost, int roll_ddeg, unsigned blend_ms) {
  Input in;
  in.boost=boost; in.blend_ms=blend_ms; in.roll_ddeg=roll_ddeg;
  in.now_ms=i.now_ms; in.rx_age_ms=i.rx_age_ms; in.imu_age_ms=i.imu_age_ms;
  in.x=i.wheel.steering_permille/1000.; in.ax_m_s2=i.imu.ax_m_s2;
  in.ay_m_s2=i.imu.ay_m_s2; in.az_m_s2=i.imu.az_m_s2; in.yaw_rad_s=i.imu.gz_rad_s;
  in.roll_rate_rad_s=i.imu.gx_rad_s;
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
      || i.cap_permille>1000 || i.roll_ddeg < -900 || i.roll_ddeg > 900
      || !std::isfinite(i.x) || std::abs(i.x)>1
      || !std::isfinite(i.ax_m_s2) || !std::isfinite(i.ay_m_s2)
      || !std::isfinite(i.az_m_s2) || !std::isfinite(i.yaw_rad_s) || !std::isfinite(i.roll_rate_rad_s)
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
  const double hz=i.boost ? 20. : 10.;
  ax_=low(ax_,i.ax_m_s2,hz,dt); ay_=low(ay_,i.ay_m_s2,hz,dt);
  yaw_=low(yaw_,i.yaw_rad_s,hz,dt);
  base_z_=low(base_z_,i.az_m_s2,5,dt); road_=low(road_,i.az_m_s2-base_z_,i.boost?22.:12.,dt);
  if (!std::isfinite(velocity_) || !std::isfinite(ax_) || !std::isfinite(ay_)
      || !std::isfinite(yaw_) || !std::isfinite(base_z_) || !std::isfinite(road_)) {
    reset(); return {0,false,false,true};
  }
  const auto age=i.rx_age_ms+i.imu_age_ms;
  const double freshness=clamp((100.-age)/60.,0,1), motion=std::hypot(ax_,ay_);
  if (age<=40) {
    if (!active_) {
      on_ms_=(motion>=(i.boost?.38:.65) || std::abs(yaw_)>=(i.boost?.12:.22))?on_ms_+dt_ms:0;
      if (on_ms_>=(i.boost?20u:60u)) { active_=true; off_ms_=0; }
    } else {
      off_ms_=(motion<=(i.boost?.24:.35) && std::abs(yaw_)<=(i.boost?.08:.12))?off_ms_+dt_ms:0;
      if (off_ms_>=(i.boost?180u:300u)) { active_=false; on_ms_=0; }
    }
  } else { active_=false; on_ms_=0; off_ms_=0; }
  const double duration=i.boost ? (active_?.040:.100) : (active_?.15:.35);
  gate_=slew(gate_,active_?1:0,1/duration,dt);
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
  trace_.reference=trace_.dynamic;
  if (i.boost) {
    // x left positive. With Y pointing left, a right bank is positive.
    // Pitch/yaw and gravitation are separated on D1. Retain the bank when
    // motion stops. Use the measured bank for polarity, never the rate alone.
    // Lead only into a growing bank, cap it at 2.5 deg and fade on stale data.
    const double bank=.1*i.roll_ddeg;
    const double rate=i.roll_rate_rad_s*(180./kPi);
    const double lead=bank*rate>0 && std::abs(bank)>.3 && age<=25 ?
        clamp(.025*(std::abs(rate)-3.),0.,2.5) : 0.;
    const double roll=std::copysign(clamp((std::abs(bank)+lead-.5)/8.,0,1),bank);
    trace_.roll=k[2]*(1./.6)*roll;
    // Keep the original motion gate on lateral and yaw. A purely vertical
    // bump must be able to pass on its own. Subtract the small Z noise floor.
    const double z=std::copysign(std::max(0.,std::abs(road_)-.14),road_);
    trace_.road=k[4]*clamp(z/5,-1,1);
    const double drive=8*(gate_*(trace_.lateral+trace_.yaw)+trace_.road);
    // Lateral and yaw can still point the other way while the chassis
    // banks. Blend toward a 65% roll floor by 4 deg of actual bank.
    // No floor with the lateral control at zero or without real bank.
    const double weight=clamp((std::abs(bank)-.5)/3.5,0.,1.)*clamp(k[2]/.06,0.,1.);
    const double opposing=trace_.roll*drive<0 && std::abs(drive)>.35*std::abs(trace_.roll) ?
        drive*(1.-weight)-weight*.35*trace_.roll : drive;
    constexpr double imu_scale=5.;
    const double sample=trace_.roll+opposing;
    trace_.reference=freshness*clamp(sample,-1.,1.);
    trace_.dynamic=freshness*clamp(imu_scale*sample,-1.,1.);
  }
  // A fast-moving rim can suppress a bank momentarily. Preserve its sign
  // for the turn latch only, never for the actual effort calculation.
  // Ignore a residual too small to overcome the centring spring when
  // steering. A low resting bias must not reserve an excursion forever.
  const double threshold=std::max(.015,k[0]);
  trace_.imu_direction=(trace_.dynamic>threshold)-(trace_.dynamic<-threshold);
  if (trace_.dynamic*velocity_>0) {
    const double attenuation=1-clamp((std::abs(velocity_)-.5)/1.5,0,1);
    trace_.dynamic*=attenuation;
    trace_.reference*=attenuation;
  }
  const double applied=trace_.dynamic*std::min(300u,i.blend_ms)/300.;
  trace_.raw=trace_.center+trace_.damp+applied;
  // Only an actual P3 IMU contribution can cross neutral. The driver
  // checks the latest HID position against a bounded spring target.
  const bool toward_effect=i.boost && trace_.raw*applied>0 &&
      std::abs(applied)>.015 && (i.x==0 || (trace_.center+applied)*trace_.raw>0);
  const double target=(i.x*trace_.raw<0 || toward_effect) ?
      limit*clamp(trace_.raw,-1.,1.) : 0.;
  if (live_transition || gain_ramping_) {
    u_=live_ramp(u_,target,limit,dt);
    if (!live_transition && u_==target) gain_ramping_=false;
  } else {
    double previous=clamp(u_,-limit,limit);
    if (previous*target<=0) previous=0;
    else if (std::abs(previous)>std::abs(target)) previous=target;
    // Ramp only the P3 sensor contribution faster. Retain the old rate
    // for the static spring, and cap a delayed tick to 10 ms of rise.
    u_=clamp(toward_effect ? slew(previous,target,double(kImuRise),std::min(dt,.010))
                          : slew(previous,target,1.5,dt),-limit,limit);
  }
  trace_.gate=gate_; trace_.freshness=freshness; trace_.continuous=u_;
  trace_.velocity_s_inv=velocity_; trace_.active=active_;
  time_ms_=i.now_ms; prev_x_=i.x;
  // Ne jamais réinjecter l'entier quantifié dans l'accumulateur continu.
  const auto command=std::clamp(static_cast<int>(std::round(u_*1000)),-limit_i,limit_i);
  return {static_cast<std::int16_t>(command),true,std::abs(trace_.raw)>1.,false};
}
} // namespace rc::ffb
