#include "ffb_model/model.hpp"
#include "ffb_model/preview.hpp"
#include "contracts/parameters.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace rc;
void check(bool value, const char* message) {
  if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
void near(double a, double b, const char* message) { check(std::abs(a-b)<1e-12,message); }
ffb::Input base() {
  ffb::Input i; i.allowed=i.input_valid=i.imu_valid=true;
  i.settings=contracts::kProfileDefaults[0]; i.cap_permille=50; i.imu_age_ms=4;
  return i;
}
int main() {
  for (auto profile:contracts::kProfileDefaults) {
    auto replay=ffb::preview(profile);
    check(replay.valid && replay.stale_stop && replay.peak>0 && replay.peak<=replay.cap,"preview bounds");
    for (int peak:replay.peaks) check(peak>0,"missing preview effect");
    profile.gain_pct=0;
    check(ffb::preview(profile).peak==0,"preview mute");
    profile.gain_pct=101;
    check(!ffb::preview(profile).valid,"invalid preview");
  }
  // Référence v4 : blend 500 ms et accumulateur fractionnaire avant quantification.
  near(ffb::blend(.02,.04,0),.02,"blend start");
  near(ffb::blend(.02,.04,250),.03,"blend midpoint");
  near(ffb::blend(.02,.04,500),.04,"blend end");
  double u=0;
  for(int n=0;n<50;++n) { u=ffb::live_ramp(u,.05,.05,.01); near(u,(n+1)*.0005,"live rate"); }
  near(u,.025,"500ms live magnitude");
  near(ffb::live_ramp(.025,.04,.01,.01),.01,"cap immediate");
  near(ffb::live_ramp(.025,-.04,.05,.01),0,"inversion zero tick");
  near(ffb::live_ramp(.025,.04,.05,.01,true),0,"STOP bypass");
  check(std::trunc(ffb::live_ramp(0,.05,.05,.01)*1000)==0,"half milli");
  check(std::trunc(ffb::live_ramp(.0005,.05,.05,.01)*1000)==1,"fraction retained");
  // Transition intégrée : pas de reset des filtres, BUSY sans mutation.
  ffb::Model m; auto i=base(); i.x=.7;
  for(int n=0;n<=40;++n) { i.now_ms=n*10; m.step(i); }
  auto target=contracts::kProfileDefaults[1];
  check(!m.begin_transition(target,i.now_ms,false),"qualification mandatory");
  check(m.begin_transition(target,i.now_ms,true),"transition accepted");
  check(!m.begin_transition(target,i.now_ms,true),"second transition busy");
  i.settings=target;
  double previous=m.trace().continuous;
  for(int n=1;n<=50;++n) {
    i.now_ms+=10; auto o=m.step(i); auto t=m.trace();
    check(o.valid && !o.stop_requested,"healthy transition");
    check(std::abs(t.continuous)<=std::abs(previous)+.0005+1e-12,"transition magnitude rate");
    double kc=ffb::blend(.020,.032,n*10);
    near(t.center,-kc*.7*(.6+.4*.7)*.65,"coeff blend no filter reset");
    check(m.transitioning()==(n<50),"exact 500ms completion");
    previous=t.continuous;
  }
  i.allowed=false; auto o=m.step(i);
  check(o.command_permille==0 && o.stop_requested && !m.transitioning(),"OFF clears transition");
  // Bornes, fautes, âges inclusifs et wrap ; la sécurité amont doit latch le défaut.
  for (auto dt : {0u,31u,0xffffffffu}) {
    ffb::Model edge; auto e=base(); edge.step(e); e.now_ms=dt;
    auto bad=edge.step(e); check(!bad.valid && bad.stop_requested && bad.command_permille==0,"dt invalid");
  }
  for (auto dt : {1u,30u}) {
    ffb::Model edge; auto e=base(); edge.step(e); e.now_ms=dt;
    check(edge.step(e).valid,"dt inclusive boundary");
  }
  {
    ffb::Model edge; auto e=base(); e.now_ms=0xfffffff8u; edge.step(e); e.now_ms=2;
    check(edge.step(e).valid,"clock wrap valid");
  }
  for (int fault=0;fault<15;++fault) {
    ffb::Model edge; auto e=base(); e.x=.8; edge.step(e); e.now_ms=10; edge.step(e); e.now_ms=20;
    double nan=std::numeric_limits<double>::quiet_NaN();
    switch(fault) {
      case 0:e.x=nan;break; case 1:e.ax_m_s2=nan;break; case 2:e.ay_m_s2=nan;break;
      case 3:e.az_m_s2=nan;break; case 4:e.yaw_rad_s=nan;break;
      case 5:e.x=1.001;break; case 6:e.input_valid=false;break; case 7:e.imu_valid=false;break;
      case 8:e.rx_age_ms=150;break; case 9:e.imu_age_ms=30;break;
      case 10:e.cap_permille=155;break; case 11:e.cap_permille=51;break;
      case 12:e.settings.gain_pct=101;break; case 13:e.settings.road_pct=1;break;
      case 14:e.yaw_rad_s=std::numeric_limits<double>::infinity();break;
    }
    auto bad=edge.step(e);
    check(!bad.valid && bad.stop_requested && bad.command_permille==0,"fault zero immediate");
    e=base();e.now_ms=30;check(edge.step(e).command_permille==0,"fault resets model");
  }
  for(int cap : {0,50,150}) for(int gain=0;gain<=100;gain+=5) {
    ffb::Model edge; auto e=base();e.cap_permille=cap;e.settings.gain_pct=gain;
    for(int tick=0;tick<200;++tick) {
      e.now_ms=tick*10;e.x=(tick%20<10)?1:-1;e.ay_m_s2=100;e.yaw_rad_s=100;e.az_m_s2=tick%2?100:-100;
      auto value=edge.step(e);check(value.valid,"valid stress");
      check(std::abs(value.command_permille)<=cap*gain/100,"quantized clamp");
      check(std::abs(edge.trace().dynamic)<=.6*cap*gain/100000.+1e-12,"dynamic cap");
      check(std::abs(edge.trace().road)<=.25*cap*gain/100000.+1e-12,"road cap");
    }
    e.allowed=false;e.now_ms=0;auto off=edge.step(e);
    check(off.valid && off.command_permille==0 && off.stop_requested,"OFF before invalid dt");
  }
  // Effets nuls, signes et garde anti-assistance mesurés sur leurs contributions.
  {
    ffb::Model edge; auto e=base();e.settings={100,0,0,0,0,0};edge.step(e);
    for(int n=1;n<100;++n) {e.now_ms=n*10;e.x=.8;e.ax_m_s2=1;e.ay_m_s2=5;e.az_m_s2=n%2?10:-10;e.yaw_rad_s=3;edge.step(e);}
    auto t=edge.trace();near(t.center,0,"center disabled");near(t.damp,0,"damp disabled");
    near(t.lateral,0,"lateral disabled");near(t.yaw,0,"yaw disabled");near(t.road,0,"road disabled");
  }
  {
    ffb::Model edge;auto e=base();e.settings={100,0,0,100,100,0};e.cap_permille=150;
    for(int n=0;n<100;++n){e.now_ms=n*10;e.ay_m_s2=-5;e.yaw_rad_s=-3;edge.step(e);}
    for(int n=100;n<120;++n){e.now_ms=n*10;e.x=-1+(n-100)*.1;edge.step(e);}
    check(edge.trace().velocity_s_inv>2,"guard velocity");
    near(edge.trace().dynamic,0,"assisting dynamics suppressed");
    check(edge.trace().lateral>0 && edge.trace().yaw>0,"right turn left reaction");
  }
  // Hystérésis : activation puis maintien sous seuil ON et extinction tardive.
  {
    ffb::Model edge;auto e=base();edge.step(e);
    for(int n=1;n<100;++n){e.now_ms=n*10;e.ax_m_s2=1;edge.step(e);}
    check(edge.trace().active,"activity on");near(edge.trace().gate,1,"attack complete");
    for(int n=100;n<150;++n){e.now_ms=n*10;e.ax_m_s2=.5;edge.step(e);}
    check(edge.trace().active,"hysteresis middle retained");
    for(int n=150;n<170;++n){e.now_ms=n*10;e.ax_m_s2=0;edge.step(e);}
    check(edge.trace().active,"off hold not expired");
    for(int n=170;n<240;++n){e.now_ms=n*10;edge.step(e);}
    check(!edge.trace().active,"off hold expired");near(edge.trace().gate,0,"release complete");
  }
  // Conversions de l'interface figée v5, validités indépendantes et six axes finis.
  {
    contracts::FfbInput in;in.allowed=true;in.rx_valid=in.imu_age_valid=in.wheel.valid=in.imu.valid=true;
    in.imu_age_ms=4;in.cap_permille=50;in.settings=contracts::kProfileDefaults[0];in.wheel.steering_permille=800;
    ffb::Model edge;check(edge.step(in).valid,"contract adapter");in.now_ms=10;
    check(edge.step(in).command_permille<0,"positive wheel restoring sign");
    in.imu.gy_rad_s=std::numeric_limits<float>::quiet_NaN();in.now_ms=20;
    check(!edge.step(in).valid,"unused gyro NaN rejected");
    in.imu.gy_rad_s=0;in.imu_age_valid=false;check(!edge.step(in).valid,"age validity required");
  }
  // Hausse de gain armée : accumulateur limité, baisse prioritaire sans lissage.
  {
    ffb::Model edge;auto e=base();e.x=1;e.settings.gain_pct=5;
    for(int n=0;n<30;++n){e.now_ms=n*10;edge.step(e);}
    double prev=edge.trace().continuous;e.settings.gain_pct=100;
    for(int n=30;n<40;++n){e.now_ms=n*10;edge.step(e);check(std::abs(edge.trace().continuous)<=std::abs(prev)+.0005+1e-12,"gain increase slow");prev=edge.trace().continuous;}
    e.now_ms+=10;e.settings.gain_pct=0;check(edge.step(e).command_permille==0,"gain decrease immediate");
  }
  // Cinq coefficients interpolés sur des filtres/activité non nuls conservés.
  {
    ffb::Model live,source{ffb::Envelope::HistoricalV1},target_model{ffb::Envelope::HistoricalV1};
    auto e=base();auto s=e;auto t=e;t.settings=contracts::kProfileDefaults[1];
    for(int tick=0;tick<=150;++tick) {
      e.now_ms=tick*10;e.x=.15*std::sin(tick*.07);e.ax_m_s2=1;e.ay_m_s2=1;
      e.yaw_rad_s=.3;e.az_m_s2=.2*std::sin(tick*.17);
      s=e;s.settings=contracts::kProfileDefaults[0];t=e;t.settings=contracts::kProfileDefaults[1];source.step(s);target_model.step(t);
      if(tick>100)e.settings=t.settings;
      live.step(e);
      if(tick==100)check(live.begin_transition(t.settings,e.now_ms,true),"active filter transition");
      if(tick>100) {
        auto a=source.trace(),b=target_model.trace(),v=live.trace();auto elapsed=(tick-100)*10;
        near(v.center,ffb::blend(a.center,b.center,elapsed),"center blend");
        near(v.damp,ffb::blend(a.damp,b.damp,elapsed),"damping blend");
        near(v.lateral,ffb::blend(a.lateral,b.lateral,elapsed),"lateral blend");
        near(v.yaw,ffb::blend(a.yaw,b.yaw,elapsed),"yaw blend");
        near(v.road,ffb::blend(a.road,b.road,elapsed),"road blend");
        near(v.gate,a.gate,"gate state retained");near(v.velocity_s_inv,a.velocity_s_inv,"derivative state retained");
      }
    }
  }
  // Baisse gain et défaut durant la transition, y compris au wrap horloge.
  {
    ffb::Model edge;auto e=base();e.now_ms=0xffffff00u;e.x=1;edge.step(e);
    check(edge.begin_transition(contracts::kProfileDefaults[1],e.now_ms,true),"wrap transition begins");
    e.settings=contracts::kProfileDefaults[1];
    for(int n=0;n<40;++n){e.now_ms+=10;edge.step(e);}
    check(edge.transitioning(),"wrap transition still active");
    e.now_ms+=10;e.settings.gain_pct=0;check(edge.step(e).command_permille==0,"mid transition cap decrease");
    e.now_ms+=10;e.imu_valid=false;auto bad=edge.step(e);
    check(!bad.valid && bad.command_permille==0 && bad.stop_requested && !edge.transitioning(),"fault cancels blend");
  }
  // Entrées finies extrêmes : une overflow interne ne doit jamais atteindre le cast entier.
  {
    ffb::Model edge;auto e=base();e.az_m_s2=-std::numeric_limits<double>::max();edge.step(e);
    e.now_ms=10;e.az_m_s2=std::numeric_limits<double>::max();auto bad=edge.step(e);
    check(!bad.valid && bad.stop_requested && bad.command_permille==0,"filter overflow zero");
  }
  std::cout << "v4 ramp/blend/transition, invalidité, bornes, garde, hystérésis, adaptateur passed\n";
}
