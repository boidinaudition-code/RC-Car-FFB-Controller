#pragma once

#include "g29_input/g29_input.hpp"
#include "proto_control.hpp"
#include "usb_runtime.hpp"

namespace rc::pilot {
using namespace contracts;
inline constexpr unsigned kHidMaxAgeMs = 100;
inline constexpr unsigned kNeutralMs = 500;

enum class HidStatus { Missing, Identity, Malformed, Overflow, Stale, Epoch, Gap, Observed };
struct HidObservation {
  HidStatus status{HidStatus::Missing};
  std::optional<g29::RawReport> raw{};
  bool distinct{};
  unsigned buttons_seen{}, released_in_lot{};
};

// This cursor tracks reports supplied by the transport, not control cycles.
// A producer may supply a count of received reports, never a guessed HID sequence.
class HidCursor {
 public:
  HidObservation inspect(const usb::UsbRuntimeSnapshot& u, unsigned now, bool count_known) {
    const auto reject = [this](HidStatus status) {
      usable_ = false;
      return HidObservation{status, {}, false};
    };
    if (!u.interface_claimed || !u.usb_epoch || u.state != usb::UsbHostState::NativeReady) {
      if (u.state == usb::UsbHostState::ConnectedCompat) return reject(HidStatus::Identity);
      return reject(HidStatus::Missing);
    }
    if (u.device.vid != g29::kVendorLogitech || u.device.pid != g29::kPidNative ||
        (u.device.bcd_device != g29::kBcdNative && u.device.bcd_device != 0x6401) ||
        !u.device.has_interface_0 || u.device.in_ep != g29::kEndpointIn || u.device.in_mps != 16)
      return reject(HidStatus::Identity);
    if (u.hid_dropped) return reject(HidStatus::Overflow);
    if (!u.hid_batch_valid) return reject(HidStatus::Malformed);
    if (!u.last_report_valid) return reject(HidStatus::Missing);
    if (now - u.last_report_ms >= kHidMaxAgeMs) return reject(HidStatus::Stale);
    const auto& bytes = u.last_report_bytes;
    const auto raw = g29::decode_native_report(bytes.data(), bytes.size());
    if (!raw || !raw->dpad_is_valid() || u.hid_batch.size() > usb::Transport::kHidEventQueueSize)
      return reject(HidStatus::Malformed);
    const bool new_epoch = seen_ && u.usb_epoch != epoch_;
    unsigned prior_ms = ms_;
    bool ordered = seen_ && !new_epoch && usable_;
    bool gap = false;
    unsigned prior_buttons = ordered ? buttons_ : 0;
    unsigned observed = raw->buttons_mask, released = 0;
    for (const auto& event : u.hid_batch) {
      if (event.epoch != u.usb_epoch) return reject(HidStatus::Epoch);
      if (now - event.timestamp_ms >= kHidMaxAgeMs) return reject(HidStatus::Stale);
      if (event.size != g29::kNativeReportBytes) return reject(HidStatus::Malformed);
      const auto sample = g29::decode_native_report(event.data.data(), event.size);
      if (!sample || !sample->dpad_is_valid()) return reject(HidStatus::Malformed);
      if (ordered && event.timestamp_ms - prior_ms >= kHidMaxAgeMs) gap = true;
      observed |= sample->buttons_mask;
      released |= prior_buttons & ~sample->buttons_mask;
      prior_buttons = sample->buttons_mask;
      ordered = true;
      prior_ms = event.timestamp_ms;
    }
    const bool distinct = !u.hid_batch.empty();
    if (distinct) {
      const auto& last = u.hid_batch.back();
      if (last.timestamp_ms != u.last_report_ms || !std::equal(bytes.begin(), bytes.end(), last.data.begin()))
        return reject(HidStatus::Malformed);
    } else if (!seen_ || new_epoch || !usable_ || ms_ != u.last_report_ms ||
               !std::equal(bytes.begin(), bytes.end(), bytes_.begin())) {
      return reject(new_epoch ? HidStatus::Epoch : HidStatus::Gap);
    }
    if (count_known && seen_ && !new_epoch && usable_ && u.report_seq - seq_ != u.hid_batch.size()) gap = true;
    epoch_ = u.usb_epoch;
    seq_ = u.report_seq;
    ms_ = u.last_report_ms;
    buttons_ = raw->buttons_mask;
    std::copy(bytes.begin(), bytes.end(), bytes_.begin());
    seen_ = true;
    usable_ = !new_epoch && !gap;
    return {new_epoch ? HidStatus::Epoch : gap ? HidStatus::Gap : HidStatus::Observed,
            raw, distinct, observed, released};
  }
 private:
  bool seen_{}, usable_{};
  unsigned epoch_{}, seq_{}, ms_{}, buttons_{};
  std::array<std::uint8_t, g29::kNativeReportBytes> bytes_{};
};

// Encode one calibrated pre-curve sample, never a mix of axes from the lot.
inline std::optional<Command> diagnostic_axes(const WheelInput& w, unsigned cap_pct) {
  if (!w.valid || w.steering_permille < -1000 || w.steering_permille > 1000 ||
      w.accelerator_permille > 1000 || w.brake_permille > 1000) return {};
  const unsigned a = w.accelerator_permille * (cap_pct <= 20 ? cap_pct : 0) / 100;
  if (w.accelerator_permille && !a) return {};
  return Command{w.steering_permille, static_cast<std::uint16_t>(a), w.brake_permille, 0};
}

enum class Egress { LocalOnly, Simulated };
enum class Action { Silent, PublishReservation, Send, Revoke };
struct Decision { Action action{Action::Silent}; std::optional<Command> command{}; };

namespace detail {
// Control has no gesture checkpoint API. Bind its typed state member using
// the explicit-instantiation access rule, without changing the shared class
// or relying on object layout. This gate is used in one TU per executable.
struct ControlStateMember {
  friend constexpr auto control_state_member(ControlStateMember);
};
template<safety::StationState prototype::Control::*Member>
struct BindControlState {
  friend constexpr auto control_state_member(ControlStateMember) { return Member; }
};
template struct BindControlState<&prototype::Control::state_>;
} // namespace detail

class IntentGate {
 public:
  explicit IntentGate(Egress egress) : egress_(egress) {}

  // `f.wheel` is the canonical calibrated latest sample. `project` uses the
  // same calibration on single events, only after the whole lot was checked.
  template<class Project>
  void restrict_input(prototype::Frame& f, const usb::UsbRuntimeSnapshot& u,
                      const HidObservation& hid, Project project) {
    distinct_ = hid.distinct;
    physical_ = {};
    ambiguous_release_ = false;
    const auto previous_options = options_down_;
    if (hid.status == HidStatus::Observed && hid.raw) {
      options_down_ = (hid.raw->buttons_mask & prototype::options) != 0;
      // Preserve actual final level. An intermediate release isn't a fresh hold.
      const auto buttons = prototype::options | prototype::ps | prototype::share;
      ambiguous_release_ = ((f.released | hid.released_in_lot) & hid.raw->buttons_mask & buttons) != 0;
      f.observed |= hid.buttons_seen;
      f.held = (f.held & ~buttons) | (hid.raw->buttons_mask & buttons);
      f.released &= ~(f.held & buttons);
      if (!distinct_) f.pressed = f.released = 0;
      if (!options_release_seen_ || ambiguous_release_ || !distinct_ || previous_options)
        f.pressed &= ~prototype::options;
      if (distinct_ && !options_down_ && !(f.observed & prototype::options)) options_release_seen_ = true;
      f.button_block |= ambiguous_release_ || (options_down_ && !options_release_seen_);
    }
    if (hid.status != HidStatus::Observed) {
      // No stale or partially parsed button facts are allowed into Control.
      f.held = f.observed = f.pressed = f.released = 0;
      f.button_block = true;
    }
    if (f.wheel.valid && hid.status == HidStatus::Observed && u.device.bcd_device == 0x6401 &&
        !f.transport_fault && f.wheel.input_epoch == u.usb_epoch &&
        f.wheel.received_ms == u.last_report_ms) {
      physical_ = f.wheel;
      if (safety::neutral(f.wheel)) {
        for (auto e = u.hid_batch.rbegin(); e != u.hid_batch.rend(); ++e) {
          auto w = project(*e);
          if (!w.valid) { physical_ = {}; break; }
          if (!safety::neutral(w)) { physical_ = w; break; }
        }
      }
      // A contradiction with the canonical validator suppresses the entire lot.
      if (!f.batch_neutral && safety::neutral(physical_)) physical_ = {};
    }
    if (!physical_.valid) {
      f.wheel.valid = f.controls_qualified = false;
      f.batch_neutral = false;
      options_release_seen_ = false;
    }
    f.batch_neutral = f.batch_neutral && safety::neutral(physical_) && !ambiguous_release_;
    if (!f.batch_neutral || !f.controls_qualified || f.calibration) tracking_neutral_ = false;
    else if (distinct_) {
      if (!tracking_neutral_) { neutral_start_ = u.last_report_ms; tracking_neutral_ = true; }
      neutral_last_ = u.last_report_ms;
    }
  }

  prototype::Output step_control(prototype::Control& control, const prototype::Frame& f) {
    // Keep Control's cycle clock for all safety checks. Only the ARM transition
    // additionally requires a distinct report at or beyond the hold deadline.
    if (f.pressed & prototype::options) options_press_ms_ = f.now;
    if (!(f.held & prototype::options)) options_press_ms_.reset();
    if (control.state() != State::Disarmed || !f.wheel.valid || !options_press_ms_)
      return control.step(f);

    constexpr auto hold_ms = []() -> std::uint32_t {
      for (auto v : kSafetyConstants) if (v.key == "start_hold_ms") return v.value;
      return 0u;
    }();
    static_assert(hold_ms > 0);
    const auto elapsed = f.now - *options_press_ms_;
    const auto report_age = f.now - f.wheel.received_ms;
    if (elapsed < hold_ms || (distinct_ && report_age <= elapsed - hold_ms))
      return control.step(f);

    auto& state = control.*control_state_member(detail::ControlStateMember{});
    const auto before = state.core;
    const auto refusal = state.refusal;
    auto out = control.step(f);
    if (!out.safety.request_arm) return out;

    // station_step took only the Disarmed -> ArmPending branch speculatively.
    // Undo its writes, not the health, tuple or edge history of this cycle.
    state.core.state = before.state;
    state.core.state_since_ms = before.state_since_ms;
    state.core.arm_request = before.arm_request;
    state.core.start_tracking = before.start_tracking;
    state.core.start_release_required = before.start_release_required;
    state.refusal = refusal;
    out.safety.state = before.state;
    out.safety.request_arm = false;
    out.command = {};
    return out;
  }

  Decision decide(const prototype::Frame& f, const prototype::Output& out,
                  State before, bool reserved, bool may_open) {
    const auto buttons = f.held | f.observed | f.pressed;
    const bool ps = (buttons & prototype::ps) != 0;
    const bool share = (buttons & prototype::share) != 0;
    const bool active = safety::token_session_valid(f.link.session);
    if (before == State::Failsafe || out.safety.state == State::Failsafe ||
        (prototype::linked(f) && f.link.remote_state == State::Failsafe)) recovery_ = true;
    const bool local_ready = f.controls_qualified && physical_.valid && f.configured && f.stop_verified &&
        !f.transport_fault && !f.lost && !f.calibration && !f.busy && !f.save_failed &&
        safety::fresh(f.ui, f.now, 1000, true);
    const bool remote_ready = prototype::imu_ok(f) && !f.link.remote_fault;
    const bool pending = before == State::ArmPending;
    const bool active_fault = prototype::driving(before) && (!local_ready || !remote_ready);
    const bool pending_motion = pending && !f.batch_neutral;
    const unsigned flag = out.command.flags;
    const bool arm_denied = flag == kCommandArm && (recovery_ || !f.batch_neutral || !neutral_ready() || !distinct_ ||
        !local_ready || !remote_ready || !options_release_seen_ ||
        out.safety.state != State::ArmPending || f.link.remote_state != State::Disarmed);
    const bool run_denied = flag == kCommandRun && (!local_ready || !remote_ready ||
        !out.safety.run_allowed || out.safety.state != State::Armed);
    const bool stop = ps || flag == kCommandStop || active_fault || pending_motion || arm_denied || run_denied;
    if (stop || share || flag == kCommandDisarm || out.invalidate || f.lost ||
        ((active || reserved) && !local_ready)) {
      options_release_seen_ = false;
      tracking_neutral_ = false;
      // Initial absence/negotiation of CYD health isn't a driving episode.
      if (stop || ((active || reserved || prototype::driving(before)) && !local_ready)) recovery_ = true;
      Decision d{Action::Revoke, {}};
      if (active && !safety::same_session(retired_, f.link.session)) {
        retired_ = f.link.session; // consume the attempt before any fallible backend operation
        if (egress_ == Egress::Simulated && (stop || share || flag == kCommandDisarm || !local_ready))
          d.command = Command{0, 0, 0, stop || !local_ready ? kCommandStop : kCommandDisarm};
      }
      return d;
    }
    if (egress_ == Egress::LocalOnly || !local_ready ||
        (active && safety::same_session(retired_, f.link.session))) return {};
    if (reserved && !active && (!recovery_ || neutral_ready()) && !ambiguous_release_)
      return {Action::PublishReservation, {}};
    if (reserved) return {Action::Revoke, {}};
    if (!active && may_open && (!recovery_ || neutral_ready()) && !ambiguous_release_)
      return {Action::PublishReservation, {}};
    if (!active || !prototype::linked(f)) return {};
    if (flag == kCommandArm || flag == kCommandRun) return {Action::Send, out.command};
    if (flag || !prototype::imu_ok(f) || ambiguous_release_) return {};
    const bool nominal = out.safety.state == State::Disarmed && f.link.remote_state == State::Disarmed;
    if (nominal && recovery_ && neutral_ready() && !buttons && distinct_) recovery_ = false;
    if (!pending && !nominal && !recovery_) return {};
    if (safety::neutral(physical_) && ((!f.batch_neutral) || (recovery_ && !neutral_ready()))) return {};
    const auto& t = *f.link.telemetry;
    const auto local_cap = f.panel.accel_limit_pct;
    const unsigned cap = (t.validity & 64) && local_cap <= 20 && t.local_accel_cap_pct <= 20
        ? std::min<unsigned>(local_cap, t.local_accel_cap_pct) : 0;
    if (auto c = diagnostic_axes(physical_, cap)) return {Action::Send, c};
    // If an unrepresentable sample broke an active neutral stream, don't leave
    // its previous credit looking continuous to the receiving side.
    if (neutral_sent_) {
      retired_ = f.link.session;
      options_release_seen_ = false;
      tracking_neutral_ = false;
      recovery_ = true;
      return {Action::Revoke, Command{0, 0, 0, kCommandStop}};
    }
    return {};
  }

  void committed(const Command& c) {
    neutral_sent_ = c.flags == 0 && !c.steering && !c.accelerator && !c.brake;
  }
  void revoked() { neutral_sent_ = false; }
  bool neutral_ready() const { return tracking_neutral_ && neutral_last_ - neutral_start_ >= kNeutralMs; }
 private:
  Egress egress_;
  SessionIdentity retired_{};
  WheelInput physical_{};
  std::optional<unsigned> options_press_ms_{};
  bool distinct_{}, options_down_{}, options_release_seen_{}, ambiguous_release_{};
  bool tracking_neutral_{}, recovery_{}, neutral_sent_{};
  unsigned neutral_start_{}, neutral_last_{};
};
} // namespace rc::pilot
