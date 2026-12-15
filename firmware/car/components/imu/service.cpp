#include "imu/service.hpp"
#include <algorithm>

namespace rc::imu {
namespace {
RawObservation acquisition_fault(Error error, std::uint64_t now) {
  switch(error) {
    case Error::Io: case Error::Timeout: case Error::Fifo: case Error::Gap:
    case Error::Saturation: case Error::Nonfinite:
      return {RawState::Lost,now,{},error};
    default: return {RawState::Unknown,now,{},error};
  }
}
LogSample log_sample(const Diagnostic& d) {
  LogSample out{};
  out.age_ms=d.reading.age_ms;
  out.fifo_overruns=d.fifo_overruns;
  if(d.wire_values) {
    const auto& v=*d.wire_values;
    out.valid=true;
    out.ax_cms2=v[0];out.ay_cms2=v[1];out.az_cms2=v[2];
    out.gx_ddeg_s=v[3];out.gy_ddeg_s=v[4];out.gz_ddeg_s=v[5];
  }
  return out;
}
}
void Service::invalidate(Error error, std::uint64_t now) {
  reject_through_us_=std::max({now,reject_through_us_.value_or(0),last_us_.value_or(0)});
  last_us_.reset();raw_norm_.reset();pipeline_.invalidate(error);
}
bool Service::expire(std::uint64_t now) {
  if(!last_us_ || (now>=*last_us_ && now-*last_us_<15000))return false;
  raw_={now<*last_us_?RawState::Unknown:RawState::Lost,
        now<*last_us_?now:*last_us_+15000,{},Error::Stale};
  invalidate(Error::Stale,now);
  // A new fault revokes REVIEW; captures in progress retain their existing RETRY path.
  if(measurement_.status().phase==contracts::ImuPhase::Review)measurement_.cancel();
  return true;
}
Error Service::configure(std::uint64_t now) {
  const auto error=driver_.configure();
  raw_=acquisition_fault(error,now);
  invalidate(error==Error::None?Error::Calibration:error,now);
  measurement_.tick(now,false);
  capture_.cancel();
  return error;
}
void Service::tick(std::uint64_t now, bool isolated) {
  expire(now);
  measurement_.tick(now,isolated);
  if(!isolated)capture_.cancel();
}
Error Service::acquire(const RawSample& timing, std::uint64_t now, bool isolated) {
  tick(now,isolated);
  RawSample sample{};
  const bool was_configured=driver_.configured();
  const auto error=driver_.read_pair(timing,sample);
  if(error==Error::Stale)return error; // FIFO not yet holding a pair; tick already checked expiry.
  if(error!=Error::None || sample.acquired_us>now || now-sample.acquired_us>=15000 ||
     (reject_through_us_&&sample.acquired_us<=*reject_through_us_)) {
    const auto fault=error==Error::None?Error::Stale:error;
    // An unconfigured retry is not a new acquisition and cannot erase a loss.
    if(error!=Error::Configuration||was_configured)raw_=acquisition_fault(fault,now);
    invalidate(fault,now);
    // Never pass a partially read or stale pair to the CYD measurement engine.
    measurement_.tick(now,false);
    return fault;
  }
  last_us_=sample.acquired_us;
  raw_={RawState::Responding,now,sample.acquired_us,Error::None};
  raw_norm_=norm(sample.accel);
  if(isolated)measurement_.feed(sample,now);
  if(pipeline_.attitude_initialized())pipeline_.process(sample);
  else pipeline_.initialize_flat(sample);
  return Error::None;
}
RawObservation Service::raw_observation(std::uint64_t now) const {
  if(raw_.acquired_us && (now<*raw_.acquired_us || now-*raw_.acquired_us>=15000))return {};
  if(raw_.observed_us&&now<*raw_.observed_us)return {};
  return raw_;
}
Status Service::imu_status(std::uint64_t now) {
  expire(now);
  const auto d=diagnostic(pipeline_,now,driver_.overruns());
  return {driver_.identity(),driver_.configured(),pipeline_.calibrated(),
          pipeline_.attitude_initialized(),208,pipeline_.observed_odr_hz(),raw_norm_,
          pipeline_.transform(),pipeline_.raw_accel_bias_m_s2(),pipeline_.raw_gyro_bias_rad_s(),
          d.reading.error,log_sample(d)};
}
bool Service::capture_imu(std::uint64_t now, unsigned seconds, bool isolated) {
  return capture_.begin(now,seconds,isolated);
}
std::optional<LogSample> Service::capture_sample(std::uint64_t now, bool isolated) {
  tick(now,isolated);
  const auto d=capture_.take(pipeline_,now,driver_.overruns(),isolated);
  return d?std::optional<LogSample>(log_sample(*d)):std::nullopt;
}
bool Service::imu_ready(std::uint64_t now, bool isolated) {
  expire(now);
  return !isolated && driver_.configured() && diagnostic(pipeline_,now,driver_.overruns()).wire_values.has_value();
}
} // namespace rc::imu
