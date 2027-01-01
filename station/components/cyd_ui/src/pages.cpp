#include "cyd_ui/render.hpp"
#include <algorithm>
#include <cstdlib>

namespace rc::cyd_ui {
namespace {
using namespace contracts;
struct Tile { std::uint16_t x,y,w,h,first; };
namespace art {
#include "atlas.inc"
}
constexpr Color background=rgb565(8,14,20);

// L'atlas en flash partage les lignes identiques. Les indices 0..221 nomment
// les couleurs fréquentes. 255 introduit une couleur RGB565 brute. 222..253
// répètent le pixel suivant 2..33 fois, 254 introduit une longueur 16 bits.
inline unsigned word(const std::uint8_t*& p) {
  const unsigned n=p[0]+256u*p[1]; p+=2; return n;
}
inline void decode(unsigned row, Color* out,int width) {
  const auto* p=art::pixelCode+art::starts[row];
  const auto* end=out+width;
  while(out<end) {
    unsigned code=*p++;
    unsigned n=1;
    if(code>=222 && code<255) {
      n=code==254?word(p):code-220;
      code=*p++;
    }
    const Color c=code==255?word(p):art::palette[code];
    if(n==1)*out++=c;
    else { std::fill_n(out,n,c); out+=n; }
  }
}

// Composition par bandes de huit lignes. Chaque image part du même fond,
// même lors d'une transition d'alerte ou d'une perte du lien série.
struct Paint {
  const Dashboard& d;
  int y;
  StripeBuffer& pixels;
  bool overlaps(int top,int height) const {
    return top<y+kStripeRows && top+height>y;
  }
  void put(const Tile& t,int x=-1,int top=-1) {
    if(top<0)top=t.y;
    if(!overlaps(top,t.h))return;
    if(x<0)x=t.x;
    if(x+t.w>kWidth)return;
    const int end=std::min(top+t.h,y+kStripeRows);
    for(int r=std::max(top,y);r<end;++r)
      decode(t.first+r-top,pixels.data()+(r-y)*kWidth+x,t.w);
  }
  unsigned profile() const { return std::clamp<int>(d.profile,1,3)-1; }
  static unsigned notch(unsigned n) { return std::min(n,100u)/5; }

  // Les quantités de diagnostic ne sont jamais interpolées. Les mesures
  // absentes conservent le tiret, y compris si elles valent zéro au retour.
  struct Digits {
    enum Glyph { Minus=10, Comma, Degree, Slash, S, Space, Micro, M, Missing };
    std::array<unsigned char,16> ids{};
    unsigned size{};
    void add(unsigned n){ids[size++]=static_cast<unsigned char>(n);}
    void number(unsigned v,bool group=false) {
      unsigned f=1;
      while(f<=v/10)f*=10;
      for(;f;f/=10){add(v/f%10); if(group && f==1000)add(Space);}
    }
    void angle(int q,bool rate=false) {
      if(q==Dashboard::invalid){add(Missing);return;}
      if(q<0){add(Minus);q=-q;}
      number(q/10);add(Comma);add(q%10);
      if(rate)add(Space);
      add(Degree);
      if(rate){add(Slash);add(S);}
    }
    void value(unsigned v,bool age=false) {
      if(v==65535){add(Missing);return;}
      number(v,true);add(Space);add(age?M:Micro);add(S);
    }
    int width(const Tile* font) const {
      int w=0;
      for(unsigned i=0;i<size;++i)w+=font[ids[i]].w;
      return w;
    }
  };
  void digits(const Tile* font,const Digits& v,int left,int top) {
    for(unsigned i=0;i<v.size;++i) {
      const auto& t=font[v.ids[i]];
      put(t,left,top);left+=t.w;
    }
  }
  void diagnostic() {
    put(*art::diagnostic);
    for(int i=0;i<5;++i){
      const int top=46+i*28;
      if(!overlaps(top,21))continue;
      Digits v;
      if(i<2)v.angle(i?d.yaw_rate:d.roll,i==1);
      else v.value(i==2?d.steer_us:i==3?d.esc_us:d.age_ms,i==4);
      digits(art::diagChar,v,307-v.width(art::diagChar),top);
    }
    put(art::cut[std::min<unsigned>(unsigned(d.last_cut),unsigned(Cut::Other))]);
  }
  void settings() {
    put(art::setHead[profile()]);
    const unsigned values[]={d.gain,d.center,d.damping,d.lateral,d.yaw,d.road};
    for(int i=0;i<6;++i) {
      const int top=43+28*i;
      if(!overlaps(top,28))continue;
      const int mode=i!=d.row?0:d.edit?2:1;
      put(art::settingRow[3*i+mode]);
      const auto* a=mode==0?art::val:mode==1?art::valSel:art::valEdit;
      put(a[notch(mode==2?d.draft:values[i])],163,top);
      if(overlaps(top,1)&& !mode && i>0 && i!=d.row+1)
        std::fill_n(pixels.data()+(top-y)*kWidth+12,296,rgb565(28,43,54));
    }
    put(d.screen==Screen::Saved?art::saved[profile()]:d.edit?*art::setEditFooter:*art::setFooter);
  }
  void gauge(int row,int mid,int val,bool available=true) {
    if(!overlaps(mid-11,22))return;
    const bool bi=row==2;
    const int value=available?std::min(100,std::abs(val)):0;
    const int which=bi&&val<0?3:row;
    const auto* a=which==0?art::gas:which==1?art::brake:which==2?art::pos:art::neg;
    put(available?a[value]:*art::unknown,249,mid-11);
    for(int j=0;j<20;++j) {
      const int i=bi?(val>0?9-j:j-10):j;
      const int step=bi?10:5;
      const int n=i<0?0:std::clamp(((value-i*step)*6+step/2)/step,0,6);
      put(art::bar[which*7+n],89+8*j,mid-5);
    }
    if(bi)for(int r=std::max(y,mid-8);r<std::min(y+kStripeRows,mid+9);++r)
      std::fill_n(pixels.data()+(r-y)*kWidth+167,2,rgb565(243,248,255));
  }
  void driving() {
    const auto s=d.screen;
    const bool change=s==Screen::GainUp || s==Screen::GainDown;
    const bool rev=d.requested==Gear::Reverse;
    put(change?art::gainMsg[profile()*2+(s==Screen::GainDown)]
              :d.power==Power::Armed?*art::driveFooter:*art::readyFooter);
    if(s==Screen::GearConfirmed && d.gear!=Gear::Unknown) {
      put(art::confirmed[d.gear==Gear::Reverse]);return;
    }
    if(s==Screen::Profile) {
      put(art::profActive[profile()]);put(art::profGain[notch(d.gain)]);return;
    }
    put(art::direction[std::min(unsigned(d.gear),2u)]);
    put(art::profile[profile()]);
    put((change?art::gainLit:art::gain)[notch(d.gain)]);
    switch(s) {
      case Screen::GearPending:put(art::pending[rev]);break;
      case Screen::GearPedals:put(art::gearRefused[rev*3]);break;
      case Screen::GearNeutral:put(art::gearRefused[rev*3+1]);break;
      case Screen::GearBusy:put(d.requested==Gear::Unknown?*art::both:art::gearRefused[rev*3+2]);break;
      case Screen::GearDisabled:put(*art::race);break;
      case Screen::ProfilePedals:put(*art::profRefused);break;
      default:
        put(*art::gaugeLegend);
        gauge(0,134,d.gas);gauge(1,164,d.brake);gauge(2,193,d.command,d.force==Force::On);
    }
  }
  void hold() {
    const auto pct=std::min<unsigned>(100,d.progress);
    const bool diag=d.screen==Screen::HoldDiag;
    put(diag?*art::diagHold:art::gesture[2*(d.screen==Screen::HoldArm)+(pct==100)]);
    put(art::progress[pct]);put(art::percent[pct]);
    put(diag?*art::diagFooter:*art::gestureFooter);
  }
  void draw() {
    pixels.fill(background);
    if(d.screen==Screen::Offline || d.screen>=Screen::Count) {put(*art::offline);return;}
    if(d.screen==Screen::Diagnostic){diagnostic();return;}
    if(d.screen==Screen::Settings || d.screen==Screen::Saved){settings();return;}
    put(art::power[std::min(unsigned(d.power),4u)]);
    put(art::force[std::min(unsigned(d.force),2u)]);
    if(y+kStripeRows<=52)return;
    switch(d.screen) {
      case Screen::Ready:
        put(art::readyInfo[21*profile()+notch(d.gain)]);
        put(d.force==Force::Ready?*art::readyFfb:*art::readyStart);
        put(*art::readyFooter);break;
      case Screen::HoldDiag:case Screen::HoldFfb:case Screen::HoldArm:hold();break;
      case Screen::Wheel:put(*art::wheel);break;
      case Screen::Centering:put(*art::centering);break;
      case Screen::CenterStopped:{
        put(*art::centered);
        if(overlaps(175,21)){
          Digits v;v.angle(d.angle);
          const auto& label=*art::centerLabel;
          const int x=(320-label.w-9-v.width(art::angleChar))/2;
          put(label,x,175);digits(art::angleChar,v,x+label.w+9,175);
        }
        break;
      }
      case Screen::Car:put(*art::car);break;
      case Screen::Imu:put(*art::imu);break;
      case Screen::Neutral:put(*art::neutral);break;
      case Screen::Arming:put(*art::arming);break;
      case Screen::Stop:put(*art::stop);break;
      case Screen::Lost:put(*art::lost);break;
      case Screen::Usb:put(*art::usb);break;
      case Screen::FfbLost:put(*art::ffbLost);break;
      case Screen::NoImu:put(*art::noImu);break;
      case Screen::ZeroGain:put(*art::zeroGain);break;
      case Screen::Fault:put(*art::fault);break;
      case Screen::SaveError:put(*art::saveError);break;
      case Screen::Wait:put(*art::wait);break;
      default:driving();
    }
  }
};
void paint(const Dashboard& d,int y,StripeBuffer& pixels){Paint{d,y,pixels}.draw();}
}
Pages default_pages(){return paint;}
} // namespace rc::cyd_ui
