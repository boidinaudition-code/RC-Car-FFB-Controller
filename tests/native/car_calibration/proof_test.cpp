// Preuves PC synthétiques : aucune qualification NVS ou matérielle.
#include "car_calibration_store.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <iostream>
using namespace rc::contracts;
using namespace rc::car;
namespace s = rc::settings;
constexpr auto kind=CalibrationKind::Imu;
CalibrationContext context() {
  CalibrationContext c{}; c.identity_attested=true;
  c.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1}; return c;
}
s::Blob record(std::uint32_t rev) {
  ImuCalibrationV1 p{}; p.transform=*context().attested_transform;
  s::Blob b{}; auto r=s::CalibrationV1{}.encode_calibration({kind,rev,p},context(),{b.bytes.data(),b.bytes.size()});
  assert(r.value); b.size=*r.value; return b;
}
void finish(CarCalibrationStore& store,CommitHandle h) {
  for(int n=0;n<6 && store.poll(h).state==CommitState::Pending;++n) store.work();
  assert(store.poll(h).state==CommitState::Verified);
}
void seed(s::test::MemoryNvs& io,const char* key,const s::Blob& b) {
  io.durable[key]={b.bytes.begin(),b.bytes.begin()+b.size};
}
void refused(CarCalibrationStore& store,s::test::MemoryNvs& io,CommitHandle old) {
  const auto before=io.operations;
  for(auto k:{kind,CalibrationKind::Vehicle}) {
    auto h=store.request_commit(k,record(3).view());
    assert(!h.value && h.error==Reject::Uncertain);
    h=store.request_invalidation(k);
    assert(!h.value && h.error==Reject::Uncertain);
  }
  store.work();
  assert(io.operations==before);
  assert(store.poll(old).state==CommitState::Uncertain);
  assert(!store.poll(old).verified_revision);
}
int main() {
  // Baseline persistée : même après clôture, l'ancien record n'est plus éligible.
  s::test::MemoryNvs initial; CarCalibrationStore store(initial); store.load(context(),context());
  auto h=store.request_commit(kind,record(1).view()); assert(h.value); finish(store,*h.value);
  h=store.request_invalidation(kind); assert(h.value); finish(store,*h.value);
  const auto image=initial.durable;
  for(int phase=0;phase<6;++phase) {
    s::test::MemoryNvs io; io.durable=image;
    CarCalibrationStore live(io); live.load(context(),context());
    auto request=live.request_commit(kind,record(2).view()); assert(request.value);
    const auto before=io.operations;
    io.fail_at=before+phase+1; io.persist_on_failure=true;
    for(int n=0;n<=phase;++n) {
      assert(live.poll(*request.value).state==CommitState::Pending);
      live.work();
      assert(io.operations==before+n+1); // une frontière par work, pas de succès précoce
    }
    assert(live.poll(*request.value).state==CommitState::Uncertain);
    refused(live,io,*request.value);
    io.power_loss(); CarCalibrationStore boot(io); boot.load(context(),context());
    auto c=boot.config_check(kind);
    assert(c.validity!=RecordValidity::Valid || c.revision==2);
    if(phase==4 || phase==5) assert(c.validity==RecordValidity::Valid && c.revision==2);
    // Après load avec baseline, aucun ancien slot n'est actif : ne pas
    // supposer que le remplacement a choisi B plutôt que A.
    for(const char* key:{"imu_a","imu_b"}) {
      auto found=io.durable.find(key); if(found==io.durable.end()) continue;
      auto decoded=s::CalibrationV1{}.decode_calibration({found->second.data(),found->second.size()},kind,context());
      if(decoded.value && decoded.value->revision==2) found->second[79]^=1;
    }
    CarCalibrationStore corrupt(io); corrupt.load(context(),context());
    assert(corrupt.config_check(kind).validity!=RecordValidity::Valid);
    // La réattestation par un autre propriétaire ne débloque pas l'ancien.
    refused(live,io,*request.value);
  }
  // Chemin vert : Verified seulement à la sixième frontière, marqueur relu.
  s::test::MemoryNvs io; io.durable=image; CarCalibrationStore replacement(io); replacement.load(context(),context());
  assert(!replacement.request_commit(kind,record(1).view()).value);
  h=replacement.request_commit(kind,record(2).view()); assert(h.value);
  for(int n=0;n<6;++n) {
    assert(replacement.poll(*h.value).state==CommitState::Pending);
    replacement.work();
  }
  assert(replacement.poll(*h.value).state==CommitState::Verified);
  assert(replacement.poll(*h.value).verified_revision==2);
  assert(!replacement.config_check(kind).marker_present);
  // Des records CRC valides anciens ne sont pas un remplacement.
  seed(io,"imu_a",record(1)); seed(io,"imu_b",record(1));
  CarCalibrationStore stale(io); stale.load(context(),context());
  assert(stale.config_check(kind).validity!=RecordValidity::Valid);
  assert(!stale.request_commit(kind,record(1).view()).value);
  // Sélection A/B ambiguë : pas de nouvelle écriture pour résoudre silencieusement.
  for(bool half_wrap:{false,true}) {
    s::test::MemoryNvs ambiguous; auto b=record(half_wrap?0x80000001u:1u);
    if(!half_wrap) {b.bytes[53]^=1; s::put(b.bytes.data()+78,s::crc16({b.bytes.data(),78}),2);}
    seed(ambiguous,"imu_a",record(1)); seed(ambiguous,"imu_b",b);
    CarCalibrationStore owner(ambiguous); owner.load(context(),context());
    assert(owner.config_check(kind).validity==RecordValidity::Ambiguous);
    const auto before=ambiguous.operations;
    auto r=owner.request_commit(kind,record(2).view());
    assert(!r.value && r.error==Reject::Uncertain && ambiguous.operations==before);
  }
  // L'allowlist native ne crée ni NVS ni absence attestée de record.
  for(const char* key:{"vehicle_a","vehicle_b","vehicle_invalid","imu_a","imu_b","imu_invalid"})
    assert(CarBlobIo::allowed_key(key));
  assert(!CarBlobIo::allowed_key(nullptr) && !CarBlobIo::allowed_key("ordinary_v2_a"));
  CarBlobIo backend; assert(!backend.open() && !backend.commit());
  CarCalibrationStore unavailable(backend); unavailable.load(context(),context());
  for(auto k:{kind,CalibrationKind::Vehicle})
    assert(unavailable.config_check(k).validity==RecordValidity::Uncertain);
  std::cout<<"PASS: six I/O failure boundaries; cross-kind refusal; durable baseline; no early Verified; A/B ambiguity; unavailable backend\n";
}
