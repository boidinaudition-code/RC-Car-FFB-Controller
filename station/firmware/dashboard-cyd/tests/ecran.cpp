// Validation hôte des données UART, du rendu RGB565 et de la reprise du CYD.
// Les valeurs remplacent le matériel uniquement dans cet exécutable de test.
#include "uart_link.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>

namespace {
using namespace rc;
using namespace rc::contracts;
using namespace rc::cyd_ui;
struct TestPanel {
  std::array<Color,kWidth*kHeight> pixels{};
  int count{};
  static bool write(void* ctx,int y,const Color* rgb,std::size_t n) {
    auto& screen=*static_cast<TestPanel*>(ctx);
    assert(n==kWidth*kStripeRows && y>=0 && y+kStripeRows<=kHeight);
    std::copy_n(rgb,n,screen.pixels.begin()+kWidth*y);
    ++screen.count;
    return true;
  }
  void save(unsigned i) const {
    char name[32];
    std::snprintf(name,sizeof(name),"%02u.ppm",i);
    auto* f=std::fopen(name,"wb");
    assert(f);
    std::fprintf(f,"P6\n%d %d\n255\n",kWidth,kHeight);
    for(auto p:pixels) {
      const auto r=p>>11,g=(p>>5)&63,b=p&31;
      std::fputc((r<<3)|(r>>2),f);
      std::fputc((g<<2)|(g>>4),f);
      std::fputc((b<<3)|(b>>2),f);
    }
    assert(std::fclose(f)==0);
  }
};

Dashboard sample(int i) {
  Dashboard d{};
  d.profile=3;d.gain=30;d.center=20;d.damping=5;d.lateral=d.yaw=20;d.road=10;
  d.row=3;d.draft=25;d.roll=-9;d.yaw_rate=0;d.angle=-22;d.steer_us=1500;
  d.esc_us=1500;d.age_ms=5;d.last_cut=Cut::PS;
  if(i>=1&&i<=17&&i!=14) {
    d.power=Power::Armed;d.force=Force::On;d.gear=Gear::Forward;
    d.screen=Screen::Drive;
  }
  switch(i) {
    case 1:d.gas=62;d.command=18;break;
    case 2:d.gear=Gear::Reverse;break;
    case 3:d.brake=54;d.command=-21;break;
    case 4:d.force=Force::Off;d.gas=10;break;
    case 5:break;
    case 6:case 7:d.screen=Screen::GearConfirmed;d.requested=d.gear=i==6?Gear::Reverse:Gear::Forward;break;
    case 8:d.screen=Screen::GearPending;d.requested=Gear::Reverse;break;
    case 9:d.screen=Screen::GearPedals;d.requested=Gear::Reverse;d.gas=28;break;
    case 10:d.screen=Screen::GearNeutral;d.requested=Gear::Forward;d.gear=Gear::Reverse;break;
    case 11:case 12:case 13:case 14:
      d.screen=Screen::Profile;d.profile=i==12?3:i==13?1:2;d.gain=d.profile*10;break;
    case 15:d.screen=Screen::ProfilePedals;d.gas=45;break;
    case 16:d.screen=Screen::GainUp;d.gas=42;d.command=14;d.gain=35;break;
    case 17:d.screen=Screen::GainDown;d.gas=42;d.command=19;break;
    case 18:case 19:d.screen=Screen::Settings;d.edit=i==19;break;
    case 20:d.screen=Screen::Saved;break;
    case 21:d.screen=Screen::HoldDiag;d.progress=60;break;
    case 22:d.screen=Screen::Diagnostic;break;
    case 23:d.screen=Screen::Wheel;break;
    case 24:d.screen=Screen::Centering;break;
    case 25:d.screen=Screen::CenterStopped;break;
    case 26:d.screen=Screen::Car;break;
    case 27:d.screen=Screen::Imu;break;
    case 28:d.screen=Screen::Neutral;break;
    case 29:case 32:d.screen=Screen::Ready;d.force=i==32?Force::Ready:Force::Off;break;
    case 30:case 31:d.screen=Screen::HoldFfb;d.progress=i==30?65:100;break;
    case 33:case 34:d.screen=Screen::HoldArm;d.force=Force::Ready;d.progress=i==33?70:100;break;
    case 35:d.screen=Screen::Arming;d.power=Power::Arming;d.force=Force::Ready;break;
    case 36:d.screen=Screen::Stop;d.power=Power::Stop;break;
    case 37:d.screen=Screen::Lost;d.power=Power::Fault;break;
    case 38:d.screen=Screen::Usb;d.power=Power::Fault;break;
    case 39:d.screen=Screen::FfbLost;d.power=Power::Armed;break;
    case 40:d.screen=Screen::NoImu;break;
    case 41:d.screen=Screen::ZeroGain;d.gain=0;break;
    case 42:d.screen=Screen::GearDisabled;d.power=Power::Armed;d.gear=Gear::Forward;break;
    case 43:d.screen=Screen::GearBusy;d.power=Power::Armed;d.gear=Gear::Reverse;break;
    case 44:d.screen=Screen::Fault;d.power=Power::Fault;break;
    case 45:d.screen=Screen::SaveError;break;
    case 46:d.screen=Screen::Wait;break;
    default:break;
  }
  return d;
}
}

int main() {
  constexpr std::uint64_t boot=31,epoch=9;
  cyd_app::UartLink link(epoch);
  std::array<std::uint8_t,256> data{};
  const MutableBytes out{data.data(),data.size()};
  assert(link.should_send_hello(0) && link.encode_hello(out));
  assert(!link.encode_ui_status(0,true,out));
  wire::Codec codec;
  TestPanel screen,full;
  StripeBuffer stripe{};
  StripeHashes hashes{};
  const auto pages=default_pages();
  const StripeSink sink{&screen,&TestPanel::write,nullptr,nullptr};
  assert(render_frame_partial(link.view(0),pages,stripe,sink,hashes,true));
  assert(screen.count==kStripeCount);
  const auto offline=screen.pixels;
  screen.save(0);
  std::uint32_t seq=0,now=0;
  auto show=[&](const Dashboard& d){
    Snapshot src{};
    src.dashboard=d;
    ++seq;now+=50;
    const auto n=codec.encode_uart({{UartType::Snapshot,boot,epoch,seq},src},Direction::StationToCyd,out);
    assert(n.value);
    for(unsigned i=0;i<*n.value;++i)link.feed_byte(data[i],now);
    auto v=link.view(now);
    assert(v.snapshot && link.snapshot_seq()==seq && v.snapshot->dashboard.screen==d.screen);
    screen.count=0;
    assert(render_frame_partial(v,pages,stripe,sink,hashes));
    const auto changed=screen.count;
    assert(render_frame({&src},pages,stripe,{&full,&TestPanel::write,nullptr,nullptr}));
    assert(full.pixels==screen.pixels);
    assert(render_frame_partial(v,pages,stripe,sink,hashes) && screen.count==changed);
    auto bytes=link.encode_ui_status(seq,true,out);
    assert(bytes && *bytes>1);
    auto ack=codec.decode_uart({data.data(),*bytes-1},Direction::CydToStation);
    assert(ack.value);
    const auto& ui=std::get<UiStatus>(ack.value->payload);
    assert(!ui.render_fault && ui.rendered_snapshot_seq==seq && ui.render_counter==seq);
    assert(ui.firmware_version==cyd_app::kCydFirmwareVersion);
    return changed;
  };
  for(int i=1;i<=46;++i) {
    const auto d=sample(i);
    assert(show(d)>0);
    screen.save(i);
    const bool ephemeral=i==6||i==7||i==8||i==21||i==30||i==31||i==33||i==34;
    const auto expiry=now+(ephemeral?cyd_app::kHoldTimeoutMs:cyd_app::kSnapshotTimeoutMs);
    assert(link.view(expiry-1).snapshot && !link.view(expiry).snapshot);
  }
  auto with_ffb=sample(33);
  show(with_ffb);
  const auto prepared=screen.pixels;
  auto without_ffb=with_ffb;
  without_ffb.force=Force::Off;
  show(without_ffb);
  const auto effects_off=screen.pixels;
  assert(prepared!=effects_off);
  show(sample(29));
  for(int i=0;i<kWidth*kHeight;++i){
    if(i<52*kWidth)assert(effects_off[i]==screen.pixels[i]);
    else assert(effects_off[i]==prepared[i]);
  }
  for(int n=0;n<=100;++n) {
    auto d=sample(1);
    d.gain=(n/5)*5;d.profile=1+n%3;d.gas=n;d.brake=100-n;d.command=n;
    show(d);
    d.command=-n;
    const int changed=show(d);
    assert(n==0?changed==0:changed>0&&changed<=4);
    d=sample(30);d.progress=n;show(d);
    d=sample(18);d.row=n%6;d.edit=n%2;d.draft=d.gain=(n/5)*5;show(d);
  }
  auto diag=sample(22);
  diag.roll=diag.yaw_rate=-32767;diag.steer_us=diag.esc_us=diag.age_ms=65534;
  show(diag);
  diag.roll=diag.yaw_rate=Dashboard::invalid;diag.steer_us=diag.esc_us=diag.age_ms=65535;
  show(diag);
  show(sample(34));show(sample(36));
  const auto stopped=screen.pixels;
  auto alert=sample(36);alert.progress=100;alert.requested=Gear::Reverse;
  assert(show(alert)==0 && stopped==screen.pixels);
  show(sample(6));
  assert(render_frame_partial(link.view(now+cyd_app::kHoldTimeoutMs),pages,stripe,sink,hashes));
  assert(screen.pixels==offline);
  std::printf("CYD V11 : %u trames UART, 40 écrans validés, alertes, rendu partiel et expiration OK\n",unsigned(seq));
}
