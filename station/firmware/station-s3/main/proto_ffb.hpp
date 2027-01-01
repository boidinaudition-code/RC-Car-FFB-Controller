#pragma once
#include "ffb_model/model.hpp"
#include "prototype_ffb.hpp"
#include "usb_runtime.hpp"
#include <algorithm>
#include <cstdlib>

namespace rc::prototype {
// One travel allowance for a sustained IMU push. The HID position says
// nothing about the driver's hands. Overshoot cannot buy another stroke.
// Keeping the two sides separate also covers a short sign reversal.
// This only limits the location of a spring. It never requests torque.
struct TurnAnchor {
  int raw{};
  unsigned quiet_ms{};
  void update(int side,int position,bool pushing,unsigned dt,unsigned still_ms) {
    namespace g=g29range;
    if (!raw && !pushing) return;
    if (pushing) quiet_ms=0;
    else {
      quiet_ms=std::min(200u,quiet_ms+dt);
      // Need both a quiet input and a settled rim. Neither wheel speed
      // suppression nor expiry of the hold timer is a new IMU event.
      if (quiet_ms>=200 && still_ms>=200) { *this={}; return; }
    }
    // A stroke starting near centre (or on the opposite side) is already
    // bounded before reaching 18 degrees, even if a HID sample skips it.
    const int candidate=side<0 ? std::clamp(position,g::left(119),g::left(18))
                               : std::clamp(position,g::right(18),g::right(119));
    if (!raw || side*(candidate-raw)<0) raw=candidate;
  }
};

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
    reset_geometry();
    requested_k_=0;
    paused_=false;
    model_.reset();
  }
  int offset10() const { return g29range::angle10(g29range::center+published_offset_); }
  int anchor10() const { return anchor10_; }
  int wall_pct() const { return wall_/10; }
  int reference_pct() const {
    const double v=model_.trace().reference;
    return int(v*100.+(v<0?-.5:.5));
  }
  unsigned requested_k() const { return requested_k_; }
  int drive_state(std::uint32_t now,bool p3) const {
    if (paused_) return 3;
    if (!p3) return 4;
    if (!engaged_) return 0;
    return motion_age(now)>=5000 ? 2 : 1;
  }
  unsigned motion_age(std::uint32_t now) const {
    const unsigned age=now-anchor_ms_;
    return moved_ && age<65535 ? age : 65535u;
  }
  unsigned dynamic_pct() const {
    const double d=model_.trace().dynamic;
    return unsigned((d<0?-d:d)*100.+.5);
  }

  // 'armed' requires both ends confirmed. 'allowed' separately requires safety,
  // the R3 gesture, fresh sensors and the calibrated wheel. A new lease may open
  // only on that edge. Neither data recovery nor changing preferences can open it.
  contracts::FfbOutput step(const usb::UsbRuntimeSnapshot& u,const contracts::FfbInput& input,
                            contracts::SessionIdentity session,bool armed,int center_raw,
                            bool p3=false,bool pause=false,int roll_ddeg=0) {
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
      moved_=engaged_=false;
      previous_=held_base_=0;
      ramp_ms_=input.now_ms;
      ceiling_=imu_ceiling_=0;
      reset_geometry();
    }
    if (epoch_!=u.usb_epoch || center_!=center_raw ||
        session.station_nonce!=session_.station_nonce || session.car_epoch!=session_.car_epoch)
      return off(true);
    if (u.proto_generation!=token_ || p::generation.load()!=token_) return off();

    if (pause || paused_) {
      // Clear the model and motion budget before accepting fresh samples.
      // Keep the true RX timestamp in the USB lease. A held angle must
      // not bring the spring back, even if the IMU is moving vigorously.
      const auto elapsed=input.now_ms-ramp_ms_;
      if (rising || !elapsed || elapsed>30) return off(true);
      model_.reset();
      moved_=engaged_=false;
      anchor_=p::raw(report);
      anchor_ms_=u.last_report_ms;
      ramp_ms_=input.now_ms;
      ceiling_=imu_ceiling_=0;
      reset_geometry();
      previous_=held_base_=0;
      paused_=pause;
      if (pause) {
        requested_k_=0;
        p::mailbox.publish({token_,epoch_,input.now_ms,input.now_ms-input.rx_age_ms,
                            u.last_report_ms,center_,0});
        return {0,true,false,false};
      }
    }
    const int position=p::raw(report);
    if (u.last_report_ms!=anchor_ms_ && (position-anchor_>=8 || anchor_-position>=8)) {
      moved_=true;
      anchor_=position;
      anchor_ms_=u.last_report_ms;
    }
    // The G29 still answers GET_REPORT with a frozen angle after loss of
    // motor power. Require actual motion after ARM and never grow the
    // available range on a stationary axis.
    // With a high stored gain, grow the available range only while the
    // wheel moves. +1 CLIP per 20 ms as on the V5.3 bench. Do not lose
    // the range at a centre crossing. A gain cut lowers it immediately.
    const auto dt=input.now_ms-ramp_ms_;
    ramp_ms_=input.now_ms;
    const bool moving=moved_ && input.now_ms-anchor_ms_<250;
    const unsigned maximum=input.cap_permille*input.settings.gain_pct/100;
    if (moving) ceiling_+=dt*196u; // millionths, 19.6 percentage points/s
    if (ceiling_>maximum*1000u) ceiling_=maximum*1000u;
    // A separate P3 budget grows at up to 1000 points/s on real movement.
    // It never feeds the static spring, even after changing profiles.
    if (!p3) imu_ceiling_=0;
    else if (moving) imu_ceiling_+=std::min<std::uint32_t>(dt,10u)*ffb::kImuRise*1000u;
    imu_ceiling_=std::min(imu_ceiling_,maximum*1000u);
    const auto elapsed=input.now_ms-anchor_ms_;
    const int fade=!moved_ ? 0 : elapsed<4700 ? 300 : elapsed<5000 ? 5000-int(elapsed) : 0;
    if (moving && input.wheel.steering_permille) engaged_=true;
    const unsigned blend=p3 ? (engaged_?unsigned(fade):0u) : 300u;
    auto out=model_.step(input,p3,roll_ddeg,blend);
    if (!out.valid || out.stop_requested || out.command_permille < -p::max_permille ||
        out.command_permille>p::max_permille) return off(true);
    const double mix=p3 ? model_.trace().dynamic*blend/300. : 0.;
    const double size=mix<0?-mix:mix;
    const bool effect=size>.015 && out.command_permille*mix>0;
    const int base=int(maximum*input.settings.center_pct/100);
    const int bound=int(ceiling_/1000u);
    const int add=effect ? int(maximum*size+.5) : 0;
    int cap=bound;
    if (effect) cap=std::max(cap,std::min(int(imu_ceiling_/1000u),bound+add));
    int demand=std::clamp(int(out.command_permille),-cap,cap);
    if (!moving && p3 && moved_) {
      held_base_=std::min(held_base_,base);
      int hold=(input.wheel.steering_permille && demand*input.wheel.steering_permille<0 ?
          held_base_ : 0)+add;
      if (!fade) hold=std::min(hold,std::abs(previous_));
      const int prev=previous_*demand>0 ? std::abs(previous_) : 0;
      hold=std::min(hold,prev+(effect ? int(ffb::kImuRise)*int(std::min<std::uint32_t>(dt,10u)) : int(dt)));
      demand=std::clamp(demand,-hold,hold);
    } else if (!moving) {
      if (previous_*demand<=0) demand=0;
      else if (demand*demand>previous_*previous_) demand=previous_;
    }
    // Signed excursion from the middle. An outward effect at large
    // steering angles will use a separate fixed anchor below.
    const int target=effect ? -int(std::clamp(mix*1.6,-1.,1.)*2175) : 0;
    if (!effect || offset_*target<0) offset_=0;
    // P3 can reach the same 2175-count target in 30 ms at 5 ms/tick.
    constexpr int offset_per_ms=80;
    offset_+=std::clamp(target-offset_,-int(dt)*offset_per_ms,int(dt)*offset_per_ms);
    int neutral=std::clamp(center_+offset_,29768,35768);
    offset_=neutral-center_;
    // Away from a real IMU contribution require the unmodified V8
    // restoring polarity, including the calibrated HID dead zone.
    if (!effect && demand*input.wheel.steering_permille>=0) demand=0;
    unsigned slope=0;
    if(effect && demand && maximum) {
      // More slope at small wheel angles, without changing ordinary K.
      const double part=std::min(size,double(std::abs(demand))/maximum);
      slope=unsigned(std::min(15.,part*28.));
    }
    const int contact=wall_;
    wall_=0;
    if (moved_ && center_==g29range::center && p::max_permille==1000) {
      const int w=g29range::contact(position,contact);
      if (w && (w*demand<=0 || std::abs(w)>=std::abs(demand))) {
        wall_=demand=w;
        neutral=center_;
        slope=0;
        offset_=0;
      }
    }
    p::Lease next{token_,epoch_,input.now_ms,input.now_ms-input.rx_age_ms,
                  u.last_report_ms,neutral,demand,slope,wall_!=0};
    // Capture before velocity attenuation. Keep the ceiling through
    // a wall contact, damping, a short reversal and the inactivity fade.
    // The usual live effort checks still gate every single USB packet.
    const int side=-model_.trace().imu_direction;
    if (p3 && engaged_ && center_==g29range::center) {
      left_.update(-1,position,side<0,dt,elapsed);
      right_.update(1,position,side>0,dt,elapsed);
    } else {
      left_={};
      right_={};
    }
    const int origin=position<=g29range::left(18) ? left_.raw :
                     position>=g29range::right(18) ? right_.raw : 0;
    anchor10_=origin ? g29range::angle10(origin) : 0;
    if (origin && blend && !wall_ && effect && side*demand<0 && side*offset_>0 &&
        side*(position-center_)>0 && position>g29range::left(119) && position<g29range::right(119))
      next.turn_origin=origin;
    const unsigned limit=next.turn_origin ? p::turn_clip(next,position) :
        wall_?p::wall_clip(demand,position):p::clip(demand,neutral,position);
    published_offset_=next.target_raw()-center_;
    if (next.turn_origin) next.turn_limit=limit;
    if (!limit) {
      next.command=0;
      next.turn_origin=0;
      next.turn_limit=0;
    }
    previous_=limit && !wall_ ? demand:0; // the wall cannot charge the IMU or centre
    if (p3 && moving && !wall_) {
      held_base_=std::min(bound,base);
    }
    // Station-side request only. USB checks the latest HID report again.
    requested_k_=p::packet(next,position,false)[4]&15u;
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
  bool saw_disarmed_{},fault_{},moved_{},engaged_{},paused_{};
  unsigned token_{},epoch_{};
  std::uint32_t anchor_ms_{},ramp_ms_{},ceiling_{};
  unsigned imu_ceiling_{},requested_k_{};
  void reset_geometry() {
    left_={};
    right_={};
    wall_=offset_=published_offset_=anchor10_=0;
  }
  TurnAnchor left_{},right_{};
  int offset_{},wall_{},published_offset_{},anchor10_{};
  int center_{},anchor_{},previous_{},held_base_{};
  contracts::SessionIdentity session_{};
  ffb::Model model_{};
};
} // namespace rc::prototype
