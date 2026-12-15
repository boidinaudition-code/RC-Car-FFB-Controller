#include "car_calibration_store.hpp"
#include <cstring>
#ifdef ESP_PLATFORM
#include "nvs.h"
#endif
namespace rc::settings {
// Tous les accès privés DEV-14 sont confinés à cette garde, invisible aux clients.
class ImuRamGuard {
  friend class rc::car::CarCalibrationStore;
  const CalibrationJournal& owner;
  std::unique_lock<std::mutex> cj,journal,flag;
  explicit ImuRamGuard(const CalibrationJournal& o):owner(o),cj(o.mutex_,std::try_to_lock),
    journal(o.journal_.mutex_,std::defer_lock),flag(o.marker_.mutex_,std::defer_lock) {
    if(cj && journal.try_lock()) (void)flag.try_lock();
  }
  void copy(car::RamFacts& f) const {
    const auto& j=owner.journal_; const auto& m=owner.marker_;
    f.kind=j.kind_; f.slot=j.active_slot_; f.revision=j.revision_; f.validity=j.validity_; f.cause=j.cause_;
    f.effective=j.context_; f.baseline=j.invalidated_through_; f.marker=m.status_;
    f.local_job=static_cast<car::RamJob>(owner.job_); f.local_inner=owner.inner_; f.local=owner.result_;
    f.journal=j.result_; f.journal_phase=j.phase_; f.journal_busy=j.busy_;
    f.flag=m.result_; f.flag_phase=m.phase_; f.flag_busy=m.busy_; f.flag_in_flight=m.in_flight_;
  }
  const Blob& selected() const {return owner.journal_.active_;}
};
}
namespace rc::car {
#ifdef RC_NATIVE_S4
// Détruit après construction du résultat, avant les gardes précédentes.
void s4_response_ready();
namespace { struct ResponseCheckpoint { ~ResponseCheckpoint() { s4_response_ready(); } }; }
#endif
namespace {
std::mutex incarnation_mutex;
std::uint64_t last_incarnation{};
std::uint64_t allocate_incarnation() {
  std::lock_guard<std::mutex> lock(incarnation_mutex);
  return last_incarnation==UINT64_MAX?0:++last_incarnation;
}
}
#ifdef RC_NATIVE_S6
// Second site de construction, dans une autre unité que le client du test.
void s6_with_store(settings::BlobIo& io,void (*visit)(CarCalibrationStore&)) {
  CarCalibrationStore store(io);
  visit(store);
}
// Harnais mono-thread, avant la série de reconstructions ; jamais de reset.
void s6_approach_incarnation_limit() {
  std::lock_guard<std::mutex> lock(incarnation_mutex);
  if(last_incarnation < UINT64_MAX-2) last_incarnation=UINT64_MAX-2;
}
#endif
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
  :vehicle_(io,CalibrationKind::Vehicle),imu_(io,CalibrationKind::Imu),incarnation_(allocate_incarnation()) {}
void CarCalibrationStore::advance(Transition why) {
  transition_=why;
  if(generation_==UINT64_MAX) exhausted_=true;
  else ++generation_;
}
void CarCalibrationStore::remember(ReadOrigin origin,bool clear) {
  read_={}; settings::ImuRamGuard guard(imu_);
  if(!guard.flag) return;
  RamFacts f{}; guard.copy(f);
  read_.origin=origin; read_.slot=f.slot; read_.revision=f.revision; read_.record=guard.selected();
  if(origin==ReadOrigin::InitialLoad) read_.load_generation=generation_;
  else read_.handle=result_.handle;
  read_.clear_required=clear;
}
std::optional<RamFacts> CarCalibrationStore::capture_imu_ram() const {
  std::unique_lock<std::mutex> store(mutex_,std::try_to_lock);
  if(!store) return {};
  settings::ImuRamGuard guard(imu_);
  if(!guard.flag) return {};
#ifdef RC_NATIVE_S4
  ResponseCheckpoint checkpoint;
#endif
  return facts_locked(guard);
}
RamFacts CarCalibrationStore::facts_locked(const settings::ImuRamGuard& guard) const {
  RamFacts f{}; guard.copy(f);
  f.supplied=supplied_; f.global=result_; f.global_job=job_; f.global_inner=inner_;
  f.global_kind=kind_; f.global_phase=phase_; f.has_accepted_operation=seq_!=0;
  f.origin=read_.origin; f.read_handle=read_.handle; f.initial_load_generation=read_.load_generation;
  f.read_revision=read_.revision; f.read_slot=read_.slot; f.clear_required=read_.clear_required;
  f.clear_verified=read_.clear_verified; f.transition=transition_; f.generation=generation_;
  f.transition_handle=result_.handle;
  if(load_==Load::Closed) f.obstacles|=LoadContractBroken;
  else if(load_!=Load::Complete) f.obstacles|=NotLoaded;
  if(f.validity!=RecordValidity::Valid || !f.slot || !f.revision) f.obstacles|=SelectionNotValid;
  if(!f.effective.identity_attested || !f.effective.attested_transform || f.cause==Reject::Identity) f.obstacles|=ContextNotAttested;
  if(f.marker.present) f.obstacles|=MarkerPresent;
  if(!f.marker.verified) f.obstacles|=MarkerUnverified;
  for(auto b:{f.baseline,f.marker.baseline}) if(b && (!f.revision || !sequence_newer(*f.revision,*b))) f.obstacles|=BaselineNotSatisfied;
  if(job_!=Job::None) f.obstacles|=GlobalJob;
  if(f.local_job!=Job::None || f.journal_busy || f.flag_busy || f.flag_in_flight) f.obstacles|=LocalJob;
  if(result_.state==CommitState::Uncertain) f.obstacles|=GlobalUncertain;
  if(f.validity==RecordValidity::Uncertain || f.local.state==CommitState::Uncertain || f.journal.state==CommitState::Uncertain || f.flag.state==CommitState::Uncertain) f.obstacles|=LocalUncertain;
  const auto& active=guard.selected();
  if(f.origin==ReadOrigin::None || f.slot!=read_.slot || f.revision!=read_.revision || !settings::equal(active,read_.record) || (f.clear_required && !f.clear_verified)) f.obstacles|=ProvenanceMismatch;
  if(!incarnation_) f.obstacles|=IncarnationUnavailable;
  if(exhausted_) f.obstacles|=GenerationExhausted;
  if((f.validity==RecordValidity::Valid && (active.size!=80 || f.cause!=Reject::None)) ||
     (job_==Job::None && seq_ && result_.state!=CommitState::Verified && result_.state!=CommitState::Uncertain)) f.obstacles|=InconsistentFacts;
  if(!f.obstacles) f.qualified_record=QualifiedRecord{active,{incarnation_,generation_}};
  return f;
}
TicketCheck CarCalibrationStore::check_imu_ticket(Ticket ticket) const {
  std::unique_lock<std::mutex> store(mutex_,std::try_to_lock);
  if(!store) return TicketCheck::Unavailable;
  settings::ImuRamGuard guard(imu_);
  if(!guard.flag) return TicketCheck::Unavailable;
#ifdef RC_NATIVE_S4
  ResponseCheckpoint checkpoint;
#endif
  const auto f=facts_locked(guard);
  if(!f.qualified_record) return TicketCheck::NotCurrent;
  const auto t=f.qualified_record->ticket;
  return t.incarnation==ticket.incarnation && t.generation==ticket.generation?TicketCheck::Current:TicketCheck::NotCurrent;
}
settings::CalibrationJournal* CarCalibrationStore::journal(CalibrationKind k) {
  return k==CalibrationKind::Vehicle?&vehicle_:(k==CalibrationKind::Imu?&imu_:nullptr);
}
const settings::CalibrationJournal* CarCalibrationStore::journal(CalibrationKind k) const {
  return k==CalibrationKind::Vehicle?&vehicle_:(k==CalibrationKind::Imu?&imu_:nullptr);
}
void CarCalibrationStore::load(CalibrationContext v,CalibrationContext i) {
  std::lock_guard<std::mutex> lock(mutex_);
  if(load_==Load::Fresh && !seq_) {load_=Load::InProgress; supplied_=i;}
  else if(load_!=Load::Closed) {load_=Load::Closed; advance(Transition::ProofClosed);}
  vehicle_.load(v); imu_.load(i);
  if(load_==Load::InProgress) {load_=Load::Complete; advance(Transition::InitialLoad); remember(ReadOrigin::InitialLoad,false);}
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
  phase_=0; advance(Transition::AcceptedJob);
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
  advance(Transition::Terminal);
  result_.state=CommitState::Uncertain; result_.cause=Reject::Uncertain;
  result_.verified_revision.reset(); job_=Job::None;
}
void CarCalibrationStore::work() {
  // Le worker peut bloquer dans NVS ; tous les accès critiques font try_lock.
  std::lock_guard<std::mutex> lock(mutex_);
  if(job_==Job::None) return;
  auto& j=*journal(kind_); j.work();
  const auto r=j.poll(inner_);
  ++phase_;
  if(r.state==CommitState::Pending) {advance(Transition::WorkerProgress); return;}
  if(r.handle.value!=inner_.value || r.state!=CommitState::Verified) { uncertain(); return; }
  if(job_==Job::Invalidate) {
    if(!j.invalidation_verified()) { uncertain(); return; }
    result_.state=CommitState::Verified; job_=Job::None; advance(Transition::Terminal); return;
  }
  if(job_==Job::Record) {
    if(!r.verified_revision) { uncertain(); return; }
    revision_=r.verified_revision;
    const bool clear=j.config_check(kind_).marker_present;
    if(kind_==CalibrationKind::Imu) remember(ReadOrigin::ImuRecordReadback,clear);
    if(clear) {
      const auto h=j.request_clear_invalidation();
      if(!h.value) { uncertain(); return; }
      inner_=*h.value; job_=Job::Clear; advance(Transition::WorkerProgress); return;
    }
  }
  const auto c=j.config_check(kind_);
  if(c.kind!=kind_ || c.validity!=RecordValidity::Valid || c.marker_present || c.revision!=revision_) { uncertain(); return; }
  if(kind_==CalibrationKind::Imu && job_==Job::Clear) read_.clear_verified=true;
  result_.state=CommitState::Verified; result_.verified_revision=revision_; job_=Job::None;
  advance(Transition::Terminal);
}
} // namespace rc::car
