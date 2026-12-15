#include "settings/storage.hpp"
#include "memory_nvs.hpp"
#include <cassert>
#include <iostream>
using namespace rc::settings;
namespace {
constexpr auto kind=CalibrationKind::Imu;
CalibrationContext context() {
  CalibrationContext c{}; c.identity_attested=true;
  c.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1};
  return c;
}
Blob record(std::uint32_t revision=1) {
  const auto c=context(); ImuCalibrationV1 imu{}; imu.transform=*c.attested_transform;
  Blob b{}; auto n=CalibrationV1{}.encode_calibration({kind,revision,imu},c,{b.bytes.data(),b.bytes.size()});
  assert(n.value); b.size=*n.value; return b;
}
void put_record(test::MemoryNvs& io,bool slot_b,const Blob& b) {
  io.durable[calibration_key(kind,slot_b)]={b.bytes.begin(),b.bytes.begin()+b.size};
}
void rejected(CalibrationContext c,Reject cause) {
  test::MemoryNvs io; const auto b=record(); put_record(io,false,b);
  CalibrationJournal j(io,kind); j.load(c);
  assert(j.config_check(kind).validity==RecordValidity::Invalid);
  assert(j.config_check(kind).cause==cause);
  const auto before=io.operations;
  auto request=j.request_commit(kind,record(2).view());
  assert(!request.value && request.error==cause && before==io.operations);
}
struct ReadbackIo : test::MemoryNvs {
  bool wrong{}, corrupt{};
  IoRead read(const char* key,MutableBytes out) override {
    auto r=MemoryNvs::read(key,out);
    if(r.status==IoStatus::Ok && r.size==80) {
      if(wrong) {out.data[53]^=1; put(out.data+78,crc16({out.data,78}),2);}
      if(corrupt) out.data[79]^=1;
    }
    return r;
  }
};
}
int main() {
  // Availability of a port or a revision is not identity/mounting evidence.
  auto c=context(); c.identity_attested=false; rejected(c,Reject::Identity);
  c=context(); c.current_identity.bytes[0]=1; rejected(c,Reject::Identity);
  c=context(); c.attested_transform.reset(); rejected(c,Reject::Identity);
  c=context(); c.attested_transform=std::array<std::int8_t,9>{0,-1,0,1,0,0,0,0,1}; rejected(c,Reject::Identity);
  {
    test::MemoryNvs io; CalibrationJournal j(io,kind); j.load(context());
    assert(j.config_check(kind).validity==RecordValidity::Absent);
    assert(j.config_check(CalibrationKind::Vehicle).cause==Reject::Type);
    assert(!j.request_clear_invalidation().value);
    const auto b=record(); const int before=io.operations;
    assert(j.request_commit(CalibrationKind::Vehicle,b.view()).error==Reject::Type);
    const auto h=j.request_commit(kind,b.view()); assert(h.value);
    assert(io.operations==before); // request/poll/status never call BlobIo.
    assert(j.poll({0}).cause==Reject::Sequence);
    for(int phase=0;phase<3;++phase) {
      assert(j.poll(*h.value).state==CommitState::Pending);
      assert(j.request_invalidation().error==Reject::Busy);
      assert(j.config_check(kind).validity!=RecordValidity::Valid);
      assert(io.operations==before+phase);
      j.work();
    }
    assert(j.poll(*h.value).state==CommitState::Verified);
    assert(j.poll(*h.value).verified_revision==1);
    assert(j.config_check(kind).validity==RecordValidity::Valid);
  }
  // Even a valid CRC and revision do not prove the pending bytes were read back.
  for(bool wrong:{false,true}) {
    ReadbackIo io; CalibrationJournal j(io,kind); j.load(context());
    auto h=j.request_commit(kind,record().view()); assert(h.value);
    j.work(); j.work(); io.wrong=wrong; io.corrupt=!wrong; j.work();
    assert(j.poll(*h.value).state==CommitState::Uncertain);
    assert(j.config_check(kind).validity==RecordValidity::Uncertain);
    assert(!j.request_commit(kind,record(2).view()).value);
  }
  // No valid fallback when both slots are corrupt, ambiguous or unreadable.
  for(int mode=0;mode<5;++mode) {
    test::MemoryNvs io; auto a=record(); auto b=record(mode==2?0x80000001u:1u);
    if(mode==0) {a.bytes[79]^=1; b.bytes[79]^=1;}
    if(mode==1) {b.bytes[53]^=1; put(b.bytes.data()+78,crc16({b.bytes.data(),78}),2);}
    put_record(io,false,a); put_record(io,true,b);
    // CalibrationJournal reads marker first, then slots A and B.
    if(mode==3) io.fail_at=2;
    if(mode==4) io.fail_at=3;
    CalibrationJournal j(io,kind); j.load(context());
    const auto expected=mode==0?RecordValidity::Invalid:(mode<3?RecordValidity::Ambiguous:RecordValidity::Uncertain);
    assert(j.config_check(kind).validity==expected);
    assert(!j.request_clear_invalidation().value);
    if(mode!=0) assert(!j.request_commit(kind,record(2).view()).value);
  }
  // Unknown marker bytes or read error are a lock, never an absent marker.
  for(bool read_error:{false,true}) {
    test::MemoryNvs io; put_record(io,false,record());
    if(read_error) io.fail_at=1;
    else io.durable[invalidation_key(kind)]={0,1,2};
    CalibrationJournal j(io,kind); j.load(context());
    const auto s=j.config_check(kind);
    assert(s.marker_present && s.validity==RecordValidity::Uncertain);
    assert(!j.request_clear_invalidation().value && !j.request_invalidation().value);
  }
  // Invalidated baseline is durable evidence, not just a revision in RAM.
  {
    test::MemoryNvs io; put_record(io,false,record());
    CalibrationJournal j(io,kind); j.load(context());
    auto h=j.request_invalidation(); assert(h.value);
    for(int i=0;i<3;++i) j.work();
    assert(j.invalidation_verified());
    assert(!j.request_clear_invalidation().value);
    assert(!j.request_commit(kind,record().view()).value);
    CalibrationJournal reboot(io,kind); reboot.load(context());
    assert(reboot.config_check(kind).validity!=RecordValidity::Valid);
    assert(!reboot.request_clear_invalidation().value);
  }
  std::cout << "IMU proof refusal, no early success, exact readback, corruption/ambiguity/I/O and marker locks PASS\n";
}
