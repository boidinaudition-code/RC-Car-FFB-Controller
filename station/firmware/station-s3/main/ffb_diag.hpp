#pragma once
#include "steering.hpp"
#include "prototype_ffb.hpp"

namespace rc::steer {
// RAM only. Snapshot the first observed loss of a request, not the later
// SHARE/PS that the operator uses to disarm. The next accepted R3 clears it.
struct FeedbackLog {
  struct Cut {
    const char* why{};
    bool on{};
    unsigned stamp{},rx{},imu{},hid{},dt{},usb{},raw{};
    int delta{},cmd{};
  } cut{};
  unsigned peak{},dynamic{};
  void observe(const usb::UsbRuntimeSnapshot& u,const Status& s,bool requested_before,
               bool new_epoch,bool new_session,bool new_token,bool allowed,bool model_valid,
               unsigned contribution,unsigned gap_ms=0,const char* usb_trip=nullptr) {
    const bool report=u.last_report_valid && u.last_report_bytes.size()==12;
    const int raw=report ? usb::proto::raw(u.last_report_bytes.data()) : last_raw;
    if (!requested_before && s.ffb_requested) {
      cut={};
      peak=dynamic=0;
    }
    if (requested_before && !s.ffb_requested && !cut.why) {
      const auto& r=s.radio;
      const auto dt=s.now-last_time;
      const unsigned rx=gap_ms ? gap_ms :
          (r.telemetry ? s.now-r.link_health.last_valid_ms : 65535u);
      const auto hid=report ? s.now-u.last_report_ms : 65535u;
      const auto imu=r.telemetry ? unsigned(r.telemetry->imu_age_ms) : 65535u;
      const auto reason=[&]() -> const char* {
        // Prefer the USB task's first recorded event for the live token.
        // The snapshot may still predate the trip by a few milliseconds.
        if (usb_trip) return usb_trip;
        if (s.wheel.stop) return (s.wheel.buttons&(1u<<24)) ? "BTN_PS" : "SHARE";
        if (s.wheel.buttons&kSquare) return "SQUARE";
        if (u.hid_dropped) return "HID_DROP";
        if (u.ffb_errors || u.ffb_state==4 || u.last_error!=usb::Error::None) return "USB_ERR";
        if (u.state!=usb::UsbHostState::NativeReady || !u.interface_claimed) return "USB_GONE";
        if (new_epoch) return "USB_EPOCH";
        if (!report || hid>=usb::proto::lease_ms) return "HID_AGE";
        if (!s.wheel.valid) return "HID";
        if (u.ffb_state==1) return "USB_STOP";
        if (!s.linked()) return "LINK";
        if (!r.remote_state_valid || r.remote_fault ||
            (r.remote_state!=State::Armed && r.remote_state!=State::Disarmed) ||
            (s.local==State::Armed && r.remote_state!=State::Armed)) return "REMOTE";
        if ((r.telemetry->validity&33u)!=33u) return "IMU";
        if (imu>=15) return "IMU_AGE";
        if (!s.spring.gain_pct) return "ZERO_GAIN";
        if (new_token) return "TOKEN";
        if (new_session) return "SESSION";
        if (on && s.local!=State::Armed) return "DISARM";
        if (on && allowed && (!dt || dt>30)) return "LOOP";
        if (allowed && !model_valid) return "MODEL";
        if (rx>=60) return "RADIO";
        return "DRIVER";
      };
      cut={reason(),on,s.now,ms(rx),ms(imu),ms(hid),ms(dt),unsigned(u.ffb_state),
           unsigned(raw),raw-last_raw,command};
    }
    if (s.ffb_active) {
      peak=std::max(peak,unsigned(s.force<0 ? -s.force : s.force));
      dynamic=std::max(dynamic,contribution);
    }
    on=s.ffb_active || (on && s.ffb_requested && s.local==State::Armed);
    last_time=s.now;
    last_raw=raw;
    command=s.force;
  }
 private:
  static unsigned ms(unsigned v) { return std::min(v,65535u); }
  bool on{};
  unsigned last_time{};
  int last_raw{},command{};
};
} // namespace rc::steer
