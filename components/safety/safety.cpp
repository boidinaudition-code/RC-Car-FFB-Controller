#include "safety/safety.hpp"
#include <algorithm>

namespace rc::safety {
namespace {
constexpr std::uint32_t limit(std::string_view key) {
  for (auto v:kSafetyConstants) if (v.key==key) return v.value;
  return 0;
}
constexpr auto kTelemetry=limit("telemetry_timeout_ms"), kAck=limit("ack_timeout_ms"),
 kRender=limit("cyd_render_timeout_ms"), kPending=limit("arm_pending_timeout_ms"),
 kNeutral=limit("neutral_hold_ms"), kStart=limit("start_hold_ms"),
 kCommand=limit("command_timeout_ms"), kFirstRun=limit("first_run_timeout_ms");
bool active(State s) { return s==State::Armed || s==State::ArmPending; }
void track_neutral(SafetyState& s, bool n, std::uint32_t now) {
  if (!n) s.neutral_tracking=false;
  else if (!s.neutral_tracking) { s.neutral_tracking=true; s.neutral_since_ms=now; }
}
bool neutral_ready(const SafetyState& s, std::uint32_t now) {
  return s.neutral_tracking && elapsed_ms(now,s.neutral_since_ms)>=kNeutral;
}
}
Reason fault_reason(std::uint32_t m) {
  if (m&(bit(Fault::StopGt)|bit(Fault::StopNc))) return Reason::Stop;
  if (m&(bit(Fault::PwmUnsafe)|bit(Fault::PowerFault))) return Reason::PwmPower;
  if (m&(bit(Fault::WatchdogReset)|bit(Fault::InternalFault))) return Reason::Internal;
  if (m&bit(Fault::SessionLost)) return Reason::Session;
  if (m&(bit(Fault::CommandTimeout)|bit(Fault::TelemetryTimeout)|bit(Fault::AckTimeout)|bit(Fault::ProtocolMismatch))) return Reason::Link;
  if (m&(bit(Fault::UsbInvalid)|bit(Fault::FfbTransport))) return Reason::Usb;
  if (m&bit(Fault::ImuInvalid)) return Reason::Imu;
  if (m&bit(Fault::CydInvalid)) return Reason::Cyd;
  if (m&bit(Fault::ConfigInvalid)) return Reason::Config;
  return Reason::None;
}
SafetyOutput station_step(StationState& s, const SafetyInput& i) {
  auto& c=s.core;
  SafetyOutput o{}; s.session_invalidated=false;
  const auto before=c.state;
  const bool was_active=active(before), boot=before==State::Boot;
  const bool tuple_ok=token_session_valid(i.session) && !same_session(i.session,s.rejected_session);
  const bool tuple_changed=!same_session(i.session,s.session);
  const bool wheel_ok=i.wheel.valid && i.usb_health.valid;
  const bool epoch_changed=c.input_epoch_valid && c.input_epoch!=i.wheel.input_epoch;
  const bool start=i.start_level;
  const bool square=(i.wheel.buttons&(1u<<static_cast<unsigned>(Button::Square)))!=0;
  const bool start_edge=i.start_press && !s.previous_start;
  const bool ps_edge=i.ps_event && i.ps_level && !s.previous_ps;
  std::uint32_t m=(i.local_fault|i.active_fault_mask)&kFaultMask;
  if (((i.local_fault|i.active_fault_mask)&~kFaultMask)!=0) m|=bit(Fault::InternalFault);
  if (!i.config_valid) m|=bit(Fault::ConfigInvalid);
  if (i.gt_level || !i.local_stop_clear) m|=bit(Fault::StopGt);
  if (!i.nc_clear) m|=bit(Fault::StopNc);
  // Initial link absence is non-ready, not a persistent reset fault.
  if (was_active) {
    if (!wheel_ok || epoch_changed) m|=bit(Fault::UsbInvalid);
    if (!i.ffb_health.valid) m|=bit(Fault::FfbTransport);
    if (!tuple_ok || tuple_changed) m|=bit(Fault::SessionLost);
    if (!fresh(i.link_health,i.now_ms,kTelemetry) ||
        (!tuple_changed && s.previous_link.valid && !fresh(s.previous_link,i.now_ms,kTelemetry))) m|=bit(Fault::TelemetryTimeout);
    if (!fresh(i.ack_health,i.now_ms,kAck,true) ||
        (!tuple_changed && s.previous_ack.valid && !fresh(s.previous_ack,i.now_ms,kAck,true))) m|=bit(Fault::AckTimeout);
    if (!fresh(i.ui_health,i.now_ms,kRender,true) ||
        (s.previous_ui.valid && !fresh(s.previous_ui,i.now_ms,kRender,true))) m|=bit(Fault::CydInvalid);
    if (i.remote_state_valid) {
      m|=i.remote_fault&kFaultMask;
      if (before==State::Armed && i.remote_state!=State::Armed) m|=bit(Fault::SessionLost);
      if (before==State::ArmPending && i.remote_state==State::Failsafe) m|=bit(Fault::SessionLost);
    } else m|=bit(Fault::TelemetryTimeout);
  }
  const bool indicator=i.indicator_qualified && i.indicator_healthy;
  if (s.mode==OperatingMode::DegradedCyd && !indicator) m|=bit(Fault::InternalFault);
  const auto blocking=m & ~((s.mode==OperatingMode::DegradedCyd && indicator)?bit(Fault::CydInvalid):0u);
  s.active_mask=m; s.blocking_mask=blocking;
  const bool health=wheel_ok && !epoch_changed && tuple_ok &&
    fresh(i.link_health,i.now_ms,kTelemetry) && fresh(i.ack_health,i.now_ms,kAck,true) && i.ffb_health.valid;
  const bool ui=fresh(i.ui_health,i.now_ms,kRender,true);
  const bool physical_neutral=neutral(i.wheel);
  // Un geste ne traverse jamais un remplacement de tuple, même déjà sain.
  if (!wheel_ok || epoch_changed || tuple_changed) {
    c.neutral_tracking=false;
    c.start_release_required=true; c.start_tracking=false;
    s.ps_release_required=true; s.ps_tracking=false;
  }
  if (wheel_ok) { c.input_epoch_valid=true; c.input_epoch=i.wheel.input_epoch; }
  // Une perte d'epoch coupe aussi la preuve de neutralité continue.
  track_neutral(c,physical_neutral && wheel_ok && !epoch_changed,i.now_ms);
  if (!boot && wheel_ok && !start) c.start_release_required=false;
  if (!boot && wheel_ok && !i.ps_level) s.ps_release_required=false;
  auto invalidate=[&]() {
    if (token_session_valid(s.session)) s.rejected_session=s.session;
    else if (token_session_valid(i.session)) s.rejected_session=i.session;
    s.session_invalidated=true; c.arm_request={};
    c.start_tracking=false; c.start_release_required=true;
    s.ps_tracking=false; s.ps_release_required=true;
  };
  auto fail=[&](Reason r) {
    c.state=State::Failsafe; c.state_since_ms=i.now_ms; c.latched_fault_mask|=m;
    s.ffb_off_latched=true; s.mode=OperatingMode::Normal; s.refusal=r;
    o.request_stop=true; invalidate();
  };
  // OFF is independent of STOP/SELECT and never writes storage.
  if (square) { s.ffb_off_latched=true; s.preference_off=true; }
  const bool new_fault=(blocking&~s.previous_active)!=0;
  if (blocking && (before!=State::Failsafe || new_fault)) {
    fail(fault_reason(m));
  } else if (boot) {
    c.state=State::Disarmed; c.state_since_ms=i.now_ms;
    c.start_release_required=true; s.mode=OperatingMode::Normal;
  } else if (i.select_level) {
    if (!s.previous_select || was_active) { o.request_disarm=true; invalidate(); }
    // SELECT révoque immédiatement, mais ne constitue pas une récupération sûre.
    c.state=(before==State::Failsafe || blocking)?State::Failsafe:State::Disarmed;
    c.state_since_ms=i.now_ms; s.mode=OperatingMode::Normal;
    if (!ui && (m&bit(Fault::CydInvalid))) c.state=State::Failsafe;
    s.refusal=Reason::None;
  } else if (!was_active && tuple_ok && !tuple_changed &&
      ((s.previous_link.valid && !fresh(s.previous_link,i.now_ms,kTelemetry)) ||
       (s.previous_ack.valid && !fresh(s.previous_ack,i.now_ms,kAck,true)))) {
    // Une session diagnostique expirée ne peut pas ressusciter avec une RX tardive.
    invalidate();
  } else if (s.service_inhibited || i.calibration_active) {
    if (was_active) fail(Reason::Busy);
    c.start_tracking=false; c.start_release_required=true;
    s.ps_tracking=false; s.ps_release_required=true;
  } else if (before==State::Failsafe) {
    c.latched_fault_mask|=m;
    const bool base=health && physical_neutral && neutral_ready(c,i.now_ms) &&
      i.remote_state_valid && i.remote_state==State::Disarmed && !start && !i.gt_level;
    const bool ps_eligible=base && m==bit(Fault::CydInvalid) && indicator && !ui &&
      !i.commit_busy && !i.admission.edit_active;
    if (!ps_eligible) { s.ps_tracking=false; if (i.ps_level) s.ps_release_required=true; }
    if (ps_eligible && ps_edge && !s.ps_release_required) {
      s.ps_tracking=true; s.ps_since_ms=i.now_ms;
    }
    const bool ps_complete=ps_eligible && s.ps_tracking && !i.ps_level && s.previous_ps &&
      elapsed_ms(i.now_ms,s.ps_since_ms)>=2000;
    if (ps_complete) {
      c.state=State::Disarmed; s.mode=OperatingMode::DegradedCyd;
      c.state_since_ms=i.now_ms; c.start_release_required=true; s.ps_tracking=false;
      // History remains visible; CYD is still active, only its blocking exemption changes.
      s.blocking_mask=m&~bit(Fault::CydInvalid);
    } else if (!blocking && base && ui && !c.start_release_required && i.now_ms!=c.state_since_ms) {
      c.state=State::Disarmed; c.state_since_ms=i.now_ms; c.latched_fault_mask=0;
      c.start_tracking=false; c.start_release_required=true; s.refusal=Reason::None;
    }
  } else if (before==State::ArmPending) {
    if (!physical_neutral) fail(Reason::NotNeutral);
    else {
      // Bind to the actual emitted ARM. Input must describe this exact intention.
      const auto& a=i.arm_request;
      if (!c.arm_request.valid && a.valid && same_session(a.session,s.session) &&
          a.input_epoch==c.input_epoch && elapsed_ms(a.sent_ms,c.state_since_ms)<kPending)
        c.arm_request=a;
      const auto since=c.arm_request.valid?c.arm_request.sent_ms:c.state_since_ms;
      if (elapsed_ms(i.now_ms,since)>=kPending) fail(Reason::ArmTimeout);
      else {
        const auto& r=i.arm_confirmation; const auto& q=c.arm_request;
        const bool ack=q.valid && r.valid && same_session(r.session,q.session) &&
          r.input_epoch==q.input_epoch && r.arm_seq==q.arm_seq && r.arm_sent_ms==q.sent_ms &&
          elapsed_ms(i.now_ms,r.received_ms)<kTelemetry && elapsed_ms(r.received_ms,q.sent_ms)<kPending &&
          elapsed_ms(i.now_ms,r.ack_sent_ms)<kAck &&
          ((r.ack_kind==ArmAckKind::Arm && r.ack_seq==q.arm_seq && r.ack_sent_ms==q.sent_ms) ||
           (r.ack_kind==ArmAckKind::PostArmNeutral && sequence_newer(r.ack_seq,q.arm_seq) &&
            elapsed_ms(r.ack_sent_ms,q.sent_ms)<kPending));
        if (ack && i.remote_state_valid && i.remote_state==State::Armed && health &&
            (ui || s.mode==OperatingMode::DegradedCyd)) {
          c.state=State::Armed; c.state_since_ms=i.now_ms;
          s.ffb_arm_authorized=s.mode==OperatingMode::Normal && i.ffb_preference && !s.preference_off &&
            !s.ffb_off_latched && !i.ffb_locked && i.ffb_qualified && i.ffb_marker_verified;
        }
      }
    }
  } else if (before==State::Disarmed) {
    auto admission=[&]() {
      if (c.start_release_required) return Reason::StartReleaseRequired;
      if (s.mode==OperatingMode::Normal && (!i.admission.valid || i.admission.page!=Page::Drive)) return Reason::NotDrivePage;
      if (i.admission.edit_active) return Reason::EditActive;
      if (i.calibration_active || i.commit_busy || i.dirty || i.save_failed) return Reason::Busy;
      if (!physical_neutral || !neutral_ready(c,i.now_ms)) return Reason::NotNeutral;
      if (!health || !i.remote_state_valid || i.remote_state!=State::Disarmed ||
          (!ui && s.mode!=OperatingMode::DegradedCyd)) return Reason::Link;
      if (s.mode==OperatingMode::DegradedCyd && !indicator) return Reason::Cyd;
      if (i.ffb_preference && !s.preference_off && !s.ffb_off_latched && !i.ffb_locked &&
          i.ffb_qualified && s.mode==OperatingMode::Normal && !i.ffb_marker_verified) return Reason::FfbLocked;
      return Reason::None;
    };
    if (square) { c.start_tracking=false; c.start_release_required=true; }
    else if (!start) c.start_tracking=false;
    else if (start_edge && !c.start_release_required) {
      s.refusal=admission();
      if (s.refusal==Reason::None) { c.start_tracking=true; c.start_since_ms=i.now_ms; }
      else { c.start_release_required=true; c.start_tracking=false; }
    }
    if (c.start_tracking) {
      const auto refusal=admission();
      if (refusal!=Reason::None) { s.refusal=refusal; c.start_tracking=false; c.start_release_required=true; }
      else if (elapsed_ms(i.now_ms,c.start_since_ms)>=kStart) {
        c.state=State::ArmPending; c.state_since_ms=i.now_ms;
        c.arm_request={}; c.start_tracking=false; c.start_release_required=true;
        s.refusal=Reason::None; o.request_arm=true;
      }
    }
  }
  s.previous_link=i.link_health; s.previous_ack=i.ack_health; s.previous_ui=i.ui_health;
  s.session=i.session; s.previous_active=blocking;
  s.previous_start=start; s.previous_ps=i.ps_level; s.previous_select=i.select_level;
  o.state=c.state; o.operating_mode=s.mode; o.fault_mask=m|c.latched_fault_mask;
  s.blocking_mask=m&~((s.mode==OperatingMode::DegradedCyd && indicator)?bit(Fault::CydInvalid):0u);
  o.blocking_fault_mask=s.blocking_mask;
  o.reason=fault_reason(o.fault_mask);
  if (o.reason==Reason::None) o.reason=s.refusal;
  o.run_allowed=c.state==State::Armed && !blocking && !o.request_stop && !o.request_disarm &&
    !s.service_inhibited && !i.calibration_active && health && (ui || s.mode==OperatingMode::DegradedCyd);
  const bool ffb_guards=o.run_allowed && s.mode==OperatingMode::Normal && i.ffb_preference &&
    !s.preference_off && !s.ffb_off_latched && !i.ffb_locked && i.ffb_qualified && i.ffb_marker_verified;
  if (!ffb_guards) s.ffb_arm_authorized=false;
  o.ffb_allowed=s.ffb_arm_authorized && ffb_guards;
  return o;
}
bool acknowledge_ffb(StationState& s, const SafetyInput& i) {
  if (s.core.state!=State::Disarmed || s.mode!=OperatingMode::Normal || s.active_mask ||
      i.commit_busy || i.dirty || i.save_failed || i.ffb_locked || !i.ffb_marker_verified ||
      !i.ffb_preference || !i.config_valid || !i.remote_state_valid || i.remote_state!=State::Disarmed ||
      !fresh(i.link_health,i.now_ms,kTelemetry) || !fresh(i.ack_health,i.now_ms,kAck,true) ||
      !fresh(i.ui_health,i.now_ms,kRender,true) || !i.usb_health.valid || !i.ffb_health.valid) return false;
  s.ffb_off_latched=false; s.preference_off=false; return true;
}
CarOutput car_step(CarState& s, const CarInput& i) {
  auto& c=s.core; const auto before=c.state; const bool armed=before==State::Armed;
  CarOutput o{}; s.session_invalidated=false;
  const bool changed=!same_session(i.session,s.session);
  const bool tuple=token_session_valid(i.session) && !same_session(i.session,s.rejected_session);
  if (changed && !armed) {
    c.neutral_tracking=false; s.arm_consumed=false; s.previous_command={};
  }
  auto m=i.local_fault&kFaultMask;
  if ((i.local_fault&~kFaultMask)!=0) m|=bit(Fault::InternalFault);
  // Une perte de prérequis après BOOT révoque la session, pas seulement le PWM.
  if (!i.initialized && before!=State::Boot) m|=bit(Fault::InternalFault);
  if (!i.config_valid || i.local_cap_pct>limit("accel_hard_max_pct")) m|=bit(Fault::ConfigInvalid);
  if (!i.nc_clear) m|=bit(Fault::StopNc);
  if (!i.pwm_healthy) m|=bit(Fault::PwmUnsafe);
  if (!i.imu_healthy) m|=bit(Fault::ImuInvalid);
  const bool expired=tuple && ((!fresh(i.command_health,i.now_ms,kCommand)) ||
    (!changed && s.previous_command.valid && !fresh(s.previous_command,i.now_ms,kCommand)));
  if (armed && expired) m|=bit(Fault::CommandTimeout);
  if (armed && (!tuple || changed)) m|=bit(Fault::SessionLost);
  const bool rx=tuple && i.command_received && i.command_accepted &&
    elapsed_ms(i.now_ms,i.received_ms)<kCommand;
  const auto cmd=i.command;
  const bool cmd_neutral=cmd.steering==0 && cmd.accelerator==0 && cmd.brake==0;
  if (rx && (cmd.flags&kCommandStop)) m|=bit(Fault::StopGt);
  const bool disarm=rx && (cmd.flags&kCommandDisarm);
  const bool arm=rx && (cmd.flags&kCommandArm);
  const bool run=rx && (cmd.flags&kCommandRun);
  const bool command_valid=cmd.steering>=-1000 && cmd.steering<=1000 && cmd.accelerator<=200 &&
    cmd.brake<=1000 && !(cmd.flags&~(kCommandArm|kCommandStop|kCommandDisarm|kCommandRun));
  const bool neutral_stream=tuple && !expired && fresh(i.command_health,i.now_ms,kCommand) &&
    ((rx && command_valid && cmd_neutral && !(cmd.flags&(kCommandRun|kCommandStop|kCommandDisarm))) ||
     (!i.command_received && s.last_command.steering==0 && s.last_command.accelerator==0 &&
      s.last_command.brake==0 && s.last_command.flags==0));
  track_neutral(c,i.initialized && neutral_stream,i.now_ms);
  auto invalidate=[&]() {
    s.rejected_session=token_session_valid(s.session)?s.session:i.session;
    s.session_invalidated=true; s.run_active=false; s.awaiting_run=false;
    s.last_command={};
    c.neutral_tracking=false;
  };
  auto fail=[&]() {
    c.state=State::Failsafe; c.state_since_ms=i.now_ms; c.latched_fault_mask|=m; invalidate();
  };
  if (m && (before!=State::Failsafe || (m&~s.previous_active)!=0)) fail();
  else if (before==State::Boot) {
    if (i.initialized) { c.state=State::Disarmed; c.state_since_ms=i.now_ms; }
  } else if (disarm) {
    // DISARM révoque immédiatement, mais ne constitue pas une preuve de récupération.
    c.state=(m || before==State::Failsafe)?State::Failsafe:State::Disarmed;
    c.state_since_ms=i.now_ms; invalidate();
  } else if (expired && !armed && tuple) {
    // Le service ne suspend pas l'expiration : invalider avant la RX du cycle.
    invalidate();
  } else if (i.service_inhibited) {
    if (armed || arm || run) { m|=bit(Fault::SessionLost); fail(); }
  } else if (armed && s.awaiting_run && elapsed_ms(i.now_ms,c.state_since_ms)>=kFirstRun) {
    m|=bit(Fault::SessionLost); fail();
  } else if (before==State::Failsafe) {
    if (!m && tuple && neutral_ready(c,i.now_ms) && !arm && !run && i.now_ms!=c.state_since_ms) {
      c.state=State::Disarmed; c.latched_fault_mask=0; c.state_since_ms=i.now_ms;
    }
  } else if (rx && command_valid && !expired) {
    if (before==State::Disarmed) {
      if (arm && !run && cmd_neutral && neutral_ready(c,i.now_ms) && !s.arm_consumed) {
        c.state=State::Armed; c.state_since_ms=i.now_ms; s.arm_consumed=true;
        s.awaiting_run=true; s.run_active=false;
      } else if (arm || run) invalidate();
    } else if (armed) {
      if (arm || (s.awaiting_run && !run && !cmd_neutral)) { m|=bit(Fault::SessionLost); fail(); }
      else if (run) { s.awaiting_run=false; s.run_active=true; s.last_command=cmd; }
      else if (!s.awaiting_run) { c.state=State::Disarmed; c.state_since_ms=i.now_ms; invalidate(); }
    }
    if (!s.session_invalidated && !run) s.last_command=cmd;
  }
  s.active_mask=m; s.previous_active=m; s.session=i.session; s.previous_command=i.command_health;
  o.safety.state=c.state; o.safety.fault_mask=m|c.latched_fault_mask;
  o.safety.blocking_fault_mask=m; o.safety.reason=fault_reason(o.safety.fault_mask);
  o.safety.run_allowed=i.initialized && c.state==State::Armed && s.run_active && !m && tuple &&
    !s.session_invalidated && !i.service_inhibited && fresh(i.command_health,i.now_ms,kCommand);
  o.command.run_allowed=o.safety.run_allowed;
  if (o.command.run_allowed) {
    o.command.steering_permille=s.last_command.steering;
    o.command.brake_permille=s.last_command.brake;
    o.command.accelerator_permille=s.last_command.brake?0:
      std::min<std::uint16_t>(s.last_command.accelerator,static_cast<std::uint16_t>(i.local_cap_pct*10));
  }
  // Les défauts agrégés dominent les booléens de santé éventuellement en cache.
  o.inhibit_pwm=!i.initialized || (m&(bit(Fault::ConfigInvalid)|bit(Fault::PwmUnsafe)|bit(Fault::PowerFault)))!=0;
  o.bounded_center=!o.command.run_allowed && !o.inhibit_pwm;
  o.invalidate_session=s.session_invalidated; o.awaiting_run=s.awaiting_run;
  return o;
}
} // namespace rc::safety
