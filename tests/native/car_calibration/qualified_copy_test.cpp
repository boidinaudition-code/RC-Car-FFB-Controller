#include "car_calibration_store.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <cstdio>
#include <future>
using namespace rc::contracts;
using namespace rc::car;
namespace s=rc::settings;
using Io=s::test::MemoryNvs;
constexpr auto imu=CalibrationKind::Imu, vehicle=CalibrationKind::Vehicle;
CalibrationContext context() {
  CalibrationContext c{}; c.identity_attested=true;
  c.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1}; return c;
}
s::Blob record(std::uint32_t rev,CalibrationContext c=context(),int accel=-7,int gyro=9) {
  ImuCalibrationV1 p{c.current_identity,*c.attested_transform,{accel,2,-3},{4,-5,gyro}};
  s::Blob b; auto n=s::CalibrationV1{}.encode_calibration({imu,rev,p},c,{b.bytes.data(),80});
  assert(n.value==80); b.size=*n.value; return b;
}
void seed(Io& io,const char* key,const s::Blob& b) {io.durable[key]={b.bytes.begin(),b.bytes.begin()+b.size};}
void s1() {
  struct Pair {std::optional<unsigned> a,b; std::optional<Slot> selected;};
  for(auto p:{Pair{1,{},Slot::A},Pair{{},1,Slot::B},Pair{3,2,Slot::A},Pair{2,3,Slot::B},Pair{4,4,Slot::A},Pair{0xffffffffu,0,Slot::B},Pair{0,0x80000000u,{}}}) {
    Io io; if(p.a) seed(io,"imu_a",record(*p.a)); if(p.b) seed(io,"imu_b",record(*p.b));
    CarCalibrationStore store(io); store.load(context(),context()); auto f=store.capture_imu_ram();
    assert(f && f->slot==p.selected && bool(f->qualified_record)==bool(p.selected));
    if(p.selected) assert(s::equal(f->qualified_record->record,record(*(p.selected==Slot::A?p.a:p.b))));
    else assert(f->validity==RecordValidity::Ambiguous && f->cause==Reject::Revision);
  }
}
void s2() {
  for(int n=0;n<6;++n) {Io io; auto c=context(); if(n==1)c.current_identity.bytes[23]=42;
    if(n==2)c.attested_transform=std::array<std::int8_t,9>{0,-1,0,1,0,0,0,0,1};
    auto b=record(n==3?8:7,c,n==4?800:-7,n==5?-900:9); seed(io,"imu_a",b);
    c.invalidation_marker=true; c.confirmed_range_deg=270; CarCalibrationStore store(io);store.load(c,c);
    io.durable.clear(); const auto before=io.operations; auto f=store.capture_imu_ram();
    assert(f && f->qualified_record && s::equal(f->qualified_record->record,b));
    assert(f->supplied.invalidation_marker && !f->effective.invalidation_marker && f->effective.confirmed_range_deg==270);
    assert(f->effective.current_identity.bytes==c.current_identity.bytes && f->effective.attested_transform==c.attested_transform);
    assert(store.check_imu_ticket(f->qualified_record->ticket)==TicketCheck::Current && io.operations==before);
  }
}
void s3() {
  Io io;seed(io,"imu_a",record(1)); CarCalibrationStore store(io);store.load(context(),context());
  auto a=store.capture_imu_ram().value().qualified_record.value(); auto h=store.request_invalidation(vehicle);assert(h.value);
  assert(!store.capture_imu_ram()->qualified_record && store.check_imu_ticket(a.ticket)==TicketCheck::NotCurrent);
  for(int n=0;n<3;++n)store.work();
  auto f=store.capture_imu_ram().value();
  assert(f.qualified_record && f.origin==ReadOrigin::InitialLoad && !f.read_handle.value && f.transition_handle.value==h.value->value);
  assert(f.qualified_record->ticket.generation!=a.ticket.generation && s::equal(f.qualified_record->record,a.record));
}
struct Gate:Io {
  bool armed{}; std::promise<void> entered,resume;
  void gate(){if(armed){entered.set_value();resume.get_future().wait();}}
  s::IoRead read(const char* k,MutableBytes b)override{gate();return Io::read(k,b);}
  bool write(const char* k,Bytes b)override{gate();return Io::write(k,b);}
  bool commit()override{gate();return Io::commit();}
};
void s4(){for(int phase=0;phase<6;++phase){Gate io;seed(io,"imu_a",record(1));CarCalibrationStore store(io);store.load(context(),context());
  auto a=store.capture_imu_ram()->qualified_record.value();assert(store.request_invalidation(imu).value);for(int i=0;i<3;++i)store.work();
  assert(store.request_commit(imu,record(2).view()).value);for(int i=0;i<phase;++i)store.work();io.armed=true;
  auto worker=std::async(std::launch::async,[&]{store.work();});io.entered.get_future().wait();assert(!store.capture_imu_ram());
  assert(store.check_imu_ticket(a.ticket)==TicketCheck::Unavailable);io.resume.set_value();worker.get();}}
void s5(){for(int failure=-1;failure<6;++failure)for(bool durable:{false,true}){Io io;seed(io,"imu_a",record(1));CarCalibrationStore store(io);store.load(context(),context());
  assert(store.request_invalidation(imu).value);for(int i=0;i<3;++i)store.work();auto original=io.durable;
  auto h=store.request_commit(imu,record(2).view()).value.value();io.fail_at=failure<0?-1:io.operations+failure+1;
  io.persist_on_failure=durable;io.persist_on_write=durable && (failure==0 || failure==3);
  for(int i=0;i<6;++i){assert(!store.capture_imu_ram()->qualified_record);store.work();if(i==failure)break;}
  auto f=store.capture_imu_ram().value(); if(failure<0){assert(f.qualified_record && !f.baseline && f.marker.baseline==1);io.durable["imu_b"][79]^=1;}
  else {assert(!f.qualified_record && store.poll(h).state==CommitState::Uncertain);assert(store.request_invalidation(vehicle).error==Reject::Uncertain);
    if(failure<=1)assert((io.durable.count("imu_b")!=0)==durable);
    if(failure==3 || failure==4)assert((io.durable["imu_invalid"]!=original["imu_invalid"])==durable);}
  CarCalibrationStore boot(io);boot.load(context(),context());if(failure<0)assert(!boot.capture_imu_ram()->qualified_record);else assert(store.poll(h).state==CommitState::Uncertain);
}}
void s6(){Io io;seed(io,"imu_a",record(1));std::optional<CarCalibrationStore> store;store.emplace(io);
  assert(!store->capture_imu_ram()->qualified_record);store->load(context(),context());auto t=store->capture_imu_ram()->qualified_record.value().ticket;
  store.emplace(io);store->load(context(),context());assert(store->check_imu_ticket(t)==TicketCheck::NotCurrent);
  assert(store->capture_imu_ram()->qualified_record->ticket.incarnation!=t.incarnation);store->load(context(),context());assert(!store->capture_imu_ram()->qualified_record);
}
// Trace à la frontière BlobIo : les écritures sont comparées octet par octet,
// y compris celles dont le retour est négatif.
struct TraceIo:Io {
  std::vector<std::pair<std::string,std::vector<std::uint8_t>>> trace;
  s::IoRead read(const char* k,MutableBytes b)override{
    trace.emplace_back(std::string("read:")+k,std::vector<std::uint8_t>{});return Io::read(k,b);
  }
  bool write(const char* k,Bytes b)override{
    trace.emplace_back(std::string("write:")+k,std::vector<std::uint8_t>(b.data,b.data+b.size));return Io::write(k,b);
  }
  bool commit()override{trace.emplace_back("commit",std::vector<std::uint8_t>{});return Io::commit();}
};
auto scenario(bool observe,bool fault){
  TraceIo io;seed(io,"imu_a",record(1));CarCalibrationStore store(io);store.load(context(),context());
  std::vector<unsigned> results; Ticket t{};
  auto probe=[&]{if(observe){auto f=store.capture_imu_ram();assert(f);if(f->qualified_record)t=f->qualified_record->ticket;(void)store.check_imu_ticket(t);}};
  auto request=[&](auto r){results.push_back(unsigned(r.error)); results.push_back(r.value?r.value->value:0);return r;};
  auto run=[&](CommitHandle h,int steps){for(int i=0;i<=steps;++i){probe();auto p=store.poll(h);results.insert(results.end(),{p.handle.value,unsigned(p.state),unsigned(p.cause),p.verified_revision.has_value(),p.verified_revision.value_or(0)});
    for(auto k:{imu,vehicle}){auto c=store.config_check(k);results.insert(results.end(),{unsigned(c.kind),unsigned(c.validity),unsigned(c.cause),c.marker_present,c.revision.has_value(),c.revision.value_or(0)});}
    if(i<steps) store.work();}};
  probe();auto vh=request(store.request_invalidation(vehicle)).value.value();request(store.request_invalidation(imu));run(vh,3);
  request(store.request_commit(imu,record(1).view()));run(request(store.request_invalidation(imu)).value.value(),3);
  if(fault){io.fail_at=io.operations+5;io.persist_on_failure=true;}
  run(request(store.request_commit(imu,record(2).view())).value.value(),6);probe();request(store.request_invalidation(vehicle));
  store.load(context(),context());probe();return std::make_tuple(results,io.trace,io.durable,io.staged);
}
int main(int argc,char** argv){assert(argc==2);void(*tests[])()={s1,s2,s3,s4,s5,s6};auto n=argv[1][0]-'1';assert(n>=0 && n<6);tests[n]();
  if(n==4)for(bool fault:{false,true}) assert(scenario(false,fault)==scenario(true,fault));}
