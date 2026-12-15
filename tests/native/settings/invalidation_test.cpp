#include "settings/storage.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <iostream>
using namespace rc::settings;

struct Scenario {
  test::MemoryNvs io;
  CalibrationKind kind;
  CalibrationContext context{};
  explicit Scenario(CalibrationKind k):kind(k) {
    context.identity_attested=true; context.confirmed_range_deg=270;
    context.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1};
  }
  Blob record(std::uint32_t revision) const {
    WheelCalibrationV1 wheel{};
    wheel.range_deg=270; wheel.raw_min=0; wheel.center=500; wheel.raw_max=1000; wheel.deadzone_pct=2;
    CalibrationRecord r{kind,revision,wheel};
    if(kind==CalibrationKind::Imu) {
      ImuCalibrationV1 imu{}; imu.transform=*context.attested_transform; r.payload=imu;
    }
    Blob b{};
    auto n=CalibrationV1{}.encode_calibration(r,context,{b.bytes.data(),b.bytes.size()});
    assert(n.value); b.size=*n.value; return b;
  }
  ConfigCheck boot() {
    CalibrationJournal store(io,kind); store.load(context); return store.config_check(kind);
  }
  void finish(CalibrationJournal& store,Result<CommitHandle> h) {
    assert(h.value); for(int i=0;i<3;++i) store.work();
    assert(store.poll(*h.value).state==CommitState::Verified);
  }
  void save(CalibrationJournal& store,std::uint32_t revision) {
    auto b=record(revision); finish(store,store.request_commit(kind,b.view()));
  }
};

int main() {
  for(auto kind:{CalibrationKind::Wheel,CalibrationKind::Imu}) {
    // Ordinary compatible rollback remains possible without any invalidation.
    {
      Scenario s(kind); CalibrationJournal store(s.io,kind); store.load(s.context);
      s.save(store,1); s.save(store,2);
      s.io.durable.at(calibration_key(kind,true)).back()^=1;
      assert(s.boot().validity==RecordValidity::Valid && s.boot().revision==1);
    }
    // Fresh boot at every observation; both persistence models and each Clear
    // boundary, including failed I/O with or without a durable side effect.
    for(bool early:{false,true}) for(int boundary=0;boundary<=3;++boundary)
    for(int failure=0;failure<=3;++failure) for(bool persisted:{false,true}) {
      Scenario s(kind); s.io.persist_on_write=early;
      CalibrationJournal store(s.io,kind); store.load(s.context);
      s.save(store,1);
      s.finish(store,store.request_invalidation());
      assert(store.invalidation_verified());
      assert(s.boot().validity!=RecordValidity::Valid);
      {
        CalibrationJournal reboot(s.io,kind); reboot.load(s.context);
        assert(!reboot.request_clear_invalidation().value);
        s.save(store,2); // B/r2 ; A/r1 reste physiquement présent.
        reboot.load(s.context);
        assert(s.boot().validity!=RecordValidity::Valid);
        auto h=reboot.request_clear_invalidation(); assert(h.value);
        if(failure) s.io.fail_at=s.io.operations+failure;
        s.io.persist_on_failure=persisted;
        for(int i=0;i<boundary;++i) reboot.work();
        if(failure && failure<=boundary) assert(reboot.poll(*h.value).state==CommitState::Uncertain);
      }
      s.io.power_loss();
      const auto before=s.boot();
      const bool clear_durable=early
        ? boundary>=1 && (failure!=1 || persisted)
        : boundary>=2 && failure!=1 && (failure!=2 || persisted);
      assert((before.validity==RecordValidity::Valid)==clear_durable);
      if(before.validity==RecordValidity::Valid) assert(before.revision==2);
      s.io.durable.at(calibration_key(kind,true)).back()^=1;
      assert(s.boot().validity!=RecordValidity::Valid);
    }
    // Rollback above the durable boundary remains valid. A second invalidation
    // after losing all eligible slots must not discard that boundary.
    {
      Scenario s(kind); CalibrationJournal store(s.io,kind); store.load(s.context);
      s.save(store,1); s.finish(store,store.request_invalidation());
      s.save(store,2); s.finish(store,store.request_clear_invalidation());
      s.save(store,3);
      s.io.durable.at(calibration_key(kind,false)).back()^=1;
      assert(s.boot().validity==RecordValidity::Valid && s.boot().revision==2);
      s.io.durable.at(calibration_key(kind,true)).back()^=1;
      CalibrationJournal reboot(s.io,kind); reboot.load(s.context);
      s.finish(reboot,reboot.request_invalidation());
      auto old=s.record(1);
      assert(!reboot.request_commit(kind,old.view()).value);
      CalibrationJournal again(s.io,kind); again.load(s.context);
      assert(!again.request_commit(kind,old.view()).value);
      s.save(again,4); s.finish(again,again.request_clear_invalidation());
      assert(s.boot().validity==RecordValidity::Valid && s.boot().revision==4);
    }
    // Wrap is modulo, including a replacement revision zero.
    {
      Scenario s(kind); CalibrationJournal store(s.io,kind); store.load(s.context);
      s.save(store,0xffffffffu); s.finish(store,store.request_invalidation());
      s.save(store,0); s.finish(store,store.request_clear_invalidation());
      assert(s.boot().validity==RecordValidity::Valid && s.boot().revision==0);
      s.io.durable.at(calibration_key(kind,true)).back()^=1;
      assert(s.boot().validity!=RecordValidity::Valid);
    }
  }
  std::cout << "kind1/kind4: rollback witness, Clear cuts/errors, corruption and wrap PASS\n";
}
