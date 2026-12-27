#pragma once

#include "contracts/validation.hpp"

#include <optional>

namespace rc::station {

// Station only. The car owns every measurement and the durable record. The
// radio runtime validates the active tuple and prioritises neutral COMMAND,
// STOP and DISARM over the service request returned by request().
class ImuWizard {
  using Action = contracts::ImuAction;
  using Phase = contracts::ImuPhase;
  using Request = contracts::ImuCalRequest;
  using Status = contracts::ImuCalStatus;
  using Session = contracts::SessionIdentity;
  using Time = std::uint32_t;

public:
  void context(Time now, Session session, bool allowed, bool neutral, std::uint32_t random_id) {
    context_ms_ = now;
    if (!same(session_, session)) invalidate();
    session_ = session;
    entropy_ = random_id;
    permitted_ = allowed && neutral && session.valid && session.station_nonce &&
                 session.car_epoch && !same(session, retired_);
    if (!permitted_) invalidate();
  }

  void tick(Time now, bool local_ok) {
    if (!local_ok || !permitted_ || context_ms_ != now || reset_) {
      invalidate();
      return;
    }
    if (!neutral_) {
      neutral_ = true;
      neutral_since_ = now;
    }
    if (active_ && expired(now)) invalidate();
  }

  bool active() const { return active_; }
  bool visible() const { return active_ || unknown_; }
  bool may_open(Time now) const {
    return !visible() && !reset_ && permitted_ && context_ms_ == now && neutral_ &&
           now - neutral_since_ >= 500;
  }
  bool open(Time now) {
    if (!may_open(now)) return false;
    active_ = true;
    started_ = activity_ = prompt_ = now;
    step_ = 1;
    return true;
  }

  // Never send EXIT/CANCEL ahead of an emergency. DISARM and a new tuple
  // invalidate the draft on the vehicle, even if a service packet was lost.
  void close() {
    if (active_) {
      retired_ = session_;
      reset_ = true;
      permitted_ = false;
    }
    active_ = unknown_ = sent_ = neutral_ = false;
    request_ = {};
    status_ = {};
    step_ = 0;
  }
  void invalidate() {
    neutral_ = false;
    if (active_) {
      close();
      unknown_ = true;
    }
  }
  bool take_reset() {
    const bool reset = reset_;
    reset_ = false;
    return reset;
  }

  // Only fresh, distinct operator edges reach this point. A double click
  // cannot accept a newly presented prompt or cross a capture boundary.
  void confirm(Time now, bool query = false) {
    if (!active_ || expired(now) || now - prompt_ < 300) return;
    Action action{};
    if (!request_.request_id) {
      if (!entropy_ || entropy_ == previous_tx_) return;
      previous_tx_ = entropy_;
      request_.transaction_id = entropy_;
      if (query) step_ = 0;
      action = query ? Action::Query : Action::Begin;
    } else {
      if (query) return;
      switch (status_.phase) {
        case Phase::Wait:
        case Phase::Retry: action = Action::Capture; break;
        case Phase::Review: action = Action::Save; break;
        case Phase::Committed:
        case Phase::RecordStatus:
        case Phase::Cancelled:
        case Phase::Error: close(); return;
        default: return;
      }
    }
    if (request_.request_id == 65535) { invalidate(); return; }
    ++request_.request_id;
    request_.action = action;
    request_.step = step_;
    activity_ = freshness_ = prompt_ = now;
    status_ = {};
    sent_ = false;
  }

  std::optional<Request> request(Time now) {
    if (active_ && (expired(now) || now - context_ms_ >= 50)) invalidate();
    if (!active_ || !request_.request_id || status_.request_id ||
        (sent_ && now - last_send_ < 100)) return std::nullopt;
    sent_ = true;
    last_send_ = now;
    return request_;
  }

  bool receive(const Status& s, Time received) {
    using namespace contracts;
    if (!active_ || !sent_ || expired(received) ||
        sequence_newer(freshness_, received) || sequence_newer(last_send_, received) ||
        s.transaction_id != request_.transaction_id || s.request_id != request_.request_id ||
        !valid_imu_status(s) || !matches(s)) return false;
    if (status_.phase != s.phase) prompt_ = received;
    status_ = s;
    step_ = s.step;
    freshness_ = received;
    return true;
  }

  void project(contracts::Snapshot& out, Time now) const {
    // Also scrub a reused buffer. An interrupted or superseded request must
    // never retain even the previous "record valid" bit.
    out.imu_cal_transaction = out.imu_cal_revision = 0;
    out.imu_cal_request = 0;
    out.imu_cal_phase = Phase::Absent;
    out.imu_cal_reason = contracts::ImuReason::None;
    out.imu_cal_progress_pct = out.imu_cal_faces = 0;
    out.imu_cal_record_flags = out.imu_cal_valid = 0;
    if (out.page == 5 && out.subpage == 5) {
      out.subpage = out.ui_mode = 0;
      out.calibration_step = out.calibration_total = 0;
    }
    if (!visible()) return;
    out.calibration_step = out.calibration_total = 0;
    out.page = out.subpage = 5;
    out.ui_mode = 2;
    out.selection = 2;
    if (!active_ || expired(now)) {
      out.selection = 255;  // interrupted, status and result unknown
      return;
    }
    out.calibration_step = step_;
    out.calibration_total = step_ ? 10 : 0;
    if (!status_.request_id) {
      if (request_.request_id && step_) out.selection = 255; // awaiting reply
      return;
    }
    out.imu_cal_transaction = status_.transaction_id;
    out.imu_cal_revision = status_.durable_revision;
    out.imu_cal_request = status_.request_id;
    out.imu_cal_phase = status_.phase;
    out.imu_cal_reason = status_.reason;
    out.imu_cal_progress_pct = status_.progress_pct;
    out.imu_cal_faces = status_.accepted_faces;
    out.imu_cal_record_flags = status_.record_flags;
    out.imu_cal_valid = status_.record_flags & 1;
  }

private:
  static bool same(Session a, Session b) {
    return a.valid && b.valid && a.station_nonce == b.station_nonce && a.car_epoch == b.car_epoch;
  }
  bool expired(Time now) const {
    return now - started_ >= contracts::kServiceTotalMs ||
           now - activity_ >= contracts::kServiceIdleMs ||
           (request_.request_id && now - freshness_ >= contracts::kImuStatusTimeoutMs);
  }
  bool matches(const Status& s) const {
    const auto phase = s.phase;
    const auto old = status_.phase;
    if (old != Phase::Absent && old != Phase::Capturing && old != Phase::Saving) {
      // Only a repeated final reply can refresh it. Never "uncommit" a save,
      // advance a WAIT or reinterpret the revision without a new request.
      if ((old == Phase::Wait || old == Phase::Retry || old == Phase::Review) &&
          (phase == Phase::Error || phase == Phase::Cancelled)) return s.step == step_;
      return old == phase && s.step == step_ && s.reason == status_.reason &&
             s.record_flags == status_.record_flags && s.durable_revision == status_.durable_revision;
    }
    if (phase == Phase::Error || phase == Phase::Cancelled) return s.step == request_.step;
    switch (request_.action) {
      case Action::Query: return phase == Phase::RecordStatus;
      case Action::Begin: return phase == Phase::Wait && s.step == 2;
      case Action::Capture:
        if (phase == Phase::Capturing || phase == Phase::Retry)
          return s.step == request_.step;
        return s.step == request_.step + 1 &&
               phase == (s.step == 10 ? Phase::Review : Phase::Wait);
      case Action::Save: return phase == Phase::Saving || phase == Phase::Committed;
      default: return false;
    }
  }

  Session session_{}, retired_{};
  Request request_{};
  Status status_{};
  std::uint32_t entropy_{}, previous_tx_{};
  Time context_ms_{}, neutral_since_{}, started_{}, activity_{}, prompt_{}, freshness_{}, last_send_{};
  std::uint8_t step_{};
  bool permitted_{}, neutral_{}, active_{}, unknown_{}, sent_{}, reset_{};
};

}  // namespace rc::station
