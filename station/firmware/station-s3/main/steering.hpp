#pragma once
#include "g29_input/g29_input.hpp"
#include "radio/session.hpp"
#include "usb_runtime.hpp"
#include <algorithm>
#include <cstdint>

#if !defined(RC_PEDALS_BENCH) || defined(RC_CONTROLS_QUALIFIED) || defined(RC_FFB_QUALIFIED)
#error "Use the dedicated RC_PEDALS_BENCH profile"
#endif

namespace rc::steer {
using namespace contracts;

constexpr int kLeft=26483, kCenter=33007, kRight=39899, kDeadband=400;
constexpr unsigned kHidMaxMs=100;
constexpr unsigned kStopButtons=(1u<<24)|(1u<<8); // PS ou Share
constexpr unsigned kOptions=1u<<9;
constexpr unsigned kR3=1u<<10, kSquare=1u<<1;
// Gain, centre, amortissement, accélération latérale, lacet et bosses.
constexpr ProfileSettings kSpring{5,5,5,5,5,5};
constexpr unsigned kLeftPaddle=1u<<5, kRightPaddle=1u<<4;
constexpr unsigned kPaddles=kLeftPaddle|kRightPaddle;
constexpr unsigned kRestMs=500, kHoldMs=1000;
constexpr unsigned kPedalDeadband=8; // G29 natif, 255 au repos
constexpr std::uint16_t kMaxThrottle=100; // V6, points de pourcentage de la pédale
constexpr std::uint16_t pedal(std::uint8_t raw) {
  constexpr unsigned span=255-kPedalDeadband;
  return raw>=span ? 0 : std::uint16_t(((span-raw)*1000u+span/2)/span);
}

// +1000 à gauche, -1000 à droite. Les deux demi-courses sont asymétriques.
constexpr std::int16_t normalize(std::uint16_t raw) {
  const int delta=kCenter-int(raw);
  const int distance=(delta>0 ? delta : -delta)-kDeadband;
  if (distance<=0) return 0;
  const int span=(delta>0 ? kCenter-kLeft : kRight-kCenter)-kDeadband;
  const int magnitude=std::min(1000,(distance*1000+span/2)/span);
  return static_cast<std::int16_t>(delta>0 ? magnitude : -magnitude);
}

constexpr std::uint16_t percent(std::uint16_t permille) {
  return std::uint16_t((permille+5u)/10u);
}

struct Wheel {
  bool valid{}, stop{};
  std::uint16_t raw{};
  std::int16_t steering{};
  std::uint16_t accelerator{}, brake{}; // axes normalisés du CYD, 0..1000
  std::uint16_t peak_brake{};          // inclut les appuis brefs du lot USB
  bool options{}, neutral{}, interrupted{};
  unsigned paddles{};
  bool feet_off{};
  unsigned buttons{};
  bool r3{}, r3_neutral{}, r3_interrupted{};
};

inline Wheel sample(const usb::UsbRuntimeSnapshot& u, std::uint32_t now) {
  const auto& d=u.device;
  if (u.state!=usb::UsbHostState::NativeReady || !u.interface_claimed || u.compat_mode ||
      !u.usb_epoch || u.stop_epoch!=u.usb_epoch || !u.stop_sequence ||
      u.last_error!=usb::Error::None || (u.ffb_state!=0 && u.ffb_state!=1 && u.ffb_state!=3) || u.ffb_errors ||
      !u.hid_batch_valid || !u.last_report_valid || now-u.last_report_ms>=kHidMaxMs ||
      !d.has_interface_0 || d.vid!=g29::kVendorLogitech || d.pid!=g29::kPidNative ||
      d.bcd_device!=0x6401 || d.in_ep!=g29::kEndpointIn || d.out_ep!=g29::kEndpointOut ||
      d.in_mps!=16 || d.out_mps!=64) return {};

  const auto latest=g29::decode_native_report(u.last_report_bytes.data(),u.last_report_bytes.size());
  if (!latest || !latest->dpad_is_valid() || (u.last_report_bytes[3]&0xe0)) return {};
  unsigned buttons=latest->buttons_mask;
  auto brake=pedal(latest->pedals[1]);
  auto peak=brake;
  // Conserver toute interruption observée dans les rapports du même cycle.
  bool neutral=true, saw_up=false, interrupted=false, feet_off=true;
  bool r3_neutral=true, r3_up=false, r3_interrupted=false;
  const auto observe=[&](const g29::RawReport& r) {
    const auto x=normalize(r.steering_le16);
    if(pedal(r.pedals[0]) || pedal(r.pedals[1])) feet_off=false;
    if (x < -60 || x > 60 || pedal(r.pedals[0]) || pedal(r.pedals[1]) ||
        !r.dpad_is_neutral() || (r.buttons_mask & ~kOptions)) neutral=false;
    if(x < -60 || x > 60 || !feet_off || !r.dpad_is_neutral() ||
       (r.buttons_mask & ~kR3)) r3_neutral=false;
    if(!(r.buttons_mask & kR3)) r3_up=true;
    else if(r3_up) r3_interrupted=true;
    if (!(r.buttons_mask & kOptions)) saw_up=true;
    else if (saw_up) interrupted=true;
  };
  // Conserver un appui bref même si le dernier rapport indique déjà le relâchement.
  for (const auto& event:u.hid_batch) {
    if (event.epoch!=u.usb_epoch || now-event.timestamp_ms>=kHidMaxMs) return {};
    const auto report=g29::decode_native_report(event.data.data(),event.size);
    if (!report || !report->dpad_is_valid() || (event.data[3]&0xe0)) return {};
    observe(*report);
    buttons|=report->buttons_mask;
    peak=std::max(peak,pedal(report->pedals[1]));
  }
  observe(*latest);
  return {true,(buttons&kStopButtons)!=0,latest->steering_le16,normalize(latest->steering_le16),
          pedal(latest->pedals[0]),brake,peak,(latest->buttons_mask&kOptions)!=0,
          neutral,interrupted,buttons&kPaddles,feet_off,buttons,
          (latest->buttons_mask&kR3)!=0,r3_neutral,r3_interrupted};
}

// Limiter les messages réellement remis à ESP-NOW, y compris si l'appelant change.
class SteeringBackend final : public radio::Backend {
 public:
  explicit SteeringBackend(radio::Backend& peer) : peer_(peer) {}
  void set_sport(bool enabled) { sport_=enabled; }
  bool encrypted_peer_ready() const override { return peer_.encrypted_peer_ready(); }
  bool fresh_nonce(std::uint64_t& n) override { return peer_.fresh_nonce(n); }
  bool try_send(Bytes bytes) override {
    const auto decoded=codec_.decode_radio(bytes,Direction::StationToCar);
    if (!decoded.value) return false;
    const auto& frame=*decoded.value;
    if (frame.header.type==RadioType::Command) {
      const auto* c=std::get_if<Command>(&frame.payload);
      if (!c || c->accelerator>kMaxThrottle || c->brake>1000 || (c->brake && c->accelerator)) return false;
      const auto b=c->brake;
      const bool rev=sport_ && (b==3 || (b%10==2 && b<=402));
      if (!rev && b!=1 && b%10) return false;
      if (c->flags!=kCommandRun &&
          ((c->flags && c->flags!=kCommandStop && c->flags!=kCommandArm) ||
           c->steering || c->accelerator || c->brake)) return false;
    } else if (frame.header.type!=RadioType::Hello && frame.header.type!=RadioType::Confirm) {
      return false;
    }
    return peer_.try_send(bytes);
  }
 private:
  bool sport_{};
  radio::Backend& peer_;
  wire::Codec codec_{};
};

struct Status {
  std::uint32_t now{};
  Wheel wheel{};
  radio::Observation radio{};
  State local{State::Disarmed};
  bool armable{}, reverse{};
  bool imu_ok{}, ffb_available{}, ffb_requested{}, ffb_active{};
  std::int16_t force{}; // Consigne signée en % pour la jauge UART v5
  ProfileSettings spring=kSpring;
  std::uint8_t profile{},page{1},row{255};
  std::uint16_t edit{};
  std::int32_t candidate{};
  std::uint32_t revision{},saved{};
  bool save_error{};
  bool linked() const {
    return radio.session.valid && radio.telemetry && radio.link_health.valid &&
           radio.ack_health.valid && radio.ack_health.progressing;
  }
};

inline bool confirmed(const radio::Observation& obs,std::uint32_t epoch) {
  const auto& a=obs.arm_request;
  const auto& b=obs.arm_confirmation;
  return a.valid && b.valid && a.session.valid && b.session.valid && obs.session.valid &&
         a.input_epoch==epoch && b.input_epoch==epoch &&
         a.arm_seq==b.arm_seq && a.sent_ms==b.arm_sent_ms &&
         a.session.station_nonce==obs.session.station_nonce && b.session.station_nonce==obs.session.station_nonce &&
         a.session.car_epoch==obs.session.car_epoch && b.session.car_epoch==obs.session.car_epoch &&
         (b.ack_kind==ArmAckKind::Arm || b.ack_kind==ArmAckKind::PostArmNeutral);
}

// Le maintien ne peut pas commencer pendant la négociation, ni pendant une
// perte de liaison. Seul un relâchement volontaire déclenche la demande.
template<class Peer>
class Bridge {
 public:
  explicit Bridge(Peer& peer)
      : peer_(peer), guarded_(peer), session_(radio::Role::Station,guarded_) {}

  void set_sport(bool enabled) { sport_=enabled; guarded_.set_sport(enabled); }

  Status step(const usb::UsbRuntimeSnapshot& u, std::uint32_t now,bool drive_page=true) {
    auto wheel=sample(u,now);
    if (u.hid_dropped!=dropped_) {
      dropped_=u.hid_dropped;
      wheel={};
    }
    if (!wheel.valid || wheel.stop || (epoch_ && epoch_!=u.usb_epoch)) {
      cancel(now);
      now=peer_.poll(session_,now);
      return {now,wheel,{}};
    }
    epoch_=u.usb_epoch;
    now=peer_.poll(session_,now);
    // L'horloge de poll inclut les réceptions en file. Vérifier à nouveau avant TX.
    if (now-u.last_report_ms>=kHidMaxMs) {
      cancel(now);
      return {now,{},{}};
    }
    const auto obs=session_.observation(now);
    if (!obs.session.valid) {
      reset_gesture();
      if ((!negotiating_ || now-started_>=radio::kHandshakeTimeoutMs+50) &&
          peer_.tx_available()) {
        negotiating_=session_.begin(now);
        started_=now;
        if (negotiating_) session_.tick(now);
      }
      return {now,wheel,{}};
    }
    Status status{now,wheel,obs};
    const bool healthy=status.linked() && obs.remote_state_valid && !obs.remote_fault &&
        obs.telemetry->firmware_version==(sport_?0x70001u:0x70000u);
    const bool neutral_reply=healthy && (obs.telemetry->validity&8) && obs.telemetry->esc_pwm_us==1500;
    if (session_.take_service() || !status.linked()) {
      cancel(now);
      return {now,wheel,{}};
    }
    if (phase_==Phase::Run) {
      if (!healthy || obs.remote_state!=State::Armed) {
        cancel(now);
        return {now,wheel,{}};
      }
      if (shifting_ && neutral_reply && now-obs.command_ack_sent_ms<=now-shift_ms_)
        shifting_=false;
      if (sport_) select_direction(wheel,neutral_reply,now);
      if (wheel.peak_brake) release_required_=true;
      pending_brake_=std::max(pending_brake_,wheel.peak_brake);
    } else if (phase_==Phase::Pending || phase_==Phase::Confirmed) {
      if (!neutral_reply || !wheel.neutral || wheel.options ||
          (obs.remote_state!=State::Armed && obs.remote_state!=State::Disarmed) ||
          (phase_==Phase::Confirmed && obs.remote_state!=State::Armed)) {
        cancel(now);
        return {now,wheel,{}};
      }
      if (obs.remote_state==State::Armed && confirmed(obs,epoch_)) phase_=Phase::Confirmed;
    } else if (!drive_page || !neutral_reply || obs.remote_state!=State::Disarmed || !wheel.neutral) {
      reset_gesture();
      if (obs.remote_state==State::Armed) {
        cancel(now);
        return {now,wheel,{}};
      }
    } else {
      gesture(wheel,u.last_report_ms);
    }

    if ((negotiating_ || now-last_tx_>=radio::kNominalPeriodMs) && peer_.tx_available()) {
      negotiating_=false;
      Command c{};
      if (phase_==Phase::Request) c.flags=kCommandArm;
      if (phase_==Phase::Confirmed) c.flags=kCommandRun; // première commande neutre
      if (phase_==Phase::Run) {
        c.flags=kCommandRun;
        c.steering=wheel.steering;
        // La valeur 1 signifie « neutre imposé » tant que le pied reste sur les gaz.
        if (shifting_) {
          // Répéter le nouveau sens au neutre jusqu'à son acquittement par le D1.
          c.brake=reverse_?2:0;
        } else if (reverse_) {
          // L'accélérateur commande l'AR dans la plage 1500..1300 µs.
          // Aucune double impulsion ni transition automatique de frein à recul.
          if (pending_brake_ || (release_required_ && wheel.accelerator)) c.brake=3;
          else c.brake=2+10*((percent(wheel.accelerator)*40u+50u)/100u);
        } else if (pending_brake_) c.brake=std::max<std::uint16_t>(1,percent(pending_brake_)*10u);
        else if (release_required_ && wheel.accelerator) c.brake=1;
        else c.accelerator=percent(wheel.accelerator);
      }
      if (!session_.send_command(c,now,epoch_)) {
        cancel(now);
        return {now,wheel,{}};
      }
      if (phase_==Phase::Request) phase_=Phase::Pending;
      if (phase_==Phase::Confirmed) phase_=Phase::Run;
      if ((!c.brake || c.brake==2) && !wheel.accelerator) release_required_=false;
      pending_brake_=0;
      last_tx_=now;
    }
    status.reverse=reverse_;
    status.armable=phase_==Phase::Ready || phase_==Phase::Hold;
    if (phase_==Phase::Run) status.local=State::Armed;
    else if (phase_==Phase::Request || phase_==Phase::Pending || phase_==Phase::Confirmed)
      status.local=State::ArmPending;
    else if (!healthy || obs.remote_state==State::Failsafe) status.local=State::Failsafe;
    return status;
  }

 private:
  enum class Phase { Rest, Settling, Ready, Hold, Request, Pending, Confirmed, Run };
  // Une pression n'est jamais mise en file. Après une pression invalide,
  // relâcher les deux palettes avant de refaire un choix.
  void select_direction(const Wheel& w,bool neutral_reply,std::uint32_t now) {
    const bool fresh=w.paddles && !paddle_down_;
    paddle_down_=w.paddles!=0;
    if (!w.feet_off || !neutral_reply || pending_brake_ || release_required_) {
      resting_=false;
      return;
    }
    if (!resting_) { resting_=true; rest_since_=now; }
    if (!fresh || now-rest_since_<kRestMs || w.paddles==kPaddles) return;
    const bool requested=w.paddles==kLeftPaddle;
    if(requested!=reverse_) {
      reverse_=requested;
      shifting_=true;
      shift_ms_=now;
      rest_since_=now;
    }
  }
  void reset_gesture() {
    shifting_=reverse_=paddle_down_=resting_=false;
    phase_=Phase::Rest;
    pending_brake_=0;
    release_required_=false;
  }
  void gesture(const Wheel& w,std::uint32_t ms) {
    if (phase_==Phase::Rest && !w.options) {
      phase_=Phase::Settling; since_=ms;
    }
    if (phase_==Phase::Settling) {
      if (ms-since_>=kRestMs) phase_=Phase::Ready;
      else if (w.options) reset_gesture();
    }
    if (phase_==Phase::Ready && w.options) {
      phase_=Phase::Hold; since_=ms;
    } else if (phase_==Phase::Hold) {
      if (w.interrupted) reset_gesture();
      else if (!w.options) phase_=ms-since_>=kHoldMs ? Phase::Request : Phase::Rest;
    } else if (phase_==Phase::Request && w.options) reset_gesture();
  }
  void cancel(std::uint32_t now) {
    reset_gesture();
    if (!epoch_) return;
    if (session_.observation(now).session.valid && peer_.tx_available())
      session_.send_command({0,0,0,kCommandStop},now,epoch_);
    session_.invalidate(); // Un STOP perdu laisse le délai de réception du D1 s'appliquer.
    negotiating_=false;
    epoch_=0;
  }
  Peer& peer_;
  SteeringBackend guarded_;
  radio::Session session_;
  Phase phase_{Phase::Rest};
  bool negotiating_{}, release_required_{};
  bool sport_{}, reverse_{}, paddle_down_{}, resting_{};
  bool shifting_{};
  std::uint32_t rest_since_{}, shift_ms_{};
  std::uint16_t pending_brake_{};
  std::uint32_t epoch_{}, dropped_{}, started_{}, last_tx_{}, since_{};
};

inline Snapshot panel_snapshot(const Status& status, bool rendered) {
  Snapshot s{};
  s.local_state=status.local;
  s.wheel_range_deg=180;
  // Le CYD historique tolère uniquement 0..20 et affiche « -- » sans plafond
  // voiture. Le D1 applique la course entière aux deux axes.
  s.accel_limit_pct=10;
  s.brightness_pct=80;
  s.flags=64;
  if (!status.ffb_requested) s.flags|=2048;
  s.ffb_preference=status.ffb_requested;
  // L'ancien CYD accepte un maximum de 150 dans les champs de la jauge.
  // Les deux champs sont exprimés sur la même échelle de 0 à 100.
  s.ffb_cap_permille=status.ffb_available?100:0;
  s.profile_id=status.profile;
  s.page=status.page;
  s.selection=status.row;
  s.ui_mode=status.edit?1:0;
  s.edit_param=status.edit;
  s.candidate=status.candidate;
  s.param_revision=status.revision;
  s.saved_revision=status.saved;
  if (status.revision!=status.saved) s.flags|=256;
  s.gain_pct=status.spring.gain_pct;
  s.center_pct=status.spring.center_pct;
  s.damping_pct=status.spring.damping_pct;
  s.lateral_pct=status.spring.lateral_pct;
  s.yaw_pct=status.spring.yaw_pct;
  s.road_pct=status.spring.road_pct;
  if (status.ffb_active) {
    s.flags|=8;
    s.validity|=4;
    s.ffb_permille=status.force;
    if (status.force) s.flags|=16;
  }
  if (rendered) s.flags|=32;
  if (status.armable) s.flags|=4096;
  if (status.local==State::Disarmed && !status.wheel.neutral) s.reason=Reason::NotNeutral;
  if (status.wheel.valid) {
    s.flags|=1; // USB_OK
    s.validity|=2; // INPUT_AXES
    s.steering=status.wheel.steering;
    s.accel=status.wheel.accelerator;
    s.brake=status.wheel.brake;
  } else s.flags|=1024; // BENCH masque une direction non disponible.
  if (status.linked()) {
    const auto& t=*status.radio.telemetry;
    s.flags|=2;
    s.validity|=65; // état voiture et âge de la télémétrie
    s.car_state=t.state;
    s.car_fault=t.fault_mask;
    s.telemetry_age_ms=static_cast<std::uint16_t>(status.now-status.radio.link_health.last_valid_ms);
    if (status.imu_ok) {
      s.flags|=4;
      s.validity|=16|1024;
      s.ay_cms2=t.ay;
      s.yaw_ddeg_s=t.gz;
      s.imu_age_ms=t.imu_age_ms;
    }
    if (t.validity&4) { s.validity|=256; s.steering_pwm_us=t.steering_pwm_us; }
    if (t.validity&8) { s.validity|=512; s.esc_pwm_us=t.esc_pwm_us; }
    if (t.validity&16) { s.validity|=32; s.rssi=t.rssi; }
  } else if (!status.wheel.valid) s.reason=Reason::Usb;
  else s.reason=status.wheel.stop ? Reason::Stop : Reason::Link;
  if(status.save_error && status.local==State::Disarmed && status.linked() && !status.wheel.stop)
    s.reason=Reason::SaveFailed;
  return s;
}
} // namespace rc::steer
