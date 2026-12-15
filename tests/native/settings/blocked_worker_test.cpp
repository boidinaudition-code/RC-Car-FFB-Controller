#include "settings/storage.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <condition_variable>
#include <thread>
using namespace rc::settings;
// Le worker reste réellement suspendu dans BlobIo. Aucun sleep ni simulation de
// busy : les appels main ci-dessous doivent terminer avant sa libération.
struct BlockingIo final : BlobIo {
  test::MemoryNvs memory;
  std::mutex mutex; std::condition_variable cv;
  int boundary{-1}; bool entered{}, released{};
  void gate(int operation) {
    std::unique_lock<std::mutex> lock(mutex);
    if(boundary!=operation) return;
    entered=true; cv.notify_all(); cv.wait(lock,[&]{return released;});
  }
  void wait() {std::unique_lock<std::mutex> lock(mutex); cv.wait(lock,[&]{return entered;});}
  void release() {std::lock_guard<std::mutex> lock(mutex); released=true; cv.notify_all();}
  IoRead read(const char* key,MutableBytes b) override {gate(2); return memory.read(key,b);}
  bool write(const char* key,Bytes b) override {gate(0); return memory.write(key,b);}
  bool commit() override {gate(1); return memory.commit();}
};
int main() {
  for(int boundary=0;boundary<3;++boundary) {
    BlockingIo io; OrdinaryJournal store(io); store.load();
    OrdinaryV2 codec; std::array<std::uint8_t,34> b{};
    auto encoded=codec.encode({1,defaults()},{b.data(),b.size()}); assert(encoded.value);
    const auto h=store.request_commit({b.data(),*encoded.value}); assert(h.value);
    for(int i=0;i<boundary;++i) store.work();
    io.boundary=boundary; std::thread worker([&]{store.work();}); io.wait();
    for(int i=0;i<100;++i) {
      assert(store.poll(*h.value).state==CommitState::Pending);
      assert(store.request_commit({b.data(),*encoded.value}).error==Reject::Busy);
      assert(!store.read_verified().value);
    }
    io.release(); worker.join(); io.boundary=-1;
    for(int i=boundary+1;i<3;++i) store.work();
    assert(store.poll(*h.value).state==CommitState::Verified);
    assert(store.read_verified().value);
  }
  for(int boundary=0;boundary<3;++boundary) {
    BlockingIo io; DurableFlag flag(io,"ffb_session"); flag.load();
    const auto h=flag.request(true); assert(h.value);
    for(int i=0;i<boundary;++i) flag.work();
    io.boundary=boundary; std::thread worker([&]{flag.work();}); io.wait();
    for(int i=0;i<100;++i) {
      assert(flag.poll(*h.value).state==CommitState::Pending);
      assert(flag.request(false).error==Reject::Busy);
      assert(!flag.status().verified && flag.status().present);
      assert(!flag.cancel_before_write(*h.value)); // write pris : ne jamais promettre annulation.
    }
    io.release(); worker.join(); io.boundary=-1;
    for(int i=boundary+1;i<3;++i) flag.work();
    assert(flag.poll(*h.value).state==CommitState::Verified);
  }
  for(int boundary=0;boundary<3;++boundary) {
    BlockingIo io; CalibrationContext c{}; c.identity_attested=true; c.confirmed_range_deg=270;
    CalibrationJournal store(io,CalibrationKind::Wheel); store.load(c);
    CalibrationV1 codec; std::array<std::uint8_t,80> b{};
    auto encoded=codec.encode_calibration({CalibrationKind::Wheel,1,WheelCalibrationV1{{},270,0,500,1000,false,2}},c,{b.data(),b.size()}); assert(encoded.value);
    const auto h=store.request_commit(CalibrationKind::Wheel,{b.data(),*encoded.value}); assert(h.value);
    for(int i=0;i<boundary;++i) store.work();
    io.boundary=boundary; std::thread worker([&]{store.work();}); io.wait();
    for(int i=0;i<100;++i) {
      assert(store.poll(*h.value).state==CommitState::Pending);
      assert(store.request_invalidation().error==Reject::Busy);
      assert(store.request_commit(CalibrationKind::Wheel,{b.data(),*encoded.value}).error==Reject::Busy);
      assert(store.config_check(CalibrationKind::Wheel).validity!=RecordValidity::Valid);
    }
    io.release(); worker.join(); io.boundary=-1;
    for(int i=boundary+1;i<3;++i) store.work();
    assert(store.poll(*h.value).state==CommitState::Verified);
    assert(store.config_check(CalibrationKind::Wheel).validity==RecordValidity::Valid);
  }
}
