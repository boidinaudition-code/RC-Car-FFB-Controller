#include "radio/session.hpp"
#include "radio/ingress.hpp"
#include "radio/pairing.hpp"
#include "wire/codec.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace rc::contracts;
using namespace rc::radio;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while(false)
struct Mock final : Backend {
  bool ready{true}, fail{}; std::uint64_t nonce{100};
  std::vector<std::vector<std::uint8_t>> sent;
  bool encrypted_peer_ready() const override { return ready; }
  bool fresh_nonce(std::uint64_t& out) override { out=++nonce; return true; }
  bool try_send(Bytes b) override {
    if(fail) return false;
    sent.emplace_back(b.data,b.data+b.size); return true;
  }
};
struct Pair {
  Mock sb, vb; Session s{Role::Station,sb}, v{Role::Car,vb};
  std::uint32_t now{};
  void to_car() { auto b=sb.sent.back(); v.receive({b.data(),b.size()},now); }
  void to_station() { auto b=vb.sent.back(); s.receive({b.data(),b.size()},now); }
  explicit Pair(std::uint32_t start=0) : now(start) {
    v.set_outputs_safe(true);
    Telemetry t; t.state=State::Disarmed; v.set_local_telemetry(t);
    CHECK(s.begin(now)); s.tick(now); CHECK(sb.sent.size()==1);
    to_car(); CHECK(vb.sent.size()==1); to_station();
    CHECK(sb.sent.size()==2); to_car(); CHECK(vb.sent.size()==2); to_station();
    CHECK(s.observation(now).session.valid); CHECK(v.observation(now).session.valid);
    CHECK(s.observation(now).remote_state==State::Disarmed);
    CHECK(s.observation(now).link_health.valid);
    CHECK(!v.observation(now).command_health.valid);
  }
};
static void inject(Session& s, RadioFrame f, Direction d, std::uint32_t now) {
  rc::wire::Codec codec; std::array<std::uint8_t,128> b{};
  auto n=codec.encode_radio(f,d,{b.data(),b.size()}); CHECK(n.value);
  s.receive({b.data(),*n.value},now);
}
static RadioFrame command(const Pair& p, std::uint32_t seq, std::uint32_t ack, bool valid, std::uint16_t flags=0) {
  auto id=p.s.observation(p.now).session;
  return {{RadioType::Command,id.station_nonce,id.car_epoch,seq,ack,valid},Command{0,0,0,flags}};
}
static void ack_admission() {
  Pair p;
  // Structure valide ne veut pas dire admission. ARM et RUN sans ACK sont refusés.
  for(auto flags : {kCommandArm,kCommandRun}) {
    inject(p.v,command(p,2,0,false,flags),Direction::StationToCar,10);
    CHECK(!p.v.observation(10).command_health.valid); CHECK(!p.v.take_command());
  }
  CHECK(p.s.send_command(Command{},20)); p.now=20; p.to_car();
  CHECK(p.v.observation(20).command_health.valid); CHECK(p.v.take_command());
  CHECK(p.v.send_telemetry(21)); p.now=21; p.to_station();
  CHECK(p.s.observation(21).ack_health.last_progress_ms==21);
  CHECK(p.s.status(21).rtt_ms==1);
  // ACK répété admissible, mais pas de progression ni nouvelle RTT.
  CHECK(p.v.send_telemetry(30)); p.now=30; p.to_station();
  CHECK(p.s.observation(30).ack_health.last_progress_ms==21);
  CHECK(p.s.observation(30).link_health.last_valid_ms==30);
  // Arrêt sans ACK reste prioritaire et invalide immédiatement le tuple.
  inject(p.v,command(p,4,0,false,kCommandStop),Direction::StationToCar,31);
  CHECK(p.v.take_stop()); CHECK(!p.v.observation(31).session.valid);
  CHECK(!p.v.take_command());
}
static void expiry() {
  Pair p; CHECK(p.s.send_command(Command{},20)); p.now=20; p.to_car();
  p.v.tick(139); CHECK(p.v.observation(139).session.valid);
  // Une donnée au seuil ne sauve pas une session expirée.
  auto f=command(p,3,1,true);
  inject(p.v,f,Direction::StationToCar,140);
  CHECK(!p.v.observation(140).session.valid); CHECK(p.v.take_stop());
  CHECK(!p.v.take_command());
  p.s.tick(150); CHECK(!p.s.observation(150).session.valid);
}
static void b1() {
  Pair p;
  CHECK(p.s.send_command(Command{0,0,0,kCommandArm},10,7)); p.now=10; p.to_car();
  auto req=p.s.observation(10).arm_request;
  CHECK(req.valid && req.input_epoch==7 && req.arm_seq==2 && req.sent_ms==10);
  Telemetry t; t.state=State::Armed; p.v.set_local_telemetry(t);
  CHECK(p.v.send_telemetry(11)); p.now=11; p.to_station();
  auto proof=p.s.observation(11).arm_confirmation;
  CHECK(proof.valid && proof.ack_kind==ArmAckKind::Arm && proof.input_epoch==7);
  CHECK(proof.arm_seq==req.arm_seq && proof.arm_sent_ms==req.sent_ms);
  CHECK(p.s.send_command(Command{},12,7)); p.now=12; p.to_car();
  CHECK(p.v.send_telemetry(13)); p.now=13; p.to_station();
  CHECK(p.s.observation(13).arm_confirmation.ack_kind==ArmAckKind::PostArmNeutral);
  CHECK(!p.s.send_command(Command{0,0,0,kCommandArm},14,7));
  CHECK(!p.s.observation(163).arm_confirmation.valid);
  p.s.invalidate(); CHECK(!p.s.observation(14).arm_request.valid);
  Mock backend; backend.fail=true; Session s(Role::Station,backend);
  CHECK(s.begin(0)); s.tick(0); CHECK(!s.observation(0).arm_request.valid);
}
static void imu_separation() {
  Pair p;
  ImuCalRequest req{12,1,ImuAction::Query,0};
  CHECK(p.s.send_service(req,20)); p.now=20; p.to_car();
  auto service=p.v.take_service(); CHECK(service && service->received_ms==20);
  CHECK(std::get<ImuCalRequest>(service->frame.payload).transaction_id==12);
  CHECK(!p.v.observation(20).command_health.valid);
  ImuCalStatus status; status.transaction_id=12; status.request_id=1; status.phase=ImuPhase::RecordStatus;
  CHECK(p.v.send_service(status,21)); p.now=21; p.to_station();
  CHECK(p.s.take_service()); CHECK(p.s.observation(21).link_health.last_valid_ms==0);
  CHECK(p.s.observation(21).ack_health.last_progress_ms==0);
  // ACK visant une seq IMU rejeté, bien qu'issue du même tuple.
  auto f=command(p,3,2,true);
  inject(p.v,f,Direction::StationToCar,22);
  CHECK(!p.v.observation(22).command_health.valid);
  CHECK(p.s.send_command(Command{},23)); p.now=23; p.to_car();
  CHECK(p.v.observation(23).command_health.valid); // ACK dernier TELEMETRY, pas STATUS.
  CHECK(p.v.send_telemetry(24)); p.now=24; p.to_station();
  CHECK(p.s.observation(24).link_health.last_valid_ms==24);
  CHECK(p.s.send_service(req,100)); p.now=100; p.to_car();
  CHECK(p.v.observation(100).command_health.last_valid_ms==23);
  p.v.tick(143); CHECK(!p.v.observation(143).session.valid);
  CHECK(!p.v.take_service());
}
static void callback_ingress() {
  const Mac peer{{2,0,0,0,0,1}}, other{{2,0,0,0,0,2}};
  Ingress ingress(peer);
  std::array<std::uint8_t,42> data{};
  CHECK(!ingress.push(other,true,{data.data(),data.size()},1));
  CHECK(!ingress.push(peer,false,{data.data(),data.size()},1));
  CHECK(!ingress.pop());
  CHECK(ingress.push(peer,true,{data.data(),data.size()},2));
  data[0]=99; auto packet=ingress.pop(); CHECK(packet && packet->data[0]==0 && packet->received_ms==2);
  for(unsigned i=0;i<8;++i) CHECK(ingress.push(peer,true,{data.data(),data.size()},i));
  CHECK(!ingress.push(peer,true,{data.data(),data.size()},9));
  CHECK(ingress.take_loss()); CHECK(!ingress.take_loss());
  CHECK(ingress.rejected()==2 && ingress.dropped()==1);
  Pair p;
  auto f=command(p,2,1,true);
  rc::wire::Codec codec; std::array<std::uint8_t,128> raw{};
  auto n=codec.encode_radio(f,Direction::StationToCar,{raw.data(),raw.size()}); CHECK(n.value);
  p.v.receive_at({raw.data(),*n.value},20,40);
  CHECK(p.v.observation(40).command_health.last_valid_ms==20);
  p.v.tick(140); CHECK(!p.v.observation(140).session.valid);
}
static void provisioning() {
  LocalPairing cfg;
  CHECK(!valid_pairing(cfg));
  cfg.peer={{2,0,0,0,0,1}}; cfg.channel=6; cfg.isolated=cfg.outputs_safe=cfg.operator_attested=cfg.entropy_verified=true;
  cfg.pmk.fill(1); cfg.lmk.fill(2); CHECK(valid_pairing(cfg));
  cfg.peer[0]=1; CHECK(!valid_pairing(cfg)); cfg.peer[0]=2;
  cfg.channel=0; CHECK(!valid_pairing(cfg)); cfg.channel=6;
  cfg.lmk=cfg.pmk; CHECK(!valid_pairing(cfg));
}
static void adversarial() {
  // Rejeu et réordonnancement ne rafraîchissent rien ; pertes intermédiaires permises.
  Pair p;
  inject(p.v,command(p,4,1,true),Direction::StationToCar,10);
  CHECK(p.v.observation(10).command_health.last_valid_ms==10);
  inject(p.v,command(p,4,1,true),Direction::StationToCar,20);
  CHECK(p.v.status(20).reject_reason==Reject::Sequence);
  inject(p.v,command(p,3,1,true),Direction::StationToCar,30);
  CHECK(p.v.observation(30).command_health.last_valid_ms==10);
  inject(p.v,command(p,5,999,true),Direction::StationToCar,40);
  CHECK(p.v.status(40).reject_reason==Reject::Ack);
  auto wrong=command(p,5,1,true); ++wrong.header.car_epoch;
  inject(p.v,wrong,Direction::StationToCar,41); CHECK(p.v.status(41).reject_reason==Reject::Tuple);
  // Sauts modulo bornés, wrap et demi-espace refusé.
  inject(p.v,command(p,0x7fffffffu,1,true),Direction::StationToCar,42);
  inject(p.v,command(p,0xfffffffeu,1,true),Direction::StationToCar,43);
  inject(p.v,command(p,0xffffffffu,1,true),Direction::StationToCar,44);
  inject(p.v,command(p,0,1,true),Direction::StationToCar,45);
  CHECK(p.v.status(45).rx_seq==0);
  inject(p.v,command(p,0x80000000u,1,true),Direction::StationToCar,46);
  CHECK(p.v.status(46).reject_reason==Reject::Sequence);
  CHECK(p.v.observation(46).command_health.last_valid_ms==45);
  // Mauvaises versions/CRC/réserves ne rafraîchissent aucun timer au consommateur.
  rc::wire::Codec codec; std::array<std::uint8_t,128> raw{};
  auto n=codec.encode_radio(command(p,1,1,true),Direction::StationToCar,{raw.data(),raw.size()}); CHECK(n.value);
  const auto original=raw;
  for(std::uint8_t version=1;version<5;++version) {
    raw=original; raw[2]=version; auto crc=rc::wire::crc16({raw.data(),*n.value-2});
    raw[*n.value-2]=static_cast<std::uint8_t>(crc); raw[*n.value-1]=static_cast<std::uint8_t>(crc>>8);
    p.v.receive({raw.data(),*n.value},47); CHECK(p.v.status(47).reject_reason==Reject::Version);
  }
  raw=original; raw[29]=1; auto crc=rc::wire::crc16({raw.data(),*n.value-2});
  raw[*n.value-2]=static_cast<std::uint8_t>(crc); raw[*n.value-1]=static_cast<std::uint8_t>(crc>>8);
  p.v.receive({raw.data(),*n.value},48); CHECK(p.v.status(48).reject_reason==Reject::Reserved);
  raw=original; raw[35]^=1; p.v.receive({raw.data(),*n.value},49); CHECK(p.v.status(49).reject_reason==Reject::Crc);
  p.v.receive({raw.data(),*n.value-1},50);
  CHECK(p.v.observation(50).command_health.last_valid_ms==45);
  // Deadline ACK TX voiture à 120 inclusive, même si commande précédente récente.
  // Nouveau tuple : seq=1 ne doit jamais être réutilisée après le wrap ci-dessus.
  Pair a;
  inject(a.v,command(a,2,1,true),Direction::StationToCar,119);
  CHECK(a.v.observation(119).command_health.last_valid_ms==119);
  inject(a.v,command(a,3,1,true),Direction::StationToCar,120);
  CHECK(a.v.observation(120).command_health.last_valid_ms==119);
  // DISARM sans ACK, même avec RUN, domine sans activation.
  inject(a.v,command(a,4,0,false,kCommandDisarm|kCommandRun),Direction::StationToCar,121);
  CHECK(a.v.take_disarm() && !a.v.take_stop()); CHECK(!a.v.take_command());
}
static void b1_adverse() {
  Pair p;
  CHECK(p.s.send_command(Command{0,0,0,kCommandArm},10,7)); p.now=10; p.to_car();
  auto session=p.s.observation(10).session;
  Telemetry t; t.state=State::Armed;
  RadioFrame f{{RadioType::Telemetry,session.station_nonce,session.car_epoch,2,1,true},t};
  inject(p.s,f,Direction::CarToStation,11);
  CHECK(p.s.observation(11).arm_confirmation.ack_kind==ArmAckKind::None);
  ++f.header.seq; f.header.ack_seq=123;
  inject(p.s,f,Direction::CarToStation,12); CHECK(p.s.observation(12).link_health.last_valid_ms==11);
  CHECK(p.s.send_command(Command{1,0,0,0},13,7));
  ++f.header.seq; f.header.ack_seq=3; inject(p.s,f,Direction::CarToStation,14);
  CHECK(p.s.observation(14).arm_confirmation.ack_kind==ArmAckKind::None);
  p.s.input_epoch_changed(8); CHECK(!p.s.observation(15).arm_request.valid);
  CHECK(!p.s.observation(15).arm_confirmation.valid); CHECK(p.s.take_stop());
  Pair q; CHECK(q.s.send_command(Command{0,0,0,kCommandArm},10,9));
  q.sb.fail=true; CHECK(!q.s.send_command(Command{},11,9)); CHECK(!q.s.observation(11).arm_request.valid);
  Pair r; r.v.inhibit_driving(true);
  inject(r.v,command(r,2,1,true,kCommandArm),Direction::StationToCar,10);
  CHECK(r.v.take_stop() && !r.v.take_command()); CHECK(!r.v.observation(10).session.valid);
}
static void capture() {
  Pair p;
  CHECK(!p.s.start_capture(0,0)); CHECK(!p.s.start_capture(11,0));
  CHECK(p.s.start_capture(1,0));
  CHECK(p.s.send_command(Command{},20)); p.now=20; p.to_car();
  CHECK(p.v.send_telemetry(21)); p.now=21; p.to_station();
  auto entry=p.s.take_capture(); CHECK(entry && entry->session_id==1 && entry->accepted>0);
  CHECK(!p.s.take_capture());
  p.s.tick(1000); CHECK(!p.s.capture_active(1000));
}
static void handshake_loss() {
  Mock b; Session car(Role::Car,b); Telemetry t; t.state=State::Disarmed; car.set_local_telemetry(t);
  RadioFrame hello{{RadioType::Hello,55,0,0,0,false},{}};
  inject(car,hello,Direction::StationToCar,0); CHECK(b.sent.empty()); // sorties sûres non attestées
  car.set_outputs_safe(true);
  inject(car,hello,Direction::StationToCar,1); CHECK(b.sent.size()==1);
  auto offer=b.sent.back();
  inject(car,hello,Direction::StationToCar,400); CHECK(b.sent.back()==offer);
  // Doublon ne prolonge pas 500 ms.
  auto decoded=rc::wire::Codec{}.decode_radio({offer.data(),offer.size()},Direction::CarToStation); CHECK(decoded.value);
  auto confirm=*decoded.value; confirm.header.type=RadioType::Confirm; confirm.header.seq=1;
  inject(car,confirm,Direction::StationToCar,501); CHECK(!car.observation(501).session.valid);
  inject(car,hello,Direction::StationToCar,502); CHECK(b.sent.back()!=offer);
  Mock sb; Session station(Role::Station,sb); CHECK(station.begin(0)); station.tick(0);
  station.tick(99); CHECK(sb.sent.size()==1); station.tick(100); CHECK(sb.sent.size()==2);
  station.tick(500); CHECK(!station.send_command(Command{},500));
  auto old=sb.sent.front(); CHECK(station.begin(501)); station.tick(501); CHECK(sb.sent.back()!=old);
  Mock bad; bad.nonce=~std::uint64_t{0}; Session zero(Role::Station,bad); CHECK(!zero.begin(0));
}
static void ack_history_and_clock() {
  Pair p;
  // Écraser CONFIRM avec 64 COMMAND TX, sans réception distante artificielle.
  for(unsigned i=0;i<64;++i) CHECK(p.s.send_command(Command{},1));
  auto id=p.s.observation(1).session; Telemetry t; t.state=State::Disarmed;
  RadioFrame f{{RadioType::Telemetry,id.station_nonce,id.car_epoch,2,1,true},t};
  inject(p.s,f,Direction::CarToStation,2); CHECK(p.s.status(2).reject_reason==Reject::Ack);
  f.header.ack_seq=65; inject(p.s,f,Direction::CarToStation,3);
  CHECK(p.s.observation(3).ack_health.last_progress_ms==3);
  f.header.seq=3; f.header.ack_seq=64; inject(p.s,f,Direction::CarToStation,4);
  CHECK(p.s.observation(4).link_health.last_valid_ms==3);
  // ACK vers émission postérieure à la réception locale => impossible.
  f.header.seq=3; f.header.ack_seq=65;
  rc::wire::Codec codec; std::array<std::uint8_t,128> raw{};
  auto n=codec.encode_radio(f,Direction::CarToStation,{raw.data(),raw.size()}); CHECK(n.value);
  p.s.receive_at({raw.data(),*n.value},0,5);
  CHECK(p.s.observation(5).link_health.last_valid_ms==3);
  // Wrap horloge monotone : même deadline inclusive.
  Pair q(0xfffffff0u);
  q.v.tick(0x67u); CHECK(q.v.observation(0x67u).session.valid);
  q.v.tick(0x68u); CHECK(!q.v.observation(0x68u).session.valid);
}
static void lifecycle() {
  Pair p;
  CHECK(p.s.observation(0).telemetry && p.s.observation(0).telemetry->state==State::Disarmed);
  CHECK(!p.s.observation(150).telemetry);
  const auto id=p.s.observation(0).session;
  p.v.invalidate(); CHECK(!p.v.observation(1).session.valid);
  auto old=command(p,2,1,true,kCommandArm);
  inject(p.v,old,Direction::StationToCar,1); CHECK(!p.v.take_command());
  p.s.invalidate(); CHECK(p.s.begin(2)); p.s.tick(2); p.now=2; p.to_car(); p.to_station(); p.to_car(); p.to_station();
  CHECK(p.s.observation(2).session.station_nonce!=id.station_nonce);
  CHECK(p.s.observation(2).session.car_epoch!=id.car_epoch);
  CHECK(!p.s.observation(2).arm_request.valid && !p.s.observation(2).arm_confirmation.valid);
  inject(p.v,old,Direction::StationToCar,3); CHECK(!p.v.take_command());
  p.v.inhibit_driving(true); p.v.inhibit_driving(false);
  inject(p.v,command(p,2,1,true,kCommandRun),Direction::StationToCar,4);
  CHECK(p.v.take_stop()); CHECK(!p.v.observation(4).session.valid);
  // Un cycle complet ne doit pas réadmettre seq=1 dans le tuple, wrap 0 autorisé.
  Pair q;
  for(auto seq : {0x7fffffffu,0xfffffffeu,0xffffffffu,0u})
    inject(q.v,command(q,seq,1,true),Direction::StationToCar,1);
  CHECK(q.v.observation(1).session.valid);
  inject(q.v,command(q,1,1,true),Direction::StationToCar,2);
  CHECK(!q.v.observation(2).session.valid);
}
static void deadlines_and_latest() {
  Pair p;
  CHECK(p.s.send_command(Command{0,0,0,kCommandArm},10,4)); p.now=10; p.to_car();
  for(std::uint32_t t=20;t<160;t+=20) {
    CHECK(p.s.send_command(Command{},t,4)); p.now=t; p.to_car();
    CHECK(p.v.send_telemetry(t+1)); p.now=t+1; p.to_station();
  }
  p.s.tick(159); CHECK(p.s.observation(159).session.valid);
  p.s.tick(160); CHECK(!p.s.observation(160).session.valid && p.s.take_stop());
  CHECK(!p.s.observation(160).arm_request.valid && !p.s.observation(160).arm_confirmation.valid);
  Pair q;
  CHECK(q.s.send_command(Command{1,0,0,0},10)); q.now=10; q.to_car();
  CHECK(q.s.send_command(Command{2,0,0,0},11)); q.now=11; q.to_car();
  auto latest=q.v.take_command(); CHECK(latest && latest->steering==2); CHECK(!q.v.take_command());
  CHECK(q.v.start_capture(1,11));
  auto f=command(q,99,1,true);
  for(unsigned i=0;i<34;++i) inject(q.v,f,Direction::StationToCar,12);
  CHECK(q.v.capture_dropped()==2);
  unsigned count=0; while(q.v.take_capture()) ++count; CHECK(count==32);
  q.v.stop_capture(); CHECK(!q.v.capture_active(12));
  q.vb.ready=false; q.v.tick(13); CHECK(!q.v.observation(13).session.valid && q.v.take_stop());
}
int main() {
  deadlines_and_latest();
  lifecycle();
  handshake_loss(); ack_history_and_clock();
  adversarial(); b1_adverse(); capture();
  provisioning();
  callback_ingress();
  b1(); imu_separation();
  ack_admission(); expiry();
  Pair p;
  CHECK(p.s.observation(0).session.station_nonce==p.v.observation(0).session.station_nonce);
  CHECK(p.s.observation(0).session.car_epoch==p.v.observation(0).session.car_epoch);
  std::puts("radio handshake: PASS");
}
