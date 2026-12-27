#include "proto_control.hpp"
#include <cassert>
#include <cstdio>
#include <string_view>

namespace {
using namespace rc::prototype;
constexpr auto nc=bit(Fault::StopNc), gt=bit(Fault::StopGt);
constexpr auto d1=bit(Fault::ConfigInvalid)|bit(Fault::ImuInvalid)|bit(Fault::PwmUnsafe);

// Observation after session validation. No live D5 level exists on the wire.
Frame report(unsigned ms,unsigned tuple,unsigned faults) {
  Frame f{};
  f.now=ms;
  auto& l=f.link;
  l.session={true,tuple,tuple+10};
  l.link_health=l.ack_health={true,true,ms,ms};
  l.remote_state_valid=true;
  auto& t=l.telemetry.emplace();
  t.state=l.remote_state=State::Failsafe;
  t.fault_mask=l.remote_fault=d1|faults;
  return f;
}

SafetyOutput check(Control& control,const Frame& f,unsigned flags) {
  const auto out=control.step(f);
  const auto& s=out.safety;
  assert(s.state==State::Failsafe && (s.fault_mask&bit(Fault::ConfigInvalid)));
  assert(!s.request_arm && !s.run_allowed && !s.ffb_allowed && !out.model.allowed);
  assert(!out.authorized && !out.admissible && !out.model.cap_permille);
  if (out.command.flags!=flags)
    std::fprintf(stderr,"%u ms: remote=%#x, flags=%u expected=%u\n",
                 f.now,f.link.remote_fault,unsigned(out.command.flags),flags);
  assert(s.request_stop==(flags==kCommandStop));
  assert(s.request_disarm==(flags==kCommandDisarm) && out.invalidate==(flags!=0));
  assert(out.command.flags==flags && !out.command.steering && !out.command.accelerator && !out.command.brake);
  if (!out.invalidate) {
    const auto snap=project(f,out,{},std::nullopt);
    assert(snap.local_fault==s.fault_mask && (snap.flags&2048) && !snap.ffb_preference);
    if (linked(f)) assert(snap.car_state==State::Failsafe && snap.car_fault==f.link.remote_fault);
    else assert(snap.car_state==State::Unknown && !snap.car_fault && !(snap.flags&2));
  }
  return s;
}
}

int main(int argc,char** argv) {
  const std::string_view scenario=argc>1?argv[1]:"cold";
  Control control;
  // The local configuration fault precedes any D1 report. While D5 is open
  // the station gets no session, NOT telemetry reporting a live switch.
  check(control,Frame{100},kCommandStop);
  unsigned tuple=1, ms=130;
  if (scenario=="reopen") {
    // Synthetic initially stable peer, then loss on opening and a new tuple.
    for (;ms<1090;ms+=20) check(control,report(ms,tuple,0),0);
    ++tuple;
    check(control,Frame{ms+150},0);
    ms+=550;
  } else if (scenario=="open_boot") ms+=1100;
  else assert(scenario=="cold");
  check(control,Frame{ms-10},0);
  const auto first=check(control,report(ms,tuple,nc),kCommandStop);
  assert(first.reason==Reason::Stop && (first.blocking_fault_mask&nc));
  assert(check(control,Frame{ms+10},0).fault_mask&nc);

  // The new tuple reports the same bit plus the STOP received by D1. ACK
  // progresses while diagnostic commands stay neutral, even in Failsafe.
  ++tuple;
  for (ms+=550;ms<3500;ms+=20) {
    const auto resumed=check(control,report(ms,tuple,nc|gt),0);
    assert(resumed.reason==Reason::Stop && (resumed.blocking_fault_mask&nc));
  }

  // A remote STOP echo is not a local PS press. PS still wins over Share.
  auto buttons=report(ms,tuple,nc|gt);
  buttons.observed=ps|share;
  assert((check(control,buttons,kCommandStop).fault_mask&(nc|gt))==(nc|gt));
  check(control,Frame{ms+10},0);
  ms+=550;
  buttons=report(ms,++tuple,nc|gt);
  buttons.held=share;
  check(control,buttons,kCommandDisarm);
  check(control,Frame{ms+10},0);
  ms+=550;
  check(control,report(ms,++tuple,nc|gt),0);

  // Neither missing telemetry nor expired ACK is evidence that the bit fell.
  auto gap=report(ms+20,tuple,gt);
  gap.link.telemetry.reset();
  check(control,gap,0);
  check(control,report(ms+40,tuple,nc|gt),0);
  auto stale=report(ms+60,tuple,gt);
  stale.link.ack_health.last_progress_ms-=rc::radio::kTelemetryTimeoutMs;
  check(control,stale,0);
  check(control,Frame{ms+70},0);
  ms+=550;
  check(control,report(ms,++tuple,nc|gt),0);

  // A valid mask change can expose a distinct edge, without clearing history.
  assert(check(control,report(ms+20,tuple,gt),0).fault_mask&nc);
  auto next=report(ms+40,tuple,nc|gt);
  next.observed=share;
  check(control,next,kCommandStop);
}
