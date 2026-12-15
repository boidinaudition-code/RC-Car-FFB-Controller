#pragma once
#include "car_calibration_store.hpp"
#include "imu/service.hpp"
#include "wire/observation.hpp"

namespace rc::car {
// Single vehicle cycle owner, after safety; no transmitter and no safety inputs.
class NoticeSource {
 public:
  explicit NoticeSource(std::uint64_t boot):boot_(boot) {}
  std::optional<wire::RadioObservation> observe(const wire::RadioObservation& request,
      std::uint64_t received_us,std::uint64_t now_us,const imu::Service& service,
      const CarCalibrationStore& store) {
    const auto* probe=std::get_if<RadioProbe>(&request.payload);
    if(!boot_ || !probe || request.header.type!=wire::kRadioProbe || generation_==UINT32_MAX) return {};
    auto verdict=ImuNotice::Unknown;
    const auto raw=service.raw_observation(now_us);
    if(raw.observed_us && *raw.observed_us>received_us && *raw.observed_us<=now_us && now_us-received_us<150000) {
      if(raw.state==imu::RawState::Lost) verdict=ImuNotice::SensorFault;
      else if(raw.state==imu::RawState::Responding && raw.acquired_us && *raw.acquired_us>received_us) {
        const auto f=store.capture_imu_ram();
        // Negative proof from an uncontested initial journal selection; never
        // interpret a busy cache, invalidation marker or I/O error as absence.
        if(f && negative_calibration(*f))
          verdict=ImuNotice::CalibrationRequired;
      }
    }
    return wire::RadioObservation{{wire::kCarNotice,request.header.station_nonce,boot_,probe->token},
      CarNotice{2,probe->cyd_epoch,probe->token,++generation_,verdict}};
  }
 private:
  static bool negative_calibration(const RamFacts& f) {
    if(f.kind!=CalibrationKind::Imu || f.origin!=ReadOrigin::InitialLoad || f.has_accepted_operation ||
       f.supplied.invalidation_marker || !f.effective.identity_attested || !f.effective.attested_transform ||
       !settings::valid_transform(*f.effective.attested_transform)) return false;
    // Identity rejection is meaningful only with independently attested context.
    const unsigned allowed=SelectionNotValid | (f.cause==Reject::Identity?unsigned(ContextNotAttested):0u);
    if(f.obstacles & ~allowed) return false;
    if(f.validity==RecordValidity::Absent) return true;
    if(f.validity!=RecordValidity::Invalid) return false;
    switch(f.cause) {
      case Reject::Length: case Reject::Magic: case Reject::Version: case Reject::Type:
      case Reject::Reserved: case Reject::Crc: case Reject::Value: case Reject::Identity: return true;
      default: return false;
    }
  }
  const std::uint64_t boot_;
  std::uint32_t generation_{};
};
}
