#pragma once
#include "ffb_model/model.hpp"
#include "prototype_ffb.hpp"
#include "usb_runtime.hpp"

namespace rc::prototype {
// Sole owner: station task. Independent watchdogs may call usb::proto::revoke().
class Ffb {
 public:
  static constexpr bool enabled=usb::proto::spring_enabled;

  bool fault(const usb::UsbRuntimeSnapshot& u) const {
    return fault_ || u.ffb_errors || u.ffb_state==4;
  }
  bool ready(const usb::UsbRuntimeSnapshot& u) const {
    const auto& d=u.device;
    return !fault(u) && u.state==usb::UsbHostState::NativeReady && u.interface_claimed &&
           !u.compat_mode && u.usb_epoch && u.stop_epoch==u.usb_epoch && u.stop_sequence &&
           u.last_error==usb::Error::None && !u.hid_dropped && u.last_report_valid &&
           u.last_report_bytes.size()==12 && (u.last_report_bytes[0]&15)<=8 &&
           !(u.last_report_bytes[3]&0xe0) && d.has_interface_0 && d.vid==0x046d &&
           d.pid==0xc24f && d.bcd_device==0x6401 && d.in_ep==0x81 && d.in_mps==16 &&
           d.out_ep==1 && d.out_mps==64 &&
           (u.ffb_state==0 || u.ffb_state==1 || u.ffb_state==3);
  }
  void stop() {
    if (token_) usb::proto::revoke();
    token_=0;
    model_.reset();
  }

  // 'armed' requires both ends confirmed. 'allowed' separately requires safety,
  // the R3 gesture, fresh sensors and the calibrated wheel. A new lease may open
  // only on that edge. Neither data recovery nor changing preferences can open it.
  contracts::FfbOutput step(const usb::UsbRuntimeSnapshot& u,const contracts::FfbInput& input,
                            contracts::SessionIdentity session,bool armed,int center_raw) {
    namespace p=usb::proto;
    const bool rising=armed && saw_disarmed_;
    saw_disarmed_=!armed;
    if (!enabled || !armed || !input.allowed || fault(u) || (!rising && !token_))
      return off();
    if (!ready(u) || !session.valid || !session.station_nonce || !session.car_epoch ||
        !input.wheel.valid || input.wheel.input_epoch!=u.usb_epoch ||
        input.cap_permille>p::max_permille || center_raw<29768 || center_raw>35768 ||
        input.now_ms-u.last_report_ms>=p::lease_ms || input.now_ms-input.wheel.received_ms>=p::lease_ms)
      return off(true);
    const auto* report=u.last_report_bytes.data();
    if (p::stop_button(report) || u.ffb_state==1) return off();
    if (rising) {
      if (u.ffb_state || !u.proto_generation) return off(true);
      token_=u.proto_generation;
      epoch_=u.usb_epoch;
      session_=session;
      center_=center_raw;
      anchor_=p::raw(report);
      anchor_ms_=u.last_report_ms;
      moved_=false;
      previous_=0;
      ramp_ms_=input.now_ms;
      ceiling_=0;
    }
    if (epoch_!=u.usb_epoch || center_!=center_raw ||
        session.station_nonce!=session_.station_nonce || session.car_epoch!=session_.car_epoch)
      return off(true);
    if (u.proto_generation!=token_ || p::generation.load()!=token_) return off();

    auto out=model_.step(input);
    if (!out.valid || out.stop_requested || out.command_permille < -p::max_permille ||
        out.command_permille>p::max_permille) return off(true);
    const int position=p::raw(report);
    if (u.last_report_ms!=anchor_ms_ && (position-anchor_>=8 || anchor_-position>=8)) {
      moved_=true;
      anchor_=position;
      anchor_ms_=u.last_report_ms;
    }
    // The G29 still answers GET_REPORT with a frozen angle after loss of
    // motor power. Require actual motion after ARM and never build up on a
    // stationary axis. As on the bench an existing hold can only decrease.
    // With a high stored gain, grow the available range only while the
    // wheel moves. +1 CLIP per 20 ms as on the V5.3 bench. Do not lose
    // the range at a centre crossing. A gain cut lowers it immediately.
    const auto dt=input.now_ms-ramp_ms_;
    ramp_ms_=input.now_ms;
    const bool moving=moved_ && input.now_ms-anchor_ms_<250;
    const unsigned maximum=input.cap_permille*input.settings.gain_pct/100;
    if (moving) ceiling_+=dt*196u; // millionths, 19.6 percentage points/s
    if (ceiling_>maximum*1000u) ceiling_=maximum*1000u;
    const int bound=int(ceiling_/1000u);
    int demand=out.command_permille;
    if (demand>bound) demand=bound;
    if (demand< -bound) demand= -bound;
    if (!moving) {
      if (previous_*demand<=0) demand=0;
      else if (demand*demand>previous_*previous_) demand=previous_;
    }
    const unsigned limit=demand*input.wheel.steering_permille<0 ?
        p::clip(demand,center_,position) : 0;
    previous_=limit?demand:0;
    // The returned value represents the clipped digital request, never torque.
    const p::Lease next{token_,epoch_,input.now_ms,input.now_ms-input.rx_age_ms,
                        u.last_report_ms,center_,previous_};
    p::mailbox.publish(next);
    out.command_permille=std::int16_t(int(limit*1000/255)*(demand<0?-1:1));
    return out;
  }

 private:
  contracts::FfbOutput off(bool failed=false) {
    fault_|=failed;
    if (token_) stop();
    return {0,!fault_,false,true};
  }
  bool saw_disarmed_{},fault_{},moved_{};
  unsigned token_{},epoch_{};
  std::uint32_t anchor_ms_{},ramp_ms_{},ceiling_{};
  int center_{},anchor_{},previous_{};
  contracts::SessionIdentity session_{};
  ffb::Model model_{};
};
} // namespace rc::prototype
