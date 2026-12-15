#include "settings/storage.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <iostream>
using namespace rc::settings;
int main(int argc,char** argv) {
  assert(argc==3); auto kind=static_cast<CalibrationKind>(std::stoi(argv[1]));
  std::string hex=argv[2]; Blob original{};
  for(std::size_t i=0;i<hex.size();i+=2) original.bytes[original.size++]=std::stoul(hex.substr(i,2),nullptr,16);
  CalibrationContext context{}; context.identity_attested=true; context.confirmed_range_deg=360;
  for(unsigned i=0;i<32;++i) context.current_identity.bytes[i]=i;
  context.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1};
  auto next=original; put(next.bytes.data()+4,2,4); put(next.bytes.data()+next.size-2,crc16({next.bytes.data(),next.size-2}),2);
  test::MemoryNvs base; base.durable[calibration_key(kind,false)]={original.bytes.begin(),original.bytes.begin()+original.size};
  for(bool early:{false,true}) for(int boundary=0;boundary<=3;++boundary) {
    auto io=base; io.persist_on_write=early; CalibrationJournal store(io,kind); store.load(context);
    assert(store.config_check(kind).validity==RecordValidity::Valid);
    auto h=store.request_commit(kind,next.view()); assert(h.value);
    for(int step=0;step<boundary;++step) store.work();
    io.power_loss(); CalibrationJournal reboot(io,kind); reboot.load(context);
    assert(reboot.config_check(kind).validity==RecordValidity::Valid);
    assert(reboot.config_check(kind).revision==(boundary>=(early?1:2)?2u:1u));
  }
  // Incertitude write/commit/relecture, y compris commit atteint sans ACK.
  for(bool early:{false,true}) for(int fail=1;fail<=3;++fail) for(bool persisted:{false,true}) {
    auto io=base; io.persist_on_write=early; CalibrationJournal store(io,kind); store.load(context);
    auto h=store.request_commit(kind,next.view()); assert(h.value);
    io.fail_at=io.operations+fail; io.persist_on_failure=persisted;
    for(int step=0;step<3;++step) store.work();
    assert(store.poll(*h.value).state==CommitState::Uncertain);
    assert(store.config_check(kind).validity==RecordValidity::Uncertain);
    io.power_loss(); CalibrationJournal reboot(io,kind); reboot.load(context);
    assert(reboot.config_check(kind).validity==RecordValidity::Valid);
    assert(reboot.config_check(kind).revision==((fail==3 || (fail==2 && (persisted || early)) || (fail==1 && early && persisted))?2u:1u));
  }
  // Invalidation durable, nouveau record puis suppression relue : coupure à chacune des 9 frontières.
  for(bool early:{false,true}) for(int boundary=0;boundary<=9;++boundary) {
    auto io=base; io.persist_on_write=early; CalibrationJournal store(io,kind); store.load(context);
    auto invalid=store.request_invalidation(); assert(invalid.value);
    for(int step=0;step<boundary && step<3;++step) store.work();
    if(boundary>=3) {
      assert(store.invalidation_verified()); auto h=store.request_commit(kind,next.view()); assert(h.value);
      for(int step=3;step<boundary && step<6;++step) store.work();
    }
    if(boundary>=6) {
      auto clear=store.request_clear_invalidation(); assert(clear.value);
      for(int step=6;step<boundary;++step) store.work();
    }
    io.power_loss(); CalibrationJournal reboot(io,kind); reboot.load(context);
    // Pas de changement matériel avant boundary3 (invalidation relue).
    const bool blocked=boundary>=(early?1:2) && boundary<(early?7:8);
    assert((reboot.config_check(kind).validity!=RecordValidity::Valid)==blocked);
  }
  // Identité/plage/montage inconnus : jamais un record valide par repli.
  auto bad_context=context; bad_context.current_identity.bytes[0]^=1;
  auto io=base; CalibrationJournal mismatch(io,kind); mismatch.load(bad_context);
  assert(mismatch.config_check(kind).validity!=RecordValidity::Valid);
  // Ambiguïté égale et antipodale ; wrap modulo accepté.
  for(auto revision:{1u,0x80000001u,0u}) {
    auto b=original; put(b.bytes.data()+4,revision,4);
    if(revision==1) b.bytes[12]^=1; // identity differs -> use same identity but payload divergence below
    if(revision==1) {
      b=original;
      if(kind==CalibrationKind::Wheel) b.bytes[59]=3;
      if(kind==CalibrationKind::Pedals) b.bytes[60]=4;
      if(kind==CalibrationKind::Vehicle) b.bytes[57]=19;
      if(kind==CalibrationKind::Imu) b.bytes[53]^=1;
      if(kind==CalibrationKind::FfbCap) put(b.bytes.data()+44,45,2);
    }
    put(b.bytes.data()+b.size-2,crc16({b.bytes.data(),b.size-2}),2);
    auto ambiguous=base; ambiguous.durable[calibration_key(kind,true)]={b.bytes.begin(),b.bytes.begin()+b.size};
    CalibrationJournal store(ambiguous,kind); store.load(context);
    assert(store.config_check(kind).validity==(revision==0?RecordValidity::Valid:RecordValidity::Ambiguous));
  }
  std::cout << "kind " << unsigned(kind) << ": cuts/errors/invalidation/identity/revisions PASS\n";
}
