#pragma once

#include "car_calibration_store.hpp"
#include "contracts/validation.hpp"
#include "imu/calibration.hpp"
#include <string_view>

namespace rc::car {
// The three signed raw axes giving vehicle X (front), Y (left), Z (up).
inline CalibrationContext imu_context(Fingerprint hardware, std::string_view axes) {
  CalibrationContext ctx{};
  if(axes.size()!=6 || hardware.bytes==Fingerprint{}.bytes) return ctx;
  imu::Transform rotation{};
  for(unsigned i=0;i<3;++i) {
    const char sign=axes[2*i], axis=axes[2*i+1];
    if((sign!='+' && sign!='-') || axis<'X' || axis>'Z') return ctx;
    rotation[3*i+axis-'X']=sign=='+' ? 1 : -1;
  }
  if(!imu::proper_rotation(rotation)) return ctx;
  ctx.current_identity=hardware;
  ctx.attested_transform=rotation;
  ctx.identity_attested=true;
  return ctx;
}

struct ImuFrame {
  std::optional<std::array<std::int16_t,6>> values{};
  std::uint64_t acquired_us{};
  bool fill(Telemetry& t, std::uint64_t now) const {
    t.validity&=~0x21u;
    t.imu_age_ms=0xffff;
    t.ax=t.ay=t.az=t.gx=t.gy=t.gz=0;
    if(!values || now<acquired_us || now-acquired_us>=15000) return false;
    const auto& v=*values;
    t.ax=v[0]; t.ay=v[1]; t.az=v[2]; t.gx=v[3]; t.gy=v[4]; t.gz=v[5];
    t.imu_age_ms=static_cast<std::uint16_t>((now-acquired_us)/1000);
    t.validity|=0x21u;
    return true;
  }
};

// Single worker owner. Only work() crosses a flash I/O boundary after load.
// The caller withdraws the whole session when the radio epoch or safety
// interlocks change, even if a write is already irreversible.
class ImuSession {
  static constexpr auto kind=CalibrationKind::Imu;
  using Phase=ImuPhase;
  using Reason=ImuReason;
  CarCalibrationStore& store_;
  const CalibrationContext context_;
  imu::Pipeline& pipeline_;
  imu::Calibration& engine_;
  std::optional<ImuCalRequest> last_{};
  std::optional<ImuCalStatus> reply_{};
  bool entered_{}, resolved_{}, closed_{};
  std::uint8_t flags_{};
  std::uint32_t revision_{}, next_revision_{};
  std::optional<CommitHandle> write_{};
  settings::Blob pending_{};
  std::uint64_t began_us_{}, action_us_{}, raw_us_{};
  ImuFrame frame_{};

  bool reload(const settings::Blob* expected=nullptr) {
    resolved_=false;
    flags_=0;
    revision_=0;
    frame_={};
    // Withdraw any previously installed record, including after failed writes.
    pipeline_.withdraw_calibration();
    const auto facts=store_.capture_imu_ram();
    if(!context_.identity_attested || !facts || !facts->marker.verified ||
       (facts->obstacles & (NotLoaded|LoadContractBroken|GlobalJob|LocalJob|
                             GlobalUncertain|LocalUncertain|InconsistentFacts)) ||
       facts->validity==RecordValidity::Ambiguous) return false;
    if(facts->qualified_record) {
      const auto& blob=facts->qualified_record->record;
      if(expected && !settings::equal(*expected,blob)) return false;
      const auto r=settings::CalibrationV1{}.decode_calibration(blob.view(),kind,context_);
      if(!r.value || facts->revision!=r.value->revision ||
         !pipeline_.calibration(std::get<ImuCalibrationV1>(r.value->payload),context_)) return false;
      flags_=1;
    } else {
      if(expected || (facts->validity==RecordValidity::Valid && !facts->marker.present)) return false;
      if(facts->marker.present) flags_=2;
    }
    revision_=facts->revision.value_or(0);
    next_revision_=facts->revision.value_or(facts->baseline.value_or(0))+1u;
    resolved_=true;
    return true;
  }
  void finish(Phase phase, Reason reason) {
    engine_.cancel();
    reply_->phase=phase;
    reply_->reason=reason;
    reply_->progress_pct=0;
    if(reply_->step==0 || reason==Reason::SaveFailed || write_) {
      reply_->record_flags=0;
      reply_->durable_revision=0;
    }
  }
  void reflect(imu::MeasurementStatus m) {
    reply_->step=m.step;
    reply_->phase=m.phase;
    reply_->reason=m.reason;
    reply_->progress_pct=m.progress_pct;
    reply_->accepted_faces=m.accepted_faces;
  }
  bool measuring() const {
    return reply_ && (reply_->phase==Phase::Wait || reply_->phase==Phase::Capturing ||
                      reply_->phase==Phase::Retry || reply_->phase==Phase::Review);
  }
  bool fresh(std::uint64_t now) const { return raw_us_ && now>=raw_us_ && now-raw_us_<15000; }

 public:
  ImuSession(CarCalibrationStore& store, CalibrationContext context,
             imu::Pipeline& pipeline, imu::Calibration& engine)
    :store_(store),context_(context),pipeline_(pipeline),engine_(engine) {}

  std::uint64_t last_raw_us() const { return raw_us_; }
  bool load() { return reload(); }
  ImuFrame frame() const { return frame_; }
  std::optional<ImuCalStatus> status() const { return reply_; }
  bool writing() const { return write_.has_value(); }

  void withdraw() {
    engine_.cancel();
    entered_=closed_=false;
    reply_.reset();
    last_.reset();
    // An operation already submitted to NVS must still be resolved locally.
  }

  void lost(imu::Error error) {
    frame_={};
    raw_us_=0;
    pipeline_.invalidate(error);
    if(measuring()) finish(Phase::Error,Reason::Sensor);
  }

  void tick(std::uint64_t now) {
    if(raw_us_ && !fresh(now)) lost(imu::Error::Stale);
    if(!reply_ || (!measuring() && reply_->phase!=Phase::Saving)) return;
    if(now<action_us_ || now<began_us_ || now-action_us_>=kServiceIdleMs*1000ull ||
       now-began_us_>=kServiceTotalMs*1000ull) {
      finish(Phase::Cancelled,Reason::Timeout);
      return;
    }
    if(reply_->phase==Phase::Capturing) reflect(engine_.tick(now,true));
  }

  void sample(const imu::RawSample& s,std::uint64_t now) {
    tick(now);
    const auto error=imu::sample_error(s);
    if(error!=imu::Error::None || !s.acquired_us || s.acquired_us<=raw_us_ ||
       s.acquired_us>now || now-s.acquired_us>=15000) {
      lost(error==imu::Error::None ? imu::Error::Gap : error);
      return;
    }
    raw_us_=s.acquired_us;
    if(measuring()) {
      if(reply_->phase==Phase::Capturing && s.acquired_us>=action_us_)
        reflect(engine_.feed(s,now));
      return;
    }
    if(!pipeline_.calibrated() || writing() || (reply_ && reply_->phase==Phase::Saving)) return;
    if(!pipeline_.attitude_initialized()) pipeline_.initialize_flat(s);
    else pipeline_.process(s);
    frame_={imu::diagnostic(pipeline_,now,0).wire_values,s.acquired_us};
  }

  // False = out of sequence or inappropriate for this step. Do not advance.
  bool request(const ImuCalRequest& r, std::uint64_t now) {
    tick(now);
    if(!valid_imu_request(r) || closed_) return false;
    const bool same=last_ && last_->transaction_id==r.transaction_id;
    if(same && last_->request_id==r.request_id) {
      if(last_->action!=r.action || last_->step!=r.step) finish(Phase::Error,Reason::InvalidRequest);
      return true;
    }
    if(!same) {
      if(entered_ || r.request_id!=1 || writing() ||
         (r.action!=ImuAction::Begin && r.action!=ImuAction::Query)) return false;
      last_=r;
      reply_=ImuCalStatus{r.transaction_id,r.request_id,r.step,Phase::RecordStatus,
                          Reason::None,0,0,flags_,revision_};
      entered_=r.action==ImuAction::Begin;
      if(!context_.identity_attested || !context_.attested_transform) {
        finish(Phase::Error,Reason::Interlock);
      } else if(!resolved_) {
        finish(Phase::Error,Reason::Sensor);
      } else if(entered_) {
        began_us_=action_us_=now;
        if(!fresh(now)) finish(Phase::Error,Reason::Sensor);
        else if(!engine_.start(*context_.attested_transform,context_.current_identity,true))
          finish(Phase::Error,Reason::Orientation);
        else {
          frame_={};
          pipeline_.invalidate(imu::Error::Warmup);
          reflect(engine_.status());
        }
      }
      return true;
    }
    if(!entered_ || r.request_id!=unsigned(last_->request_id)+1u) return false;
    switch(r.action) {
      case ImuAction::Capture:
        if(!measuring() || !fresh(now) || !engine_.capture(r.step,now)) return false;
        action_us_=now;
        reflect(engine_.status());
        break;
      case ImuAction::Save:
        if(reply_->phase!=Phase::Review || !fresh(now) || writing()) return false;
        action_us_=now;
        reply_->phase=Phase::Saving;
        reply_->record_flags=0;
        reply_->durable_revision=0;
        break;
      case ImuAction::Cancel:
        finish(Phase::Cancelled,Reason::None);
        closed_=true;
        break;
      case ImuAction::Exit:
        if(measuring() || reply_->phase==Phase::Saving) return false;
        closed_=true;
        break;
      case ImuAction::Query: break;
      default: return false;
    }
    last_=r;
    reply_->request_id=r.request_id;
    return true;
  }

  // Recheck the interlock after publication of SAVING, before launching any
  // write. Once launched, a lost session cannot publish its completion.
  void work(std::uint64_t now) {
    tick(now);
    if(!write_) {
      if(!reply_ || reply_->phase!=Phase::Saving) return;
      const auto candidate=engine_.candidate();
      if(!fresh(now) || !candidate) { finish(Phase::Error,Reason::Sensor); return; }
      const auto encoded=settings::CalibrationV1{}.encode_calibration(
        CalibrationRecord{kind,next_revision_,*candidate},context_,
        {pending_.bytes.data(),pending_.bytes.size()});
      if(!encoded.value) { finish(Phase::Error,Reason::SaveFailed); return; }
      pending_.size=*encoded.value;
      write_=store_.request_commit(kind,pending_.view()).value;
      if(!write_) { finish(Phase::Error,Reason::SaveFailed); return; }
      raw_us_=0;
      frame_={};
      pipeline_.withdraw_calibration();
      resolved_=false;
      flags_=0;
    }
    store_.work();
    const auto result=store_.poll(*write_);
    if(result.state==CommitState::Pending) return;
    write_.reset();
    const bool verified=result.state==CommitState::Verified &&
      result.verified_revision==next_revision_ && reload(&pending_);
    if(!reply_ || reply_->phase!=Phase::Saving) return;
    engine_.cancel();
    if(!verified) { finish(Phase::Error,Reason::SaveFailed); return; }
    reply_->phase=Phase::Committed;
    reply_->durable_revision=revision_;
    reply_->record_flags=1;
  }
};
} // namespace rc::car
