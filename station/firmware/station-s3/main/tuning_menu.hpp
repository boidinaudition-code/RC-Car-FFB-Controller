#pragma once
#include "steering.hpp"
#include "tuning_store.hpp"

namespace rc::steer {
// Les commandes sont traitées à la cadence de la S3, indépendamment du
// rafraîchissement du CYD. Le CYD ne peut qu'afficher le résultat.
class TuningMenu {
 public:
  template<class Store> void begin(Store& store) { save_error_=!store.begin(values_); }
  bool drive_page() const { return page_==drive; }
  const Tuning& values() const { return values_; }
  bool dirty() const { return revision_!=saved_; }
  bool save_error() const { return save_error_; }

  void step(const usb::UsbRuntimeSnapshot& u,Status& s,bool display) {
    const bool armed=s.local==State::Armed;
    const bool idle=s.local==State::Disarmed;
    const bool visible=display && s.wheel.valid && !s.wheel.stop && s.linked() &&
          (idle || armed) && s.radio.remote_state_valid &&
          s.radio.remote_state==s.local && !s.radio.remote_fault;
    if(!visible || epoch_!=u.usb_epoch || armed!=armed_) {
      home();
      synced_=false;
      epoch_=u.usb_epoch;
      armed_=armed;
    }
    // Une coupure du CYD seul ne doit pas accélérer la transition en cours.
    if(!armed || s.now-ramp_start_>=ramp_ms) ramp_=false;
    if(s.now-notice_start_>=notice_ms) notice_=Screen::Offline;
    const auto blocked=kStopButtons|kSquare|kR3|kOptions|kPaddles;
    if(visible && !(s.wheel.buttons&blocked)) {
      // Un appui bref peut se trouver entièrement dans un lot. Le dernier
      // rapport répété et les doublons GET_REPORT ne créent aucun front.
      for(const auto& e:u.hid_batch) observe(e.data.data(),e.size,e.timestamp_ms,s);
      observe(u.last_report_bytes.data(),u.last_report_bytes.size(),u.last_report_ms,s);
    } else {
      synced_=triangle_=false;
      notice_=Screen::Offline;
      if(s.wheel.buttons&kSquare) home();
    }
    s.target=selected();
    s.spring=applied(s.now);
    s.profile=values_.active;
    s.page=page_;
    s.row=page_==settings ? row_ : 255;
    s.edit=editing_?param():0;
    s.candidate=editing_?draft_:0;
    s.armable=s.armable && drive_page() && !triangle_;
    s.revision=revision_;
    s.saved=saved_;
    s.save_error=save_error_;
    s.menu_event=triangle_?Screen::HoldDiag:notice_;
    s.diag_progress=triangle_?progress(HoldAction::None,u.last_report_ms-triangle_start_).percent:0;
  }

  template<class Store>
  void persist(Store& store,const Status& s,const usb::UsbRuntimeSnapshot& u) {
    // Une seule écriture par série de validations, uniquement désarmé.
    if(!dirty() || s.local!=State::Disarmed || s.ffb_active || u.ffb_state ||
       !s.linked() || s.radio.remote_state!=State::Disarmed || !s.wheel.valid ||
       s.wheel.options || s.now-last_change_<400 ||
       (retried_ && s.now-last_try_<5000)) return;
    last_try_=s.now;
    save_error_=!store.save(values_);
    retried_=save_error_;
    if(!save_error_) {
      saved_=revision_;
      if(page_==settings && !editing_) notify(Screen::Saved,s.now);
    } else if(!editing_ && page_!=diag && !triangle_) notify(Screen::SaveError,s.now);
  }

 private:
  static constexpr unsigned drive=1,settings=3,diag=4;
  // Indices de boutons du rapport natif C24F après retrait du D-pad.
  static constexpr unsigned accept=(1u<<0)|(1u<<23);
  static constexpr unsigned back=1u<<2, top=1u<<3, l3=1u<<11;
  static constexpr unsigned plus=1u<<19, minus=1u<<20;
  static constexpr unsigned dial_cw=1u<<21, dial_ccw=1u<<22;
  static constexpr unsigned handled=accept|back|top|l3|plus|minus|dial_cw|dial_ccw;
  static constexpr unsigned char ids[6]={1,5,6,7,8,9};
  static constexpr unsigned ramp_ms=500,notice_ms=1200;
  Tuning values_{};
  std::uint32_t revision_=1,saved_=1,last_change_{},last_try_{},epoch_{};
  std::uint32_t triangle_start_{},ramp_start_{},notice_start_{};
  ProfileSettings from_{};
  Screen notice_{};
  unsigned page_=drive,row_{},buttons_{},hat_=8;
  int draft_{};
  bool editing_{},synced_{},armed_{},save_error_{},retried_{},triangle_{},ramp_{};

  void home() {
    page_=drive;
    row_=0;
    editing_=triangle_=false;
    notice_=Screen::Offline;
  }
  void notify(Screen screen,std::uint32_t now) {
    notice_=screen;
    notice_start_=now;
  }
  void changed(std::uint32_t now) {
    ++revision_;
    last_change_=now;
    retried_=false;
  }
  const ProfileSettings& selected() const { return values_.profiles[values_.active]; }
  ProfileSettings applied(std::uint32_t now) const {
    const auto& to=selected();
    if(!ramp_) return to;
    const unsigned t=std::min<unsigned>(now-ramp_start_,ramp_ms);
    const auto mix=[t](unsigned a,unsigned b) {
      // Les six paramètres envoyés au modèle doivent rester multiples de 5.
      // Le dernier cran, y compris un gain nul, est appliqué à 500 ms.
      const int delta=int(b)-int(a);
      return static_cast<std::uint8_t>(int(a)+5*(delta*int(t)/(5*int(ramp_ms))));
    };
    return {mix(from_.gain_pct,to.gain_pct),mix(from_.center_pct,to.center_pct),
            mix(from_.damping_pct,to.damping_pct),mix(from_.lateral_pct,to.lateral_pct),
            mix(from_.yaw_pct,to.yaw_pct),mix(from_.road_pct,to.road_pct)};
  }
  void next_profile(const Status& s) {
    // feet_off couvre le lot entier, même une pédale déjà remontée.
    if(!s.wheel.feet_off) { notify(Screen::ProfilePedals,s.now); return; }
    // En cas de second appui rapide, repartir de la force intermédiaire.
    from_=applied(s.now);
    ramp_=armed_;
    ramp_start_=s.now;
    values_.active=(values_.active+1)%3;
    changed(s.now);
    notify(Screen::Profile,s.now);
  }
  void gain(int delta,std::uint32_t now) {
    auto& value=values_.profiles[values_.active].gain_pct;
    const auto next=std::clamp(int(value)+delta,0,100);
    if(next==value) return;
    value=static_cast<std::uint8_t>(next);
    changed(now);
    notify(delta>0?Screen::GainUp:Screen::GainDown,now);
  }
  unsigned param() const { return ids[row_]; }
  std::uint8_t& field() {
    auto& p=values_.profiles[values_.active];
    switch(param()) {
      case 5: return p.center_pct;
      case 6: return p.damping_pct;
      case 7: return p.lateral_pct;
      case 8: return p.yaw_pct;
      case 9: return p.road_pct;
      default:return p.gain_pct;
    }
  }
  void observe(const std::uint8_t* p,unsigned n,std::uint32_t ms,const Status& s) {
    const auto r=g29::decode_native_report(p,n);
    if(!r || !r->dpad_is_valid()) { synced_=triangle_=false; return; }
    const auto b=r->buttons_mask;
    const auto press=(b&~buttons_)&handled;
    const unsigned hat=r->dpad;
    const unsigned move=hat_==8?hat:8;
    buttons_=b;
    hat_=hat;
    if(!synced_) {
      if(!b && hat==8) synced_=true;
      return;
    }
    if(b!=top || hat!=8) triangle_=false;
    if((b&~handled) || (b && hat!=8) || (b && (b&(b-1)))) return;
    if(armed_ && !(b&(l3|plus|minus))) return;
    if(b==top) {
      if(press&top) {
        if(!drive_page()) { home(); return; }
        notice_=Screen::Offline;
        triangle_=true;
        triangle_start_=ms;
      }
      // Le temps provient exclusivement de rapports USB valides.
      if(triangle_ && ms-triangle_start_>=kHoldMs) {
        triangle_=false;
        page_=diag;
      }
      return;
    }
    if(press&back) {
      if(editing_) editing_=false;
      else home();
      return;
    }
    if(drive_page()) {
      if(press&l3) next_profile(s);
      else if(press&plus) gain(5,s.now);
      else if(press&minus) gain(-5,s.now);
      else if(!armed_ && (move==2 || move==6)) {
        home();
        page_=settings;
      }
      return;
    }
    if(page_!=settings) return;
    if(editing_) {
      if(press&accept) {
        auto& dst=field();
        if(int(dst)!=draft_) {
          dst=static_cast<std::uint8_t>(draft_);
          changed(s.now);
        }
        editing_=false;
      } else if((press&(dial_cw|plus)) || move==0 || move==2) draft_=std::min(100,draft_+5);
      else if((press&(dial_ccw|minus)) || move==4 || move==6) draft_=std::max(0,draft_-5);
      return;
    }
    if(move==2 || move==6) home();
    else if(move==0 || move==4) row_=(row_+(move==4?1:5))%6;
    else if(press&accept) { notice_=Screen::Offline; draft_=field(); editing_=true; }
  }
};
} // namespace rc::steer
