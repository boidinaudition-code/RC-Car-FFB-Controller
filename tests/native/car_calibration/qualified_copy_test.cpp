#include "car_calibration_store.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <cstdio>
#include <future>
#include <type_traits>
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
void rejected_loads() {
  enum class Input {Absent, Short, Crc, Identity, Transform, Conflict, ReadError};
  struct Case {Input input; RecordValidity validity; Reject cause;};
  using V=RecordValidity;
  for(auto p:{Case{Input::Absent,V::Absent,Reject::Length},Case{Input::Short,V::Invalid,Reject::Length},
              Case{Input::Crc,V::Invalid,Reject::Crc},Case{Input::Identity,V::Invalid,Reject::Identity},
              Case{Input::Transform,V::Invalid,Reject::Identity},Case{Input::Conflict,V::Ambiguous,Reject::Revision},
              Case{Input::ReadError,V::Uncertain,Reject::Uncertain}}) {
    Io io; auto c=context(); auto a=record(1);
    if(p.input==Input::Short) --a.size;
    if(p.input==Input::Crc) a.bytes[79]^=1;
    if(p.input==Input::Identity) ++c.current_identity.bytes[0];
    if(p.input==Input::Transform) c.attested_transform=std::array<std::int8_t,9>{0,-1,0,1,0,0,0,0,1};
    if(p.input==Input::Conflict) seed(io,"imu_b",record(1,c,8));
    if(p.input!=Input::Absent) seed(io,"imu_a",a);
    if(p.input==Input::ReadError) io.fail_at=5; // vehicle flag/A/B, IMU flag, IMU A
    CarCalibrationStore store(io);
    assert(store.capture_imu_ram()->obstacles & NotLoaded);
    store.load(context(),c); const auto f=store.capture_imu_ram().value();
    assert(f.validity==p.validity && f.cause==p.cause && !f.slot && !f.revision);
    assert(!(f.obstacles & NotLoaded) && (f.obstacles & SelectionNotValid) && !f.qualified_record);
  }
}
void s1() {
  rejected_loads();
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
void vehicle_uncertain_with_valid_imu() {
  Io io; seed(io,"imu_a",record(1)); CarCalibrationStore store(io);
  store.load(context(),context());
  const auto initial=store.capture_imu_ram().value().qualified_record.value();
  const auto h=store.request_invalidation(vehicle).value.value();
  io.fail_at=io.operations+1; // Premier write de l'invalidation Vehicle.
  store.work();
  assert(store.poll(h).state==CommitState::Uncertain);
  assert(store.request_invalidation(imu).error==Reject::Uncertain);
  const auto f=store.capture_imu_ram().value();
  assert(f.global_job==RamJob::None && f.validity==RecordValidity::Valid);
  assert(f.slot==Slot::A && f.revision==1 && f.origin==ReadOrigin::InitialLoad);
  assert(store.check_imu_ticket(initial.ticket)==TicketCheck::NotCurrent);
  assert(!f.qualified_record);
  assert(f.obstacles==GlobalUncertain);
}
void s3() {
  vehicle_uncertain_with_valid_imu();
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
void worker_boundaries(){for(int phase=0;phase<6;++phase){Gate io;seed(io,"imu_a",record(1));CarCalibrationStore store(io);store.load(context(),context());
  auto a=store.capture_imu_ram()->qualified_record.value();assert(store.request_invalidation(imu).value);for(int i=0;i<3;++i)store.work();
  assert(store.request_commit(imu,record(2).view()).value);for(int i=0;i<phase;++i)store.work();io.armed=true;
  auto worker=std::async(std::launch::async,[&]{store.work();});io.entered.get_future().wait();assert(!store.capture_imu_ram());
  assert(store.check_imu_ticket(a.ticket)==TicketCheck::Unavailable);io.resume.set_value();worker.get();}}
// Après Clear, le journal compare à la dernière révision ; S doit aussi
// comparer à la frontière durable. L'ordre série n'est pas transitif.
void baseline_after_clear() {
  for (auto rev : {0x80000001u, 0x80000000u}) {
    Io io; seed(io,"imu_a",record(1)); CarCalibrationStore store(io);
    store.load(context(),context());
    auto finish=[&](auto request,int steps) {
      assert(request.value);
      for(int i=0;i<steps;++i) {
        assert(store.poll(*request.value).state==CommitState::Pending);
        store.work();
      }
      assert(store.poll(*request.value).state==CommitState::Verified);
    };
    finish(store.request_invalidation(imu),3);
    const auto invalid=store.capture_imu_ram().value();
    assert(invalid.marker.present && invalid.marker.verified && invalid.marker.baseline==invalid.revision && invalid.revision==1);
    assert(!invalid.qualified_record && (invalid.obstacles & MarkerPresent));
    finish(store.request_commit(imu,record(2).view()),6);
    finish(store.request_commit(imu,record(rev).view()),3);
    const auto f=store.capture_imu_ram().value();
    assert(f.revision==rev && f.validity==RecordValidity::Valid && !f.baseline);
    assert(!f.marker.present && f.marker.verified && f.marker.baseline==1);
    if(rev==0x80000001u) {
      assert(!f.qualified_record);
      assert(f.obstacles==BaselineNotSatisfied);
    } else {
      assert(f.qualified_record && s::equal(f.qualified_record->record,record(rev)));
      assert(store.check_imu_ticket(f.qualified_record->ticket)==TicketCheck::Current);
    }
    assert(invalid.obstacles & BaselineNotSatisfied);
  }
}
void s5(){baseline_after_clear();for(int failure=-1;failure<6;++failure)for(bool durable:{false,true}){Io io;seed(io,"imu_a",record(1));CarCalibrationStore store(io);store.load(context(),context());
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
namespace rc::settings {
struct S4Locks {
  static std::array<std::mutex*,4> of(CarCalibrationStore& store) {
    auto& cj=store.imu_;
    return {&store.mutex_, &cj.mutex_, &cj.journal_.mutex_, &cj.marker_.mutex_};
  }
};
}
namespace {
struct Rendezvous {
  std::promise<void> entered,release;
  void hold() { entered.set_value(); release.get_future().wait(); }
};
thread_local Rendezvous* at_response=nullptr;
}
namespace rc::car { void s4_response_ready() { if(at_response) at_response->hold(); } }

#ifdef RC_S4_ELF_COUNTERS
// Appels des objets liés dans cet exécutable, sur le seul thread lecteur.
struct Counts { unsigned allocations{}, attempts{}; std::array<pthread_mutex_t*,4> path{}; };
thread_local Counts* counting=nullptr;
extern "C" int __real_pthread_mutex_trylock(pthread_mutex_t*);
extern "C" int __wrap_pthread_mutex_trylock(pthread_mutex_t* m) {
  if(counting) {
    assert(counting->attempts < counting->path.size());
    counting->path[counting->attempts++]=m;
  }
  return __real_pthread_mutex_trylock(m);
}
#define S4_ALLOC(ret,name,args,call) \
  extern "C" ret __real_##name args; \
  extern "C" ret __wrap_##name args { if(counting) ++counting->allocations; return __real_##name call; }
S4_ALLOC(void*,malloc,(size_t n),(n))
S4_ALLOC(void*,calloc,(size_t n,size_t s),(n,s))
S4_ALLOC(void*,realloc,(void* p,size_t n),(p,n))
S4_ALLOC(void*,aligned_alloc,(size_t a,size_t n),(a,n))
S4_ALLOC(int,posix_memalign,(void** p,size_t a,size_t n),(p,a,n))
#define S4_NEW(name) \
  S4_ALLOC(void*,name,(size_t n),(n)) \
  S4_ALLOC(void*,name##St11align_val_t,(size_t n,std::align_val_t a),(n,a)) \
  S4_ALLOC(void*,name##RKSt9nothrow_t,(size_t n,const std::nothrow_t& t),(n,t)) \
  S4_ALLOC(void*,name##St11align_val_tRKSt9nothrow_t,(size_t n,std::align_val_t a,const std::nothrow_t& t),(n,a,t))
S4_NEW(_Znwm)
S4_NEW(_Znam)
#undef S4_NEW
#undef S4_ALLOC
#endif
using Locks=std::array<std::mutex*,4>;
template<class F> auto measured(Io& io,const Locks& locks,size_t attempts,F call) {
  auto ops=[&]{return std::make_tuple(io.operations-io.writes-io.commits,io.writes,io.commits);};
  const auto before=ops();
#ifdef RC_S4_ELF_COUNTERS
  Counts c; counting=&c;
#else
  (void)locks; (void)attempts;
#endif
  auto result=call();
#ifdef RC_S4_ELF_COUNTERS
  counting=nullptr;
  assert(c.allocations==0 && c.attempts==attempts);
  for(size_t i=0;i<attempts;++i) assert(c.path[i]==locks[i]->native_handle());
#endif
  assert(ops()==before);
  return result;
}
auto contention(size_t index,bool observe) {
  TraceIo io; auto a=record(1), b=record(2); seed(io,"imu_a",a);
  CarCalibrationStore store(io);store.load(context(),context());
  const auto locks=s::S4Locks::of(store);
  auto capture=[&](size_t n){return measured(io,locks,n,[&]{return store.capture_imu_ram();});};
  auto check=[&](Ticket t,size_t n){return measured(io,locks,n,[&]{return store.check_imu_ticket(t);});};
  Ticket t{};
  if(observe){t=capture(4).value().qualified_record.value().ticket; assert(check(t,4)==TicketCheck::Current);}
  Rendezvous gate;
  auto holder=std::async(std::launch::async,[&]{std::lock_guard<std::mutex> hold(*locks[index]); gate.hold();});
  gate.entered.get_future().wait();
  if(observe){assert(!capture(index+1)); assert(check(t,index+1)==TicketCheck::Unavailable);}
  // Le chemin Record n'utilise pas le flag. Ne pas inventer Busy pour lui.
  auto refused=index==3?store.request_invalidation(imu):store.request_commit(imu,b.view());
  assert(!refused.value && refused.error==(index==3?Reject::Validity:Reject::Busy));
  gate.release.set_value(); holder.get();
  if(observe){assert(check(t,4)==TicketCheck::Current); assert(capture(4)->generation==t.generation);}
  auto h=store.request_commit(imu,b.view()).value.value();
  std::vector<unsigned> results{unsigned(refused.error),h.value};
  for(int phase=0;phase<=3;++phase){
    auto r=store.poll(h); results.insert(results.end(),{r.handle.value,unsigned(r.state),unsigned(r.cause),r.verified_revision.value_or(0)});
    for(auto k:{imu,vehicle}){auto c=store.config_check(k);results.insert(results.end(),{unsigned(c.kind),unsigned(c.validity),unsigned(c.cause),c.marker_present,c.revision.has_value(),c.revision.value_or(0)});}
    if(observe){const auto f=capture(4).value(); assert(check(t,4)==TicketCheck::NotCurrent);
      if(phase<3) assert(f.global_job==RamJob::Record && !f.qualified_record);
      else {assert(f.qualified_record && s::equal(f.qualified_record->record,b));assert(check(f.qualified_record->ticket,4)==TicketCheck::Current);}}
    if(phase<3) store.work(); else assert(r.state==CommitState::Verified);
  }
  return std::make_tuple(results,io.trace,io.durable,io.staged);
}
// Rendez-vous à la construction du retour. Une acceptation avant le lecteur
// et une fin après le lecteur ne doivent jamais composer deux générations.
void response_order(bool ticket,bool pending) {
  Io io;auto a=record(1);seed(io,"imu_a",a);CarCalibrationStore store(io);store.load(context(),context());
  auto old=store.capture_imu_ram()->qualified_record.value();CommitHandle h{};
  if(pending){h=store.request_invalidation(vehicle).value.value(); store.work();store.work();}
  Rendezvous gate;std::optional<RamFacts> f;TicketCheck result{};
  auto reader=std::async(std::launch::async,[&]{at_response=&gate;
    if(ticket) result=store.check_imu_ticket(old.ticket); else f=store.capture_imu_ram();
    at_response=nullptr;});
  gate.entered.get_future().wait();
  for(auto m:s::S4Locks::of(store)){std::unique_lock<std::mutex> probe(*m,std::try_to_lock);assert(!probe);}
  auto busy=store.request_invalidation(vehicle);assert(!busy.value && busy.error==Reject::Busy);
  gate.release.set_value();reader.get();
  if(pending) store.work(); else h=store.request_invalidation(vehicle).value.value();
  if(ticket) assert(result==(pending?TicketCheck::NotCurrent:TicketCheck::Current));
  else if(pending) assert(!f.value().qualified_record && f->global.handle.value==h.value && f->global_job==RamJob::Invalidate);
  else assert(f.value().qualified_record && s::equal(f->qualified_record->record,a) && f->generation==old.ticket.generation);
  assert(store.check_imu_ticket(old.ticket)==TicketCheck::NotCurrent);
  auto after=store.capture_imu_ram().value();
  if(pending) assert(after.qualified_record && after.transition==Transition::Terminal && after.global.state==CommitState::Verified);
  else assert(!after.qualified_record && after.transition==Transition::AcceptedJob);
}
void s4(){worker_boundaries();for(size_t i=0;i<4;++i) assert(contention(i,false)==contention(i,true));
  for(bool ticket:{false,true}) for(bool pending:{false,true}) response_order(ticket,pending);}
namespace rc::car {
void s6_approach_incarnation_limit(); // Aucun point d'entrée dans le header produit.
void s6_with_store(settings::BlobIo&,void (*)(CarCalibrationStore&));
static_assert(!std::is_copy_constructible_v<CarCalibrationStore> && !std::is_move_constructible_v<CarCalibrationStore>);
struct S6Limits {
  static void seed_fresh(CarCalibrationStore& store) {
    assert(store.generation_==0);
    store.generation_=UINT64_MAX-5;
  }
};
}
// Un load, puis quatre transitions Vehicle à contenu IMU constant : MAX est
// encore qualifiable au terminal. Le Record suivant franchit la borne.
auto limits_run(CarCalibrationStore& store,TraceIo& io,bool observe,bool near_generation,
                bool no_incarnation,Ticket& initial,const std::vector<Ticket>& prior) {
  const auto a=record(1), b=record(2);
  seed(io,"imu_a",a);
  store.load(context(),context());
  const auto first=near_generation ? UINT64_MAX-4 : std::uint64_t{1};
  Ticket last{};
  auto probe=[&](unsigned step,bool pending) {
    if(!observe) return;
    const auto f=store.capture_imu_ram().value();
    const bool exhausted=near_generation && step>4;
    assert(f.generation==(exhausted?UINT64_MAX:first+step));
    assert(bool(f.obstacles & GenerationExhausted)==exhausted);
    assert(bool(f.obstacles & IncarnationUnavailable)==no_incarnation);
    assert(bool(f.qualified_record)==(!pending && !exhausted && !no_incarnation));
    if(!pending) {
      assert(f.obstacles==(exhausted?unsigned(GenerationExhausted):no_incarnation?unsigned(IncarnationUnavailable):0u));
      assert(f.revision==(step<8?1u:step==8?2u:3u));
    }
    for(auto t:prior) assert(store.check_imu_ticket(t)==TicketCheck::NotCurrent);
    if(step>0) assert(store.check_imu_ticket(initial)==TicketCheck::NotCurrent);
    if(step>4) assert(store.check_imu_ticket(last)==TicketCheck::NotCurrent);
    if(f.qualified_record) {
      const auto t=f.qualified_record->ticket;
      assert(t.incarnation && t.generation==f.generation && store.check_imu_ticket(t)==TicketCheck::Current);
      assert(s::equal(f.qualified_record->record,record(*f.revision)));
      if(step==0) initial=t;
      if(step==4) {assert(t.incarnation==initial.incarnation); last=t;}
    }
  };
  std::vector<unsigned> results;
  auto finish=[&](auto request,unsigned start) {
    assert(request.error==Reject::None && request.value);
    const auto h=*request.value;
    for(unsigned i=0;i<4;++i) {
      probe(start+i,i!=3);
      const auto r=store.poll(h);
      assert(r.handle.value==h.value && r.state==(i==3?CommitState::Verified:CommitState::Pending));
      results.insert(results.end(),{h.value,unsigned(r.state),unsigned(r.cause),r.verified_revision.has_value(),r.verified_revision.value_or(0)});
      for(auto k:{imu,vehicle}) {
        const auto c=store.config_check(k);
        results.insert(results.end(),{unsigned(c.kind),unsigned(c.validity),unsigned(c.cause),c.marker_present,c.revision.has_value(),c.revision.value_or(0)});
      }
      if(i!=3) store.work();
    }
  };
  probe(0,false);
  finish(store.request_invalidation(vehicle),1);
  const auto stale=store.request_commit(imu,a.view());
  assert(stale.error==Reject::Revision && !stale.value);
  auto* mutex=s::S4Locks::of(store)[0];
  Rendezvous gate;
  auto holder=std::async(std::launch::async,[&]{std::lock_guard<std::mutex> hold(*mutex); gate.hold();});
  gate.entered.get_future().wait();
  const auto busy=store.request_commit(imu,b.view());
  assert(busy.error==Reject::Busy && !busy.value);
  if(observe) assert(!store.capture_imu_ram() && store.check_imu_ticket(last)==TicketCheck::Unavailable);
  gate.release.set_value(); holder.get(); store.work(); // worker inactif
  if(observe && !no_incarnation) assert(store.check_imu_ticket(last)==TicketCheck::Current);
  probe(4,false);
  finish(store.request_commit(imu,b.view()),5);
  finish(store.request_commit(imu,record(3).view()),9);
  // Le doute au prochain write reste visible même quand S est déjà fermé.
  const auto h=store.request_commit(imu,record(4).view()).value.value();
  io.fail_at=io.operations+1;
  store.work();
  const auto failed=store.poll(h);
  assert(failed.handle.value==h.value && failed.state==CommitState::Uncertain && !failed.verified_revision);
  const auto refused=store.request_invalidation(vehicle);
  assert(!refused.value && refused.error==Reject::Uncertain);
  results.insert(results.end(),{h.value,unsigned(failed.state),unsigned(failed.cause),unsigned(refused.error)});
  if(observe) {
    const auto f=store.capture_imu_ram().value();
    assert(!f.qualified_record && (f.obstacles & GlobalUncertain));
    assert(bool(f.obstacles & GenerationExhausted)==near_generation);
    assert(bool(f.obstacles & IncarnationUnavailable)==no_incarnation);
    assert(store.check_imu_ticket(last)==TicketCheck::NotCurrent);
  }
  return std::make_tuple(results,io.trace,io.staged,io.durable);
}
void generation_limits() {
  auto run=[](bool near,bool observe) {
    TraceIo io; CarCalibrationStore store(io); Ticket initial{};
    if(near) S6Limits::seed_fresh(store);
    return limits_run(store,io,observe,near,false,initial,{});
  };
  const auto witness=run(false,false);
  assert(run(true,false)==witness && run(true,true)==witness);
}
void incarnation_limits(bool observe) {
  // Deux sites d'appel / deux TU, deux caches égaux, deux stores vivants.
  if(observe) {
    TraceIo io; seed(io,"imu_a",record(1)); CarCalibrationStore owner(io);
    owner.load(context(),context()); const auto t=owner.capture_imu_ram()->qualified_record.value().ticket;
    static Ticket peer{};
    s6_with_store(io,[](CarCalibrationStore& other) {
      other.load(context(),context()); peer=other.capture_imu_ram()->qualified_record.value().ticket;
    });
    assert(peer.generation==t.generation && peer.incarnation==t.incarnation+1);
    assert(owner.check_imu_ticket(peer)==TicketCheck::NotCurrent && owner.check_imu_ticket(t)==TicketCheck::Current);
  }
  TraceIo nominal; CarCalibrationStore normal(nominal); Ticket ignored{};
  const auto witness=limits_run(normal,nominal,false,false,false,ignored,{});
  s6_approach_incarnation_limit();
  std::optional<CarCalibrationStore> store; std::vector<Ticket> prior;
  for(unsigned i=0;i<4;++i) {
    TraceIo io; store.emplace(io); Ticket initial{};
    assert(limits_run(*store,io,observe,false,i>=2,initial,prior)==witness);
    if(observe && i<2) {
      assert(initial.incarnation==UINT64_MAX-1+i && initial.generation==1);
      prior.push_back(initial);
    }
    store.reset(); // même emplacement ; aucun ticket importé d'un autre processus
  }
}
int main(int argc,char** argv){
  if(argc==3){assert(std::string(argv[1])=="6"); const std::string mode=argv[2];
    assert(mode=="observed" || mode=="silent"); incarnation_limits(mode=="observed"); return 0;}
  assert(argc==2);void(*tests[])()={s1,s2,s3,s4,s5,s6};auto n=argv[1][0]-'1';assert(n>=0 && n<6);tests[n]();
  if(n==5) generation_limits();
  if(n==4)for(bool fault:{false,true}) assert(scenario(false,fault)==scenario(true,fault));}
