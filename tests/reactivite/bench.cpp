#include "feedback.hpp"
#include "imu_test.hpp"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <array>
using namespace rc;
using namespace steer;
namespace p=usb::proto;
enum Trial { Roll, Lat, Yaw, Bump, Sine, Noise, Rest, Back, FastSine };
const char* names[]={"roll","lat","yaw","bump","sine","noise","rest","return","4hz"};
constexpr int miss=9999;
constexpr double pi=3.141592653589793;
struct Report {
 int first=miss,k1=miss,ten=miss,at50=-1,at100=-1,peak=0,kpeak=0,
     opp=miss,opp10=miss,opp_peak=0, flips=0, wrong=0,tail=0,drops=0, dip=0;
};
Report simulate(Trial effect,int side,int txphase,int phase,int pct,int radio,int control) {
  imu::Driver sensor;
  sensor.stage=imu::Driver::Run;
  Feedback f;
  Report r;
  unsigned ctr=0;
  auto frame=[&](int n){
    uint8_t bytes[14]={};
    constexpr double sec=1./208;
    // A right bank is positive. 21 samples +90 deg/s, plateau until frame
    // 83, then -90 deg/s for 42 samples crossing 0 at n=103 (495.192 ms).
    double gx=0.,bank=0.,ay=0.,gz=0.,az=0.;
    if(n>=0) {
      switch(effect) {
        case Back:
          bank=(std::min(n+1,21)-std::clamp(n-82,0,21))*sec*90.;
          gx=(n<21?90.:n>=83&&n<104?-90.:0.);break;
        case Roll:
          bank=(std::min(n+1,21)-std::clamp(n-82,0,42))*sec*90.;
          gx=(n<21?90.:n>=83&&n<125?-90.:0.);break;
        case Lat: ay=-2; break;
        case Yaw: gz=-45; break;
        case Bump: if(n<12)az=3.;break;
        case Sine: case FastSine:
          if(n<416){
            const double omega=effect==Sine?4*pi:8*pi;
            const double a=90/omega;
            bank=a*sin(omega*(n+1)*sec);
            gx=(bank-a*sin(omega*n*sec))*208;
          }
          break;
        case Noise:
          ay=.08*sin(2*pi*43*n*sec);az=.10*sin(2*pi*31*n*sec);
          gx=.42*sin(2*pi*17*n*sec);gz=.35*sin(2*pi*29*n*sec);break;
        case Rest: break;
      }
    }
    const double angle=bank*side*pi/180.;
    int data[6]={0,int(round(2049*sin(angle)+side*ay/.0047856452)),int(round(2049*cos(angle)+side*az/.0047856452)),int(lround(side*gx/.07)),0,int(lround(side*gz/.07))};
    for(int j=0;j<2;j++) {
      auto q=bytes+7*j;
      q[0]=((2-j)<<3)|((ctr%4)<<1);
      for(int k=0;k<3;k++){
        unsigned v=static_cast<uint16_t>(data[3*j+k]); q[1+k*2]=v&255; q[2+k*2]=v>>8;
      }
    }
    ++ctr; assert(sensor.consume(6000000+int(std::lround(n*1e6/208)),n*1000<-1500*208,bytes,0));
  };
  p::revoke();
  int ns=-1200; // includes a full 416+42 stationary sample calibration
  int tx=-3000-radio+txphase;
  Telemetry telem{};
  int lastsign=0;
  const int end_ms=((effect==Sine||effect==FastSine)?2350:effect==Roll?1100:900);
  int lastclip=0;
  bool active=false;
  for(int t=-3000+phase;t<=end_ms;t+=control) {
    // At equal timestamps, IMU then telemetry then controller. No lost
    // datagrams, no radio transport time, no delay from the actual USB task.
    while(tx+radio<=t)tx+=radio;
    while(ns*1000<=tx*208) frame(ns++);
    assert(sensor.calibrated() && sensor.valid(6000000+tx*1000));
    telem={};
    sensor.append(telem,6000000+tx*1000);
    telem.esc_pwm_us=1500;
    int pos=kCenter;
    if(t>=-1350&&t< -880) pos=kCenter+(t+1350)*3;
    if(t>=-880&&t< -410) pos=kCenter+(-410-t)*3;
    usb::UsbRuntimeSnapshot u;
    u.state=usb::UsbHostState::NativeReady;
    u.interface_claimed=u.hid_batch_valid=u.last_report_valid=true;
    u.usb_epoch=u.stop_epoch=u.stop_sequence=1;
    u.proto_generation=p::generation.load();
    u.device={0x046d,0xc24f,0x6401,true,0x81,1,16,64};
    u.last_report_ms=6000+t;
    u.last_report_bytes={8,uint8_t(t>=-2830 && t< -1670?0x40:0),0,0,uint8_t(pos),uint8_t(pos>>8),255,255,255,128,128,16};
    Status s{}; s.wheel=sample(u,u.last_report_ms);
    s.now=u.last_report_ms; s.local=t>=-1500?State::Armed:State::Disarmed;
    s.spring={30,20,0,uint8_t(pct),uint8_t(pct),uint8_t(pct)};s.profile=2;
    auto& link=s.radio; link.remote_state_valid=true; link.remote_state=s.local;
    link.session={true,37,42};link.telemetry=telem;
    link.ack_health=link.link_health={true,true,unsigned(6000+tx),unsigned(6000+tx)};
    f.step(u,s);
    if(t>=-1000)assert(s.ffb_active);
    if(t< -50)continue;
    p::Lease l{};
    p::mailbox.read(l);
    assert(l.current(1)&&l.valid(s.now));
    const auto packet=p::timed_packet(l,pos,false,s.now);
    const int clip=packet[6]; if(t<0){assert(!clip);continue;}
    const int sign=(l.command>0?1:-1)*side;
    const int slope=packet[4]&15;
    if(clip>0) {
      if(lastsign!=0&&sign!=lastsign) ++r.flips;
      if((effect==Roll && ((t<385&&sign<0)||(t>665&&sign>0))) ||
         ((effect==Lat||effect==Yaw)&&sign<0)) ++r.wrong;
      lastsign=sign;
      if(sign>0) {
        if(r.first==miss) r.first=t;
        if(slope>=1&&r.k1==miss) r.k1=t;
        if(clip>=26 && r.ten==miss) r.ten=t;
      } else if(effect==Roll || effect==Back) {
        if(r.opp==miss) r.opp=t;
        if(clip>=26&&r.opp10==miss) r.opp10=t;
        r.opp_peak=std::max(r.opp_peak,clip);
      }
    }
    if(t<=50) r.at50=clip*sign;
    if(t<=100) r.at100=clip*sign;
    if((effect==Roll && t<385)||effect==Lat||effect==Yaw) {
      if(clip>0)active=true;
      if(active&&!clip)++r.drops;
      if(active&&lastclip-clip>0)r.dip=std::max(r.dip,lastclip-clip);
    }
    if(t<385||effect!=Roll){r.peak=std::max(r.peak,clip);r.kpeak=std::max(r.kpeak,slope);}
    if(t>end_ms-150) r.tail=std::max(r.tail,clip);
    lastclip=clip;
  }
  // Check sign coherence and settling over every pair of phases.
  if(effect==Roll || effect==Lat || effect==Yaw) {
    assert(r.first!=miss && r.ten!=miss && r.drops==0 && r.wrong==0);
    assert(r.flips==(effect==Roll?1:0));
  }
  if(effect==Roll) assert(r.opp!=miss && r.opp10!=miss && r.opp>=495);
  if(effect==Sine || effect==FastSine)
    assert(r.flips==(effect==Sine?7:15) && r.tail==0);
  if(effect==Rest || effect==Noise) assert(r.peak==0);
  if(effect==Back) assert(r.opp==miss && r.first!=miss && r.tail==0);
  return r;
}
int main(int argc,char** argv){
  assert(argc==4);
  const int radio=std::atoi(argv[1]),control=std::atoi(argv[2]);
  FILE* csv=std::fopen(argv[3],"w"); assert(csv);
  constexpr std::array names2={"first","k1","ten","at50","at100","peak","kpeak","opp","opp10","oppPeak","flips","wrong","tail","drops","dip"};
  fprintf(csv,"pct,effect,side,tx,phase");for(auto name:names2)fprintf(csv,",%s",name);fputs("\n",csv);
  for(int pct:{20,50,100}) for(Trial effect:{Roll,Lat,Yaw,Bump,Sine,Noise,Rest,Back,FastSine}){
    if(effect>Yaw&&pct==50)continue;
    std::vector<int> v[names2.size()];
    for(int side:{-1,1})for(int tx=0;tx<radio;tx++) for(int phase=0;phase<control;phase++) {
      auto r=simulate(effect,side,tx,phase,pct,radio,control);int k=0;
      fprintf(csv,"%d,%s,%d,%d,%d",pct,names[effect],side,tx,phase);
      for(int x:{r.first,r.k1,r.ten,r.at50,r.at100,r.peak,r.kpeak,r.opp,r.opp10,r.opp_peak,r.flips,r.wrong,r.tail,r.drops,r.dip}){
        v[k++].push_back(x);
        fprintf(csv,",%d",x);
      }
      fputs("\n",csv);
    }
    printf("pct %d %s",pct,names[effect]);
    int k=0;for(auto& col:v){std::sort(col.begin(),col.end());int i=k++;
      if(col.front()==miss || (i>=10&&!col.back()))continue;
      printf(" %s=%d/%.1f/%d",names2[i],col.front(),(col[col.size()/2-1]+col[col.size()/2])*.5,col.back());
    }
    puts("");fflush(stdout);
  }
  std::fclose(csv);
}
