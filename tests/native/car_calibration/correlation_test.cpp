#include "car_calibration_store.hpp"
#include "imu/imu.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <future>

namespace {
using namespace rc::contracts;
using namespace rc::car;
using rc::imu::Pipeline;
namespace s=rc::settings;
constexpr auto imu=CalibrationKind::Imu;
using Capture=std::optional<RamFacts>;
using Witness=std::optional<Pipeline::InstalledV1>;

std::optional<CalibrationRecord> decode(const Capture& f) {
  if(!f || f->kind!=imu || !f->qualified_record || !f->revision || f->obstacles) return {};
  const auto& b=f->qualified_record->record;
  if(b.size!=80) return {};
  auto r=s::CalibrationV1{}.decode_calibration(b.view(),imu,f->effective).value;
  if(!r || r->revision!=*f->revision) return {};
  return r;
}

bool same(const CalibrationRecord& r,const CalibrationContext& c,const Pipeline::InstalledV1& w) {
  const auto* p=std::get_if<ImuCalibrationV1>(&r.payload);
  return r.kind==w.kind && p && r.revision==w.revision &&
    p->hardware.bytes==w.payload.hardware.bytes && p->transform==w.payload.transform &&
    p->accel_bias_um_s2==w.payload.accel_bias_um_s2 && p->gyro_bias_urad_s==w.payload.gyro_bias_urad_s &&
    c.identity_attested && w.context.identity_attested && c.current_identity.bytes==w.context.current_identity.bytes &&
    c.attested_transform && c.attested_transform==w.context.attested_transform &&
    !c.invalidation_marker && !w.context.invalidation_marker;
}

// Assertion locale uniquement. Le tour appartient au test, sans événement intercalé.
bool matches(const CarCalibrationStore& store,const Capture& f,const Pipeline* turn,const Witness& w) {
  const auto r=decode(f);
  return r && w && same(*r,f->effective,*w) &&
    store.check_imu_ticket(f->qualified_record->ticket)==TicketCheck::Current &&
    Pipeline::check(turn,w->ticket)==Pipeline::Check::Current;
}

void discriminants(const CalibrationRecord& r,const CalibrationContext& c,const Pipeline::InstalledV1& w) {
  auto rejects=[&](auto change){auto x=w; change(x); assert(!same(r,c,x));};
  rejects([](auto& x){++x.revision;});
  for(unsigned i=0;i<32;++i) rejects([i](auto& x){++x.payload.hardware.bytes[i];});
  for(unsigned i=0;i<9;++i) rejects([i](auto& x){++x.payload.transform[i];});
  for(unsigned i=0;i<3;++i) {
    rejects([i](auto& x){++x.payload.accel_bias_um_s2[i];});
    rejects([i](auto& x){++x.payload.gyro_bias_urad_s[i];});
  }
  rejects([](auto& x){x.context.identity_attested=false;});
  rejects([](auto& x){++x.context.current_identity.bytes.back();});
  rejects([](auto& x){x.context.attested_transform.reset();});
  rejects([](auto& x){x.context.attested_transform=rc::imu::kIdentity;});
  rejects([](auto& x){x.context.invalidation_marker=true;});
  auto other=r; other.kind=CalibrationKind::Vehicle; assert(!same(other,c,w));
  other=r; other.payload=VehicleCalibrationV1{}; assert(!same(other,c,w));
}

// Même trace brute pour A et B. Le montage donne (-y,x,z). À plat,
// les deux profils laissent la verticale inchangée ; en mouvement, lacet pur.
void numeric(Pipeline& p,const ImuCalibrationV1& expected,unsigned offset) {
  using namespace rc::imu;
  Vec raw_f{1.7,-2.3,10.6}, raw_w{0.003,-0.002,0.64};
  for(unsigned i=0;i<=900;++i) {
    const bool flat=i<=600;
    RawSample sample{flat?Vec{0.12,-0.09,kGravity}:raw_f,flat?Vec{0.003,-0.002,0}:raw_w,
                     (i+offset)*5000ull,i+offset,true,true,true};
    if(flat) assert(p.initialize_flat(sample)==(i==600));
    else assert(p.process(sample)==(i>=640));
  }
  const auto out=p.reading((offset+900)*5000ull).sample;
  assert(out.valid);
  for(unsigned i=0;i<3;++i) {
    raw_f[i]-=expected.accel_bias_um_s2[i]*1e-6;
    raw_w[i]-=expected.gyro_bias_urad_s[i]*1e-6;
  }
  const double want[]{-raw_f[1],raw_f[0],raw_f[2]-kGravity,-raw_w[1],raw_w[0],raw_w[2]};
  const double got[]{out.ax_m_s2,out.ay_m_s2,out.az_m_s2,out.gx_rad_s,out.gy_rad_s,out.gz_rad_s};
  for(unsigned i=0;i<6;++i) assert(std::abs(got[i]-want[i])<1e-5);
  std::printf("%s: a=(%.6f %.6f %.6f) gyro=(%.6f %.6f %.6f)\n",offset?"B":"A",got[0],got[1],got[2],got[3],got[4],got[5]);
}

struct GatedNvs:s::test::MemoryNvs {
  std::promise<void> entered,resume;
  bool write(const char* key,Bytes data) override {
    entered.set_value(); resume.get_future().wait(); return MemoryNvs::write(key,data);
  }
};
void paired(bool withdraw_store) {
  GatedNvs io; CarCalibrationStore store(io); Pipeline p;
  CalibrationContext ctx{}; ctx.identity_attested=true;
  ctx.attested_transform=rc::imu::Transform{0,-1,0,1,0,0,0,0,1};
  for(unsigned i=0;i<32;++i) ctx.current_identity.bytes[i]=31-i;
  ImuCalibrationV1 a{ctx.current_identity,*ctx.attested_transform,{120000,-90000,70000},{3000,-2000,1100}};
  auto b=a; b.accel_bias_um_s2[2]=-50000; b.gyro_bias_urad_s[2]=-6700;
  assert(p.install({imu,0,a},ctx)); const auto first=p.installed().value();
  s::Blob blob; blob.size=s::CalibrationV1{}.encode_calibration({imu,0,b},ctx,{blob.bytes.data(),80}).value.value();
  io.durable["imu_b"]={blob.bytes.begin(),blob.bytes.begin()+blob.size};
  store.load({},ctx);
  const auto f=store.capture_imu_ram(); const auto r=decode(f).value();
  const auto ticket=f->qualified_record.value().ticket;
  assert(f->origin==ReadOrigin::InitialLoad && f->slot==Slot::B && f->revision==0);
  assert(store.check_imu_ticket(ticket)==TicketCheck::Current && Pipeline::check(&p,first.ticket)==Pipeline::Check::Current);
  assert(!matches(store,f,&p,first)); numeric(p,a,0);
  assert(p.install(r,f->effective)); const auto w=p.installed().value();
  assert(Pipeline::check(&p,first.ticket)==Pipeline::Check::Withdrawn);
  numeric(p,b,1000); assert(matches(store,f,&p,w)); discriminants(r,f->effective,w);
  assert(!matches(store,{},&p,w) && !matches(store,f,&p,{}) && !matches(store,f,nullptr,w));
  auto bad=f; bad->qualified_record->record.bytes[79]^=1; assert(!matches(store,bad,&p,w));
  bad=f; bad->revision.reset(); assert(!matches(store,bad,&p,w));
  if(withdraw_store) {
    auto job=store.request_invalidation(CalibrationKind::Vehicle).value.value();
    assert(store.check_imu_ticket(ticket)==TicketCheck::NotCurrent && p.current(w.ticket));
    assert(!matches(store,f,&p,w));
    io.fail_at=io.operations+1;
    auto worker=std::async(std::launch::async,[&]{store.work();}); io.entered.get_future().wait();
    assert(!store.capture_imu_ram() && store.check_imu_ticket(ticket)==TicketCheck::Unavailable);
    assert(!matches(store,f,&p,w)); io.resume.set_value(); worker.get();
    assert(store.poll(job).state==CommitState::Uncertain);
    const auto doubt=store.capture_imu_ram(); assert(doubt && (doubt->obstacles & GlobalUncertain));
    assert(!matches(store,doubt,&p,w) && !matches(store,f,&p,w));
  } else {
    assert(p.install(r,f->effective) && store.check_imu_ticket(ticket)==TicketCheck::Current);
    assert(Pipeline::check(&p,w.ticket)==Pipeline::Check::Withdrawn && !matches(store,f,&p,w));
    const auto fresh=p.installed(); assert(matches(store,f,&p,fresh));
    p.context_lost(); assert(!matches(store,f,&p,fresh) && !matches(store,f,&p,p.installed()));
  }
}
}
int main() { paired(true); paired(false); }
