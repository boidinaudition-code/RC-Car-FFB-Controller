#include "wire/codec.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <random>
using namespace rc::contracts;
using rc::wire::Codec;
#define CHECK(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::abort(); } } while(false)
namespace {
using Buffer=std::array<std::uint8_t,256>;
Bytes view(const Buffer& b,std::size_t n) { return {b.data(),n}; }
MutableBytes dest(Buffer& b,std::size_t n=256) { return {b.data(),n}; }
void crc(Buffer& b,std::size_t n) {
  const auto c=rc::wire::crc16(view(b,n-2)); b[n-2]=static_cast<std::uint8_t>(c); b[n-1]=static_cast<std::uint8_t>(c>>8);
}
}
int main() {
  Codec codec;
  const std::uint8_t ascii[]={'1','2','3','4','5','6','7','8','9'};
  CHECK(rc::wire::crc16({ascii,9})==0x29b1);
  CHECK(sequence_newer(0,0xffffffff)); CHECK(!sequence_newer(0xffffffff,0));
  CHECK(!sequence_newer(7,7)); CHECK(!sequence_newer(0x80000000,0));
  CHECK(sequence_newer(0x7fffffff,0)); CHECK(elapsed_ms(0,0xffffffff)==1);
  Buffer a{}, b{}, out{}, before{};
  std::mt19937 rng(0xdeb03);
  // Longueurs exhaustives du COBS borné, zéro, non-zéro, alternance, aléatoire.
  for(std::size_t size=0;size<=128;++size) for(unsigned pattern=0;pattern<4;++pattern) {
    for(std::size_t i=0;i<size;++i) a[i]=pattern==0?0:pattern==1?255:pattern==2?(i%2?7:0):static_cast<std::uint8_t>(rng());
    const auto e=rc::wire::cobs_encode(view(a,size),dest(b)); CHECK(e.value && *e.value==size+1);
    CHECK(std::none_of(b.begin(),b.begin()+*e.value,[](auto x){return x==0;}));
    const auto d=rc::wire::cobs_decode(view(b,*e.value),dest(out)); CHECK(d.value && *d.value==size);
    CHECK(std::equal(a.begin(),a.begin()+size,out.begin()));
    out.fill(0xa5); before=out;
    CHECK(!rc::wire::cobs_encode(view(a,size),dest(out,*e.value-1)).value); CHECK(out==before);
    if(size) { CHECK(!rc::wire::cobs_decode(view(b,*e.value),dest(out,size-1)).value); CHECK(out==before); }
  }
  out.fill(0xa5); before=out;
  CHECK(!rc::wire::cobs_encode(view(a,129),dest(out)).value); CHECK(out==before);
  CHECK(!rc::wire::cobs_decode({nullptr,0},dest(out)).value);
  CHECK(!rc::wire::cobs_encode({nullptr,1},dest(out)).value);
  CHECK(!codec.decode_radio({nullptr,42},Direction::StationToCar).value);
  CHECK(!codec.decode_uart({nullptr,42},Direction::StationToCyd).value);
  for(const auto& bad: {std::initializer_list<std::uint8_t>{0}, {2}, {2,0}, {255,1}, {1,0}, {3,1}}) {
    CHECK(!rc::wire::cobs_decode({bad.begin(),bad.size()},dest(out)).value); CHECK(out==before);
  }
  RadioFrame frame{{RadioType::Command,1,2,2,1,true},Command{0,0,0,kCommandArm}};
  const auto encoded=codec.encode_radio(frame,Direction::StationToCar,dest(a)); CHECK(encoded.value);
  const auto n=*encoded.value;
  CHECK(codec.decode_radio(view(a,n),Direction::StationToCar).value);
  for(std::size_t length=0;length<n;++length) CHECK(!codec.decode_radio(view(a,length),Direction::StationToCar).value);
  for(std::size_t i=0;i<n;++i) for(unsigned bit=0;bit<8;++bit) {
    b=a; b[i]^=1u<<bit; CHECK(!codec.decode_radio(view(b,n),Direction::StationToCar).value);
  }
  for(unsigned version=0;version<=4;++version) {
    b=a; b[2]=version; crc(b,n); CHECK(codec.decode_radio(view(b,n),Direction::StationToCar).error==Reject::Version);
  }
  for(unsigned bit: {0u,5u,6u,7u,8u,9u,10u,11u,12u,13u,14u,15u}) {
    b=a; b[38]|=static_cast<std::uint8_t>((1u<<bit)&255); b[39]|=static_cast<std::uint8_t>((1u<<bit)>>8); crc(b,n);
    CHECK(!codec.decode_radio(view(b,n),Direction::StationToCar).value);
  }
  // L'encodeur applique les mêmes domaines, ne touche jamais la sortie en échec.
  out.fill(0xa5); before=out;
  for(std::size_t cap=0;cap<n;++cap) { CHECK(!codec.encode_radio(frame,Direction::StationToCar,dest(out,cap)).value); CHECK(out==before); }
  auto wrong=frame; wrong.payload=Telemetry{};
  CHECK(!codec.encode_radio(wrong,Direction::StationToCar,dest(out)).value); CHECK(out==before);
  std::get<Command>(wrong.payload=Command{}).flags=1;
  CHECK(!codec.encode_radio(wrong,Direction::StationToCar,dest(out)).value); CHECK(out==before);
  // Vérifications DTO -> offsets indépendantes du parcours encode/decode.
  frame.header={RadioType::Command,0x0807060504030201ULL,0x1817161514131211ULL,0x12345678,0x87654321,true};
  frame.payload=Command{-375,120,7,kCommandRun};
  CHECK(codec.encode_radio(frame,Direction::StationToCar,dest(b)).value);
  CHECK(b[4]==1 && b[11]==8 && b[12]==0x11 && b[19]==0x18);
  CHECK(b[20]==0x78 && b[23]==0x12 && b[24]==0x21 && b[27]==0x87 && b[28]==1);
  CHECK(b[32]==0x89 && b[33]==0xfe && b[34]==120 && b[36]==7 && b[38]==16);
  const auto command=std::get<Command>(codec.decode_radio(view(b,n),Direction::StationToCar).value->payload);
  CHECK(command.steering==-375 && command.accelerator==120 && command.brake==7 && command.flags==16);
  Snapshot snapshot{};
  snapshot.local_state=State::Disarmed; snapshot.wheel_range_deg=270; snapshot.profile_id=1;
  snapshot.param_revision=0x12345678; snapshot.saved_revision=0x98765432;
  snapshot.page=5; snapshot.subpage=5; snapshot.calibration_step=10; snapshot.calibration_total=10;
  snapshot.imu_cal_transaction=0x11223344; snapshot.imu_cal_revision=0xaabbccdd;
  snapshot.imu_cal_request=0x6789; snapshot.imu_cal_phase=ImuPhase::Committed;
  snapshot.imu_cal_progress_pct=100; snapshot.imu_cal_faces=63; snapshot.imu_cal_valid=1; snapshot.imu_cal_record_flags=1;
  UartFrame snap{{UartType::Snapshot,1,2,1},snapshot};
  const auto se=codec.encode_uart(snap,Direction::StationToCyd,dest(b)); CHECK(se.value && *se.value==127);
  const auto sd=rc::wire::cobs_decode(view(b,*se.value-1),dest(out)); CHECK(sd.value && *sd.value==125);
  CHECK(out[47]==0x78 && out[50]==0x12 && out[51]==0x32 && out[54]==0x98);
  CHECK(out[100]==10 && out[101]==10 && out[107]==0x44 && out[110]==0x11);
  CHECK(out[111]==0xdd && out[114]==0xaa && out[115]==0x89 && out[116]==0x67);
  CHECK(out[117]==6 && out[118]==0 && out[119]==100 && out[120]==63 && out[121]==1 && out[122]==1);
  const auto snap_decoded=codec.decode_uart(view(b,*se.value-1),Direction::StationToCyd);
  CHECK(snap_decoded.value);
  const auto& projected=std::get<Snapshot>(snap_decoded.value->payload);
  CHECK(projected.imu_cal_transaction==0x11223344 && projected.imu_cal_revision==0xaabbccdd && projected.imu_cal_request==0x6789);
  // Wrap 0xffffffff -> 0 est représentable, progression contrôlée par DEV-12/17.
  frame.header.seq=0xffffffff;
  CHECK(codec.encode_radio(frame,Direction::StationToCar,dest(b)).value);
  frame.header.seq=0; CHECK(codec.encode_radio(frame,Direction::StationToCar,dest(b)).value);
  CHECK(codec.decode_radio(view(b,n),Direction::StationToCar).value->header.seq==0);
  // Récepteur sans FIFO : fragmentation, overflow, séparateurs vides, reprise.
  UartFrame uart{{UartType::UiStatus,3,4,1},UiStatus{1,1,0,0}};
  const auto ue=codec.encode_uart(uart,Direction::CydToStation,dest(a)); CHECK(ue.value && a[*ue.value-1]==0);
  rc::wire::UartReceiver rx;
  CHECK(!rx.feed(0,Direction::CydToStation));
  for(std::size_t i=0;i<*ue.value-1;++i) CHECK(!rx.feed(a[i],Direction::CydToStation));
  const auto complete=rx.feed(0,Direction::CydToStation); CHECK(complete && complete->value);
  for(unsigned i=0;i<200;++i) CHECK(!rx.feed(1,Direction::CydToStation));
  const auto overflow=rx.feed(0,Direction::CydToStation); CHECK(overflow && overflow->error==Reject::Length && !overflow->value);
  for(unsigned repeat=0;repeat<2;++repeat) {
    for(std::size_t i=0;i<*ue.value-1;++i) CHECK(!rx.feed(a[i],Direction::CydToStation));
    CHECK(rx.feed(0,Direction::CydToStation)->value);
  }
  rx.feed(2,Direction::CydToStation); rx.reset(); CHECK(!rx.feed(0,Direction::CydToStation));
  // Toutes les capacités UART insuffisantes sont transactionnelles.
  out.fill(0xa5); before=out;
  for(std::size_t cap=0;cap<*ue.value;++cap) { CHECK(!codec.encode_uart(uart,Direction::CydToStation,dest(out,cap)).value); CHECK(out==before); }
  // 20000 buffers arbitraires + paquets structurés CRC-valide sont exercés sous sanitizers.
  // Toute acceptation doit se réencoder puis se décoder ; aucun Result partiel.
  unsigned accepted=0;
  for(unsigned i=0;i<20000;++i) {
    const auto length=rng()%257;
    for(auto& byte:b) byte=static_cast<std::uint8_t>(rng());
    const auto direction=static_cast<Direction>(rng()%4);
    for(bool radio:{false,true}) {
      if(radio) {
        auto r=codec.decode_radio(view(b,length),direction);
        CHECK((r.error==Reject::None)==r.value.has_value());
        if(r.value) { ++accepted; CHECK(codec.encode_radio(*r.value,direction,dest(out)).value); }
      } else {
        auto r=codec.decode_uart(view(b,length),direction);
        CHECK((r.error==Reject::None)==r.value.has_value());
        if(r.value) { ++accepted; CHECK(codec.encode_uart(*r.value,direction,dest(out)).value); }
      }
    }
    // Mutations de COMMAND avec CRC recalculé : positifs et négatifs sémantiques.
    b.fill(0); CHECK(codec.encode_radio(frame,Direction::StationToCar,dest(b)).value);
    b[32+rng()%8]=static_cast<std::uint8_t>(rng()); crc(b,n);
    const auto r=codec.decode_radio(view(b,n),Direction::StationToCar);
    CHECK((r.error==Reject::None)==r.value.has_value());
    if(r.value) {
      ++accepted; const auto e=codec.encode_radio(*r.value,Direction::StationToCar,dest(out));
      CHECK(e.value && *e.value==n && std::equal(b.begin(),b.begin()+n,out.begin()));
    }
  }
  CHECK(accepted>0);
  std::cout << "CRC=0x29b1 ; COBS 516 motifs ; 20000 buffers et mutations CRC-valide ; wrap, erreurs atomiques et reprise UART OK\n";
}
