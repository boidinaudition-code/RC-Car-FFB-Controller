#pragma once
#include "proto_imu_session.hpp"
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

namespace {
using namespace rc;
using namespace car;
using namespace contracts;
#define CHECK(test) do { if(!(test)) {std::cerr << __FILE__ << ":" << __LINE__ << " " #test "\n"; std::abort();} } while(false)

struct MockFlash final : settings::BlobIo {
  std::map<std::string,settings::Blob> slots;
  bool bad_readback{};
  unsigned commits{};
  settings::IoRead read(const char* key,MutableBytes b) override {
    CHECK(CarBlobIo::allowed_key(key));
    if(!slots.count(key)) return {settings::IoStatus::Absent,0};
    const auto& blob=slots.at(key);
    CHECK(blob.size<=b.size);
    std::copy_n(blob.bytes.data(),blob.size,b.data);
    if(bad_readback) b.data[0]^=1;
    return {settings::IoStatus::Ok,blob.size};
  }
  bool write(const char* key,Bytes b) override {
    CHECK(std::string(key)=="imu_a" || std::string(key)=="imu_b" || std::string(key)=="imu_invalid");
    auto& blob=slots[key];
    CHECK(b.size<=80);
    blob.size=b.size;
    std::copy_n(b.data,b.size,blob.bytes.data());
    return true;
  }
  bool commit() override { ++commits; return true; }
};

const Fingerprint hw{{42}};
const auto context=imu_context(hw,"+X+Y+Z");
const imu::Vec flat{0,0,imu::kGravity};
struct Rig {
  CarCalibrationStore store;
  imu::Pipeline pipeline;
  imu::Calibration engine;
  ImuSession service;
  std::uint64_t now{1000000};
  std::uint32_t sequence{};
  explicit Rig(MockFlash& backend, CalibrationContext ctx=context)
    :store(backend),service(store,ctx,pipeline,engine) {
    store.load({},ctx);
    CHECK(service.load());
  }
  ImuCalStatus status() {
    const auto s=service.status();
    CHECK(s && valid_imu_status(*s));
    return *s;
  }
  void feed(unsigned count=1,imu::Vec accel=flat,double yaw=0) {
    accel[0]+=0.12;
    for(unsigned i=0;i<count;++i) {
      now+=4808;
      service.sample({accel,{0,0,yaw+0.002},now-500,++sequence,true,true,true},now);
    }
  }
  bool request(std::uint16_t id,ImuAction a,std::uint8_t step=0,std::uint32_t tx=42) {
    return service.request({tx,id,a,step},now);
  }
  void begin() {
    feed();
    CHECK(request(1,ImuAction::Begin,1));
    CHECK(status().phase==ImuPhase::Wait && status().step==2);
  }
  void through_review() {
    begin();
    const double g=imu::kGravity;
    const imu::Vec faces[]{flat,{0,0,-g},{g,0,0},{-g,0,0},{0,g,0},{0,-g,0}};
    for(unsigned i=2;i<=7;++i) {
      CHECK(request(i,ImuAction::Capture,i));
      CHECK(status().phase==ImuPhase::Capturing);
      feed(300,faces[i-2]);
      CHECK(request(i,ImuAction::Capture,i)); // no capture restart
      CHECK(!request(i+2,ImuAction::Capture,i));
      CHECK(!request(i+1,ImuAction::Save,10));
      feed(326,faces[i-2]);
      CHECK(status().phase==ImuPhase::Wait && status().step==i+1);
    }
    CHECK(request(8,ImuAction::Capture,8));
    feed(626);
    CHECK(status().phase==ImuPhase::Capturing && status().progress_pct==50);
    feed(626);
    CHECK(status().phase==ImuPhase::Wait);
    CHECK(request(9,ImuAction::Capture,9));
    feed(626);
    CHECK(status().phase==ImuPhase::Capturing && status().progress_pct==50);
    feed(208,flat,imu::kPi/4);
    feed(626);
    CHECK(status().phase==ImuPhase::Review && status().accepted_faces==63);
  }
  void save() {
    CHECK(request(10,ImuAction::Save,10));
    CHECK(status().phase==ImuPhase::Saving);
    CHECK(request(10,ImuAction::Save,10));
    for(unsigned i=0;i<12 && status().phase==ImuPhase::Saving;++i) service.work(now+=1000);
  }
};

} // namespace
