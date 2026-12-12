#pragma once
#include "contracts/types.hpp"
namespace rc::contracts {
// Domaines structurels seulement. Ne décide ni corrélation, ni état, ni autorisation.
constexpr bool valid_imu_request(const ImuCalRequest& r) {
  if (!r.transaction_id || !r.request_id) return false;
  switch(r.action) {
    case ImuAction::Begin: return r.step==1 && r.request_id==1;
    case ImuAction::Capture: return r.step>=2 && r.step<=9;
    case ImuAction::Save: return r.step==10;
    case ImuAction::Cancel: case ImuAction::Exit: case ImuAction::Query: return r.step==0;
  }
  return false;
}
constexpr bool valid_imu_status(const ImuCalStatus& s) {
  if (!s.transaction_id || !s.request_id || s.record_flags>2 || s.progress_pct>100 || s.step>10) return false;
  const auto step=s.step;
  const auto n=step<2 ? 0 : (step>8 ? 6 : step-2);
  const auto faces=(1u<<n)-1;
  if(s.accepted_faces!=faces) return false;
  const auto reason=s.reason;
  switch(s.phase) {
    case ImuPhase::Wait: case ImuPhase::Capturing:
      return step>=2 && step<=9 && reason==ImuReason::None && (s.phase==ImuPhase::Capturing || s.progress_pct==0);
    case ImuPhase::Retry:
      return step>=2 && step<=9 && s.progress_pct==0 &&
        (reason==ImuReason::Moving || reason==ImuReason::Sensor || reason==ImuReason::Orientation || (reason==ImuReason::WrongFace && step<=7));
    case ImuPhase::Review: case ImuPhase::Saving: case ImuPhase::Committed:
      return step==10 && reason==ImuReason::None && s.progress_pct==100 &&
        (s.phase!=ImuPhase::Committed || s.record_flags==1);
    case ImuPhase::Cancelled:
      return step>=1 && s.progress_pct==0 && (reason==ImuReason::None || reason==ImuReason::Interlock || reason==ImuReason::Timeout || reason==ImuReason::Link);
    case ImuPhase::Error:
      if(s.progress_pct) return false;
      if(step==0) return s.record_flags==0 && s.durable_revision==0 &&
        (reason==ImuReason::Sensor || reason==ImuReason::Interlock || reason==ImuReason::Busy || reason==ImuReason::InvalidRequest);
      return reason==ImuReason::Sensor || reason==ImuReason::Orientation || reason==ImuReason::Interlock || reason==ImuReason::Timeout ||
        (reason==ImuReason::SaveFailed && step==10) || reason==ImuReason::Busy || reason==ImuReason::Link || reason==ImuReason::InvalidRequest;
    case ImuPhase::RecordStatus: return step==0 && reason==ImuReason::None && s.progress_pct==0;
    case ImuPhase::Absent: return false; // UART seulement, projection toute à zéro
  }
  return false;
}
} // namespace rc::contracts
