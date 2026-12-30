#pragma once
#include "steering.hpp"
#include "tuning_store.hpp"

namespace rc::steer {
// Le CYD rend le snapshot v5. Toutes les actions proviennent du G29.
// Deux pages de réglages, rangées dans l'ordre du CYD déjà installé.
class TuningMenu {
 public:
  template<class Store> void begin(Store& store) { save_error_=!store.begin(values_); }
  bool drive_page() const { return page_==1 && !editing_; }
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
    const auto blocked=kStopButtons|kSquare|kR3|kOptions|kPaddles;
    if(visible && !(s.wheel.buttons&blocked)) {
      // Un cran peut se trouver entièrement dans un lot de rapports.
      // Les doublons GET_REPORT ne constituent pas de nouveaux fronts.
      for(const auto& e:u.hid_batch) observe(e.data.data(),e.size,s.now);
      observe(u.last_report_bytes.data(),u.last_report_bytes.size(),s.now);
    } else {
      synced_=false;
      if(s.wheel.buttons&kSquare) home();
    }
    s.spring=values_.profiles[values_.active];
    s.profile=values_.active;
    s.page=page_;
    s.row=page_==2 || page_==3 ? row_ : 255;
    s.edit=editing_?param():0;
    s.candidate=editing_?draft_:0;
    s.armable=s.armable && drive_page();
    s.revision=revision_;
    s.saved=saved_;
    s.save_error=save_error_;
  }

  template<class Store>
  void persist(Store& store,const Status& s,const usb::UsbRuntimeSnapshot& u) {
    // Une seule écriture par série de validations. Aucune écriture avec
    // véhicule armé, effet en cours ou geste OPTIONS en préparation.
    if(!dirty() || s.local!=State::Disarmed || s.ffb_active || u.ffb_state ||
       !s.linked() || s.radio.remote_state!=State::Disarmed || !s.wheel.valid ||
       s.wheel.options || s.now-last_change_<400 ||
       (retried_ && s.now-last_try_<5000)) return;
    last_try_=s.now;
    save_error_=!store.save(values_);
    retried_=save_error_;
    if(!save_error_) saved_=revision_;
  }

 private:
  static constexpr unsigned accept=(1u<<0)|(1u<<23);
  static constexpr unsigned back=1u<<2, top=1u<<3;
  static constexpr unsigned inc=(1u<<21)|(1u<<19);
  static constexpr unsigned dec=(1u<<22)|(1u<<20);
  static constexpr unsigned handled=accept|back|top|inc|dec;
  static constexpr unsigned char ids[6]={5,6,7,8,9,1};
  Tuning values_{};
  std::uint32_t revision_=1,saved_=1,last_change_{},last_try_{},epoch_{};
  unsigned page_=1,row_{},buttons_{},hat_=8;
  int draft_{};
  bool editing_{},synced_{},armed_{},save_error_{},retried_{};

  void home() { page_=1; row_=0; editing_=false; }
  unsigned param() const { return page_==2?row_+1:page_==3?ids[row_]:0; }
  std::uint8_t& field() {
    auto& p=values_.profiles[values_.active];
    switch(param()) {
      case 2: return values_.active;
      case 5: return p.center_pct;
      case 6: return p.damping_pct;
      case 7: return p.lateral_pct;
      case 8: return p.yaw_pct;
      case 9: return p.road_pct;
      default:return p.gain_pct;
    }
  }
  void adjust(int direction) {
    const bool profile=param()==2;
    draft_=std::clamp(draft_+direction*(profile?1:5),0,profile?2:100);
    // En conduite chaque validation ne déplace le gain que d'un cran.
    if(armed_) draft_=std::clamp(draft_,int(field())-5,int(field())+5);
  }
  void observe(const std::uint8_t* p,unsigned n,std::uint32_t now) {
    const auto r=g29::decode_native_report(p,n);
    if(!r || !r->dpad_is_valid()) { synced_=false; return; }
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
    if(press&top) { home(); return; }
    if(press&back) {
      if(editing_) editing_=false;
      else home();
      return;
    }
    if((b&~handled) || (b && hat!=8) || (b && (b&(b-1)))) return;
    if(editing_) {
      if(press&accept) {
        auto& dst=field();
        if(int(dst)!=draft_) {
          dst=static_cast<std::uint8_t>(draft_);
          ++revision_;
          last_change_=now;
          retried_=false;
        }
        editing_=false;
      } else if((press&inc) || move==0 || move==2) adjust(1);
      else if((press&dec) || move==4 || move==6) adjust(-1);
      return;
    }
    if(move==2 || move==6) {
      // Seules les pages prises en charge par cette station sont proposées.
      const unsigned order[4]={1,2,armed_?4u:3u,4};
      const unsigned count=armed_?3:4;
      unsigned i=0;
      while(i<count && order[i]!=page_) ++i;
      page_=order[(i+(move==2?1:count-1))%count];
      row_=0;
      return;
    }
    if(page_!=2 && page_!=3) return;
    const unsigned rows=page_==3?6:(armed_?1:2);
    if(move==0 || move==4) row_=(row_+(move==4?1:rows-1))%rows;
    else if(press&accept) { draft_=field(); editing_=true; }
  }
};
} // namespace rc::steer
