// Exerce les octets UART produits par la station, la réception du CYD,
// son rendu RGB565 et le retour UI_STATUS. Aucun équipement requis.
#include "steering.hpp"
#include "tuning_store.hpp"
#include "uart_link.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <string_view>

namespace {
using namespace rc;
using namespace rc::contracts;
using namespace rc::cyd_ui;
struct Screen {
  std::array<Color,kWidth*kHeight> pixels{};
  int count{};
  static bool write(void* ctx,int y,const Color* rgb,std::size_t n) {
    auto& screen=*static_cast<Screen*>(ctx);
    assert(n==kWidth*kStripeRows && y>=0 && y+kStripeRows<=kHeight);
    std::copy_n(rgb,n,screen.pixels.begin()+kWidth*y);
    ++screen.count;
    return true;
  }
  void check_title(std::string_view title) const {
    // Rendre le titre de référence sur toute la largeur pour détecter une
    // troncature ou un chevauchement avec l'état FFB dans le bandeau réel.
    constexpr Rect line{0,9,kWidth-6,9};
    for(int y=line.y/kStripeRows*kStripeRows;y<line.y+line.h;y+=kStripeRows) {
      StripeBuffer expected;
      expected.fill(kPanel);
      Canvas reference(expected,y,kScreen);
      reference.text_right(line,title,kCyan);
      for(int row=0;row<kStripeRows;++row)
        for(int x=250;x<kWidth;++x)
          assert(pixels[(y+row)*kWidth+x]==expected[row*kWidth+x]);
    }
  }
  void save(const char* name) const {
    auto* f=std::fopen(name,"wb");
    assert(f);
    std::fprintf(f,"P6\n%d %d\n255\n",kWidth,kHeight);
    for(auto p:pixels) {
      std::fputc((p>>11)*255/31,f);
      std::fputc(((p>>5)&63)*255/63,f);
      std::fputc((p&31)*255/31,f);
    }
    assert(std::fclose(f)==0);
  }
};
}
int main() {
  constexpr std::uint64_t boot=31,epoch=9;
  cyd_app::UartLink link(epoch);
  std::array<std::uint8_t,256> data{};
  const MutableBytes out{data.data(),data.size()};
  assert(link.should_send_hello(0) && link.encode_hello(out));
  assert(!link.encode_ui_status(0,true,out));
  wire::Codec codec;
  Screen screen;
  StripeBuffer stripe{};
  StripeHashes hashes{};
  const auto pages=default_pages();
  const StripeSink sink{&screen,&Screen::write,nullptr,nullptr};
  assert(render_frame_partial(link.view(0),pages,stripe,sink,hashes,true));
  assert(screen.count==kStripeCount);

  // Télémétrie synthétique, sans prétention de mesure sur matériel.
  steer::Status s;
  s.radio.session={true,2,3};
  s.radio.telemetry=Telemetry{};
  s.radio.ack_health={true,true,0,0};
  auto& telem=*s.radio.telemetry;
  telem.validity=61;
  telem.steering_pwm_us=telem.esc_pwm_us=1500;
  telem.imu_age_ms=4;
  telem.rssi=-53;
  s.imu_ok=s.ffb_available=s.wheel.valid=s.wheel.neutral=true;
  s.saved=s.revision=1;
  constexpr const char* names[]={"conduite.ppm","rapides.ppm","ffb.ppm","telemetrie.ppm"};
  constexpr std::string_view titles[]={"Conduite","Rapides","FFB avance","Telemetrie"};
  for(unsigned page=1; page<=4; ++page) {
    s.page=page;
    s.now=page*100;
    s.radio.link_health={true,true,s.now-9,s.now-9};
    const bool armed=page==1 || page==4;
    s.local=telem.state=armed?State::Armed:State::Disarmed;
    s.wheel.neutral=!armed;
    s.wheel.steering=armed?410:0;
    s.wheel.accelerator=armed?350:0;
    s.ffb_requested=s.ffb_active=armed;
    s.profile=armed?1:0;
    s.spring=steer::Tuning{}.profiles[s.profile];
    if(armed) s.spring.gain_pct=60;
    s.force=armed?-60:0;
    telem.steering_pwm_us=armed?1336:1500;
    telem.esc_pwm_us=armed?1675:1500;
    telem.ay=armed?315:0;
    telem.gz=armed?672:0;
    s.row=page==2?1:page==3?3:255;
    s.edit=page==3?8:0;
    s.candidate=page==3?10:0;
    const auto n=codec.encode_uart({{UartType::Snapshot,boot,epoch,page},
        steer::panel_snapshot(s,true)},Direction::StationToCyd,out);
    assert(n.value);
    for(unsigned i=0;i<*n.value;++i) link.feed_byte(data[i],s.now);
    const auto v=link.view(s.now);
    assert(v.snapshot && !v.is_demo && v.snapshot->page==page);
    assert(v.snapshot->gain_pct==s.spring.gain_pct && v.snapshot->ffb_permille==s.force);
    assert(v.snapshot->candidate==s.candidate && v.snapshot->selection==s.row);
    screen.count=0;
    assert(render_frame_partial(v,pages,stripe,sink,hashes));
    assert(screen.count>0);
    screen.check_title(titles[page-1]);
    screen.save(names[page-1]);
    screen.count=0;
    assert(render_frame_partial(v,pages,stripe,sink,hashes) && screen.count==0);
    const auto size=link.encode_ui_status(page,true,out);
    assert(size && *size>1);
    const auto ack=codec.decode_uart({data.data(),*size-1},Direction::CydToStation);
    assert(ack.value && ack.value->header.type==UartType::UiStatus);
    const auto& ui=std::get<UiStatus>(ack.value->payload);
    assert(!ui.render_fault && ui.rendered_snapshot_seq==page && ui.render_counter==page);
  }
  assert(link.view(s.now+499).snapshot && !link.view(s.now+500).snapshot);
  assert(link.epoch_expired(s.now+500));
  std::puts("CYD : quatre pages V8, rendu partiel, acquittement UART et perte de liaison OK");
}
