#include "car_calibration_store.hpp"
#include <cstring>
#ifdef ESP_PLATFORM
#include "nvs.h"
#endif
namespace rc::car {
bool CarBlobIo::allowed_key(const char* key) {
  if(!key) return false;
  for(const char* k:{"vehicle_a","vehicle_b","vehicle_invalid","imu_a","imu_b","imu_invalid"})
    if(std::strcmp(k,key)==0) return true;
  return false;
}
bool CarBlobIo::open() {
#ifdef ESP_PLATFORM
  if(handle_) return true;
  nvs_handle_t h{};
  if(nvs_open("car_cal",NVS_READWRITE,&h)!=ESP_OK) return false;
  handle_=h; return true;
#else
  return false;
#endif
}
CarBlobIo::~CarBlobIo() {
#ifdef ESP_PLATFORM
  if(handle_) nvs_close(handle_);
#endif
}
settings::IoRead CarBlobIo::read(const char* key,MutableBytes b) {
  if(!handle_ || !allowed_key(key) || !b.data || !b.size) return {settings::IoStatus::Error,0};
#ifdef ESP_PLATFORM
  std::size_t n=b.size; const auto e=nvs_get_blob(handle_,key,b.data,&n);
  if(e==ESP_ERR_NVS_NOT_FOUND) return {settings::IoStatus::Absent,0};
  return {e==ESP_OK?settings::IoStatus::Ok:settings::IoStatus::Error,n};
#else
  return {settings::IoStatus::Error,0};
#endif
}
bool CarBlobIo::write(const char* key,Bytes b) {
  if(!handle_ || !allowed_key(key) || !b.data || !b.size || b.size>80) return false;
#ifdef ESP_PLATFORM
  return nvs_set_blob(handle_,key,b.data,b.size)==ESP_OK;
#else
  return false;
#endif
}
bool CarBlobIo::commit() {
#ifdef ESP_PLATFORM
  return handle_ && nvs_commit(handle_)==ESP_OK;
#else
  return false;
#endif
}
CarCalibrationStore::CarCalibrationStore(settings::BlobIo& io)
  :vehicle_(io,CalibrationKind::Vehicle),imu_(io,CalibrationKind::Imu) {}
settings::CalibrationJournal* CarCalibrationStore::journal(CalibrationKind k) {
  return k==CalibrationKind::Vehicle?&vehicle_:(k==CalibrationKind::Imu?&imu_:nullptr);
}
const settings::CalibrationJournal* CarCalibrationStore::journal(CalibrationKind k) const {
  return k==CalibrationKind::Vehicle?&vehicle_:(k==CalibrationKind::Imu?&imu_:nullptr);
}
void CarCalibrationStore::load(CalibrationContext v,CalibrationContext i) {
  vehicle_.load(v); imu_.load(i);
}
ConfigCheck CarCalibrationStore::config_check(CalibrationKind k) const {
  std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
  if(!lock.owns_lock()) return {k,RecordValidity::Uncertain,{},true,Reject::Busy};
  const auto* j=journal(k);
  return j?j->config_check(k):ConfigCheck{k,RecordValidity::Invalid,{},true,Reject::Type};
}
Result<CommitHandle> CarCalibrationStore::begin(Job job,CalibrationKind k,CommitHandle inner) {
  job_=job; kind_=k; inner_=inner; revision_.reset();
  // 0 est réservé, ne pas réutiliser un handle après wrap dans cette instance.
  result_={CommitHandle{++seq_},CommitState::Pending,{},Reject::None};
  return {Reject::None,result_.handle};
}
Result<CommitHandle> CarCalibrationStore::request_commit(CalibrationKind k,Bytes b) {
  std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
  if(!lock.owns_lock() || job_!=Job::None) return {Reject::Busy,{}};
  auto* j=journal(k); if(!j) return {Reject::Type,{}};
  if(seq_==UINT32_MAX || result_.state==CommitState::Uncertain) return {Reject::Uncertain,{}};
  const auto h=j->request_commit(k,b);
  return h.value?begin(Job::Record,k,*h.value):h;
}
Result<CommitHandle> CarCalibrationStore::request_invalidation(CalibrationKind k) {
  std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
  if(!lock.owns_lock() || job_!=Job::None) return {Reject::Busy,{}};
  auto* j=journal(k); if(!j) return {Reject::Type,{}};
  if(seq_==UINT32_MAX || result_.state==CommitState::Uncertain) return {Reject::Uncertain,{}};
  const auto h=j->request_invalidation();
  return h.value?begin(Job::Invalidate,k,*h.value):h;
}
CommitResult CarCalibrationStore::poll(CommitHandle h) const {
  std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
  if(!lock.owns_lock()) return {h,CommitState::Pending,{},Reject::Busy};
  if(!h.value || h.value!=result_.handle.value) return {h,CommitState::Failed,{},Reject::Sequence};
  return result_;
}
void CarCalibrationStore::uncertain() {
  result_.state=CommitState::Uncertain; result_.cause=Reject::Uncertain;
  result_.verified_revision.reset(); job_=Job::None;
}
void CarCalibrationStore::work() {
  // Le worker peut bloquer dans NVS ; tous les accès critiques font try_lock.
  std::lock_guard<std::mutex> lock(mutex_);
  if(job_==Job::None) return;
  auto& j=*journal(kind_); j.work();
  const auto r=j.poll(inner_);
  if(r.state==CommitState::Pending) return;
  if(r.handle.value!=inner_.value || r.state!=CommitState::Verified) { uncertain(); return; }
  if(job_==Job::Invalidate) {
    if(!j.invalidation_verified()) { uncertain(); return; }
    result_.state=CommitState::Verified; job_=Job::None; return;
  }
  if(job_==Job::Record) {
    if(!r.verified_revision) { uncertain(); return; }
    revision_=r.verified_revision;
    if(j.config_check(kind_).marker_present) {
      const auto h=j.request_clear_invalidation();
      if(!h.value) { uncertain(); return; }
      inner_=*h.value; job_=Job::Clear; return;
    }
  }
  const auto c=j.config_check(kind_);
  if(c.kind!=kind_ || c.validity!=RecordValidity::Valid || c.marker_present || c.revision!=revision_) { uncertain(); return; }
  result_.state=CommitState::Verified; result_.verified_revision=revision_; job_=Job::None;
}
} // namespace rc::car
