#pragma once
#include "settings/codecs.hpp"
#include <mutex>

namespace rc::settings {
enum class IoStatus {Ok, Absent, Error};
struct IoRead {IoStatus status{IoStatus::Error}; std::size_t size{};};
// Injection de NVS, jamais d'actionneur. Appels I/O uniquement depuis le worker.
struct BlobIo {
  virtual ~BlobIo()=default;
  virtual IoRead read(const char* key, MutableBytes)=0;
  virtual bool write(const char* key, Bytes)=0;
  virtual bool commit()=0;
};
struct Blob {
  std::array<std::uint8_t,80> bytes{}; std::size_t size{};
  Bytes view() const {return {bytes.data(),size};}
};
inline bool equal(const Blob& a,const Blob& b) {
  return a.size<=80 && b.size<=80 && a.size==b.size && std::equal(a.bytes.begin(),a.bytes.begin()+a.size,b.bytes.begin());
}
inline SlotSelection select_slots(bool a,bool b,std::uint32_t ra,std::uint32_t rb,bool identical) {
  if(a && b) {
    if(ra==rb) return identical?SlotSelection{RecordValidity::Valid,Slot::A}:SlotSelection{RecordValidity::Ambiguous,{}};
    if(ra-rb==0x80000000u) return {RecordValidity::Ambiguous,{}};
    return {RecordValidity::Valid,sequence_newer(rb,ra)?Slot::B:Slot::A};
  }
  if(a || b) return {RecordValidity::Valid,a?Slot::A:Slot::B};
  return {RecordValidity::Absent,{}};
}
// Mécanique A/B commune aux propriétaires S et V. Un seul worker par BlobIo.
// load() réservé à l'initialisation/service isolé, sans appels concurrents.
// work() fait UNE frontière write/commit/read ; jamais appelé en boucle critique.
class Journal {
  friend class ImuRamGuard;
#ifdef RC_NATIVE_S4
  friend struct S4Locks;
#endif
  BlobIo& io_; const char* a_; const char* b_;
  bool ordinary_; CalibrationKind kind_; CalibrationContext context_{};
  std::optional<std::uint32_t> invalidated_through_{};
  OrdinaryV2 ordinary_codec_; CalibrationV1 calibration_codec_;
  mutable std::mutex mutex_;
  Blob active_{}, pending_{}; std::optional<Slot> active_slot_{};
  std::optional<std::uint32_t> revision_{};
  RecordValidity validity_{RecordValidity::Absent}; Reject cause_{Reject::None};
  CommitResult result_{}; bool busy_{}; unsigned phase_{}; std::uint32_t next_handle_{};
  const char* target_{};
  Result<std::uint32_t> check(Bytes b) const {
    if(ordinary_) {auto r=ordinary_codec_.decode(b); return {r.error,r.value?std::optional<std::uint32_t>(r.value->revision):std::nullopt};}
    auto r=calibration_codec_.decode_calibration(b,kind_,context_);
    if(r.value && invalidated_through_ && !sequence_newer(r.value->revision,*invalidated_through_)) return {Reject::Revision,{}};
    return {r.error,r.value?std::optional<std::uint32_t>(r.value->revision):std::nullopt};
  }
public:
  Journal(BlobIo& io,const char* a,const char* b,bool ordinary,CalibrationKind kind=CalibrationKind::Wheel)
    :io_(io),a_(a),b_(b),ordinary_(ordinary),kind_(kind) {}
  void load(CalibrationContext context={},std::optional<std::uint32_t> invalidated_through={}) {
    invalidated_through_=invalidated_through;
    context_=context; context_.invalidation_marker=false; // marqueur contrôlé séparément, ne détruit pas les blobs.
    Blob a{},b{}; const auto ar=io_.read(a_,{a.bytes.data(),a.bytes.size()}),br=io_.read(b_,{b.bytes.data(),b.bytes.size()});
    a.size=ar.size; b.size=br.size;
    auto av=ar.status==IoStatus::Ok && a.size<=80?check(a.view()):Result<std::uint32_t>{Reject::Length,{}};
    auto bv=br.status==IoStatus::Ok && b.size<=80?check(b.view()):Result<std::uint32_t>{Reject::Length,{}};
    auto s=select_slots(bool(av.value),bool(bv.value),av.value.value_or(0),bv.value.value_or(0),equal(a,b));
    if(ar.status==IoStatus::Error || br.status==IoStatus::Error) s={RecordValidity::Uncertain,{}};
    else if(!av.value && !bv.value && (ar.status!=IoStatus::Absent || br.status!=IoStatus::Absent)) s.validity=RecordValidity::Invalid;
    std::lock_guard<std::mutex> lock(mutex_);
    validity_=s.validity; active_slot_=s.slot; revision_.reset(); active_={};
    cause_=s.validity==RecordValidity::Uncertain?Reject::Uncertain:(s.validity==RecordValidity::Ambiguous?Reject::Revision:(av.value || bv.value?Reject::None:(ar.status==IoStatus::Ok?av.error:bv.error)));
    if(s.slot) {active_=*s.slot==Slot::A?a:b; revision_=*s.slot==Slot::A?av.value:bv.value;}
  }
  Result<Blob> cached() const {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {Reject::Busy,{}};
    if(validity_!=RecordValidity::Valid) return {cause_==Reject::None?Reject::Validity:cause_,{}};
    return {Reject::None,active_};
  }
  ConfigCheck status() const {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {kind_,RecordValidity::Uncertain,{},false,Reject::Busy};
    return {kind_,validity_,revision_,false,cause_};
  }
  Result<CommitHandle> request(Bytes b) {
    if(!b.data || b.size>80) return {Reject::Length,{}};
    Blob copy{}; copy.size=b.size; std::copy_n(b.data,b.size,copy.bytes.begin());
    const auto decoded=check(copy.view()); if(!decoded.value) return {decoded.error,{}};
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock() || busy_) return {Reject::Busy,{}};
    if(validity_==RecordValidity::Ambiguous || validity_==RecordValidity::Uncertain) return {Reject::Uncertain,{}};
    if(revision_ && !sequence_newer(*decoded.value,*revision_)) return {Reject::Revision,{}};
    pending_=copy; busy_=true; phase_=0;
    target_=active_slot_==Slot::A?b_:a_;
    result_={CommitHandle{++next_handle_},CommitState::Pending,{},Reject::None};
    return {Reject::None,result_.handle};
  }
  CommitResult poll(CommitHandle handle) const {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {handle,CommitState::Pending,{},Reject::Busy};
    if(handle.value==0 || handle.value!=result_.handle.value) return {handle,CommitState::Failed,{},Reject::Sequence};
    return result_;
  }
  void work() {
    Blob pending{}; const char* target; unsigned phase;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if(!busy_) return;
      pending=pending_; target=target_; phase=phase_;
    }
    bool ok=false; Blob readback{}; Result<std::uint32_t> checked{};
    if(phase==0) ok=io_.write(target,pending.view());
    else if(phase==1) ok=io_.commit();
    else {
      auto read=io_.read(target,{readback.bytes.data(),readback.bytes.size()}); readback.size=read.size;
      if(read.status==IoStatus::Ok && read.size<=80) checked=check(readback.view());
      ok=checked.value && equal(readback,pending);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if(!ok) {
      // Même un write/commit négatif peut avoir atteint la flash. Pas de rollback promis.
      busy_=false; result_.state=CommitState::Uncertain; result_.cause=Reject::Uncertain;
      validity_=RecordValidity::Uncertain; cause_=Reject::Uncertain; return;
    }
    if(phase<2) {++phase_; return;}
    active_=readback; active_slot_=target==a_?Slot::A:Slot::B; revision_=checked.value;
    validity_=RecordValidity::Valid; cause_=Reject::None; busy_=false;
    result_.state=CommitState::Verified; result_.verified_revision=revision_;
  }
};
class OrdinaryJournal final : public OrdinaryStore {
  Journal journal_; OrdinaryV2 codec_;
public:
  explicit OrdinaryJournal(BlobIo& io):journal_(io,"ordinary_v2_a","ordinary_v2_b",true) {}
  void load() {journal_.load();}
  void work() {journal_.work();}
  Result<OrdinaryRecordV2> read_verified() const override {
    auto b=journal_.cached(); if(!b.value) return {b.error,{}}; return codec_.decode(b.value->view());
  }
  Result<CommitHandle> request_commit(Bytes b) override {return journal_.request(b);}
  CommitResult poll(CommitHandle h) const override {return journal_.poll(h);}
};
// Marqueur atomique séparé ; absence initiale = clair, octets inconnus/erreur = verrou.
// Aucun effacement de clé : le record clair versionné est lui-même relu.
struct FlagStatus {bool present{true}, verified{}; std::optional<std::uint32_t> baseline{};};
class DurableFlag {
  friend class ImuRamGuard;
#ifdef RC_NATIVE_S4
  friend struct S4Locks;
#endif
  BlobIo& io_; const char* key_; mutable std::mutex mutex_;
  FlagStatus status_{}; std::array<std::uint8_t,12> pending_{};
  FlagStatus before_request_{};
  bool busy_{}, in_flight_{}; unsigned phase_{}; std::uint32_t sequence_{}; CommitResult result_{};
  static std::optional<FlagStatus> decode(const std::array<std::uint8_t,12>& b) {
    if(get(b.data(),2)!=0x4d46 || b[2]!=1 || b[3]>1 || b[4]>1 || b[5] || (!b[4] && get(b.data()+6,4)) || crc16({b.data(),10})!=get(b.data()+10,2)) return {};
    return FlagStatus{b[3]!=0,true,b[4]?std::optional<std::uint32_t>(get(b.data()+6,4)):std::nullopt};
  }
public:
  DurableFlag(BlobIo& io,const char* key):io_(io),key_(key) {}
  void load() {
    std::array<std::uint8_t,12> b{}; auto r=io_.read(key_,{b.data(),b.size()});
    FlagStatus s{};
    if(r.status==IoStatus::Absent) s={false,true,{}};
    else if(r.status==IoStatus::Ok && r.size==12) s=decode(b).value_or(FlagStatus{});
    std::lock_guard<std::mutex> lock(mutex_); status_=s;
  }
  FlagStatus status() const {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    return lock.owns_lock()?status_:FlagStatus{};
  }
  Result<CommitHandle> request(bool present,std::optional<std::uint32_t> baseline={}) {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock() || busy_) return {Reject::Busy,{}};
    pending_={}; put(pending_.data(),0x4d46,2); pending_[2]=1; pending_[3]=present; pending_[4]=baseline.has_value();
    put(pending_.data()+6,baseline.value_or(0),4); put(pending_.data()+10,crc16({pending_.data(),10}),2);
    before_request_=status_;
    busy_=true; phase_=0; status_.verified=false; status_.present=true;
    result_={CommitHandle{++sequence_},CommitState::Pending,{},Reject::None}; return {Reject::None,result_.handle};
  }
  // Annulation sans I/O uniquement AVANT que le worker ait pris le write.
  // Après write, même sans commit, le blob peut déjà être durable ou staged :
  // aucun rollback promis, aucune attente d'un worker suspendu dans BlobIo.
  bool cancel_before_write(CommitHandle h) {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock() || !busy_ || in_flight_ || phase_!=0 || !h.value || h.value!=result_.handle.value) return false;
    busy_=false; status_=before_request_; result_.state=CommitState::Failed;
    result_.cause=Reject::Sequence; return true;
  }
  CommitResult poll(CommitHandle h) const {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {h,CommitState::Pending,{},Reject::Busy};
    if(!h.value || h.value!=result_.handle.value) return {h,CommitState::Failed,{},Reject::Sequence};
    return result_;
  }
  void work() {
    std::array<std::uint8_t,12> pending; unsigned phase;
    {std::lock_guard<std::mutex> lock(mutex_); if(!busy_ || in_flight_) return; in_flight_=true; pending=pending_; phase=phase_;}
    bool ok;
    if(phase==0) ok=io_.write(key_,{pending.data(),pending.size()});
    else if(phase==1) ok=io_.commit();
    else {std::array<std::uint8_t,12> b{}; auto r=io_.read(key_,{b.data(),b.size()}); ok=r.status==IoStatus::Ok && r.size==12 && b==pending && decode(b).has_value();}
    std::lock_guard<std::mutex> lock(mutex_);
    in_flight_=false;
    if(!ok) {busy_=false; status_={}; result_.state=CommitState::Uncertain; result_.cause=Reject::Uncertain; return;}
    if(phase<2) {++phase_; return;}
    status_=*decode(pending); busy_=false; result_.state=CommitState::Verified;
  }
};
inline const char* calibration_key(CalibrationKind kind,bool b) {
  constexpr const char* keys[][2]={{"wheel_a","wheel_b"},{"pedals_a","pedals_b"},{"vehicle_a","vehicle_b"},{"imu_a","imu_b"},{"ffb_cap_a","ffb_cap_b"}};
  return kind_valid(kind)?keys[unsigned(kind)-1][b]:"invalid_kind";
}
inline const char* invalidation_key(CalibrationKind kind) {
  constexpr const char* keys[]={"wheel_invalid","pedals_invalid","vehicle_invalid","imu_invalid","cap_invalid"};
  return kind_valid(kind)?keys[unsigned(kind)-1]:"invalid_kind";
}
class CalibrationJournal final : public CalibrationStore {
  friend class ImuRamGuard;
#ifdef RC_NATIVE_S4
  friend struct S4Locks;
#endif
  CalibrationKind kind_; Journal journal_; DurableFlag marker_;
  enum class Job {None,Record,Invalidate,Clear}; Job job_{Job::None};
  CommitHandle inner_{}; CommitResult result_{}; std::uint32_t seq_{};
  mutable std::mutex mutex_;
  // Un worker ; lectures/demandes try_lock, jamais attente pendant NVS.
public:
  CalibrationJournal(BlobIo& io,CalibrationKind kind):kind_(kind),journal_(io,calibration_key(kind,false),calibration_key(kind,true),false,kind),marker_(io,invalidation_key(kind)) {}
  void load(CalibrationContext c) {
    marker_.load();
    journal_.load(c,marker_.status().baseline);
  }
  ConfigCheck config_check(CalibrationKind kind) const override {
    if(kind!=kind_ || !kind_valid(kind)) return {kind,RecordValidity::Invalid,{},true,Reject::Type};
    auto s=journal_.status(); const auto m=marker_.status(); s.marker_present=m.present || !m.verified;
    if(s.marker_present) {s.validity=m.verified?RecordValidity::Invalid:RecordValidity::Uncertain; s.cause=Reject::Validity;}
    return s;
  }
  bool invalidation_verified() const {const auto s=marker_.status(); return s.present && s.verified;}
  Result<CommitHandle> request_commit(CalibrationKind kind,Bytes b) override {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {Reject::Busy,{}};
    if(kind!=kind_) return {Reject::Type,{}};
    if(job_!=Job::None) return {Reject::Busy,{}};
    auto h=journal_.request(b); if(!h.value) return h;
    return begin(Job::Record,*h.value);
  }
  Result<CommitHandle> request_invalidation() {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {Reject::Busy,{}};
    if(job_!=Job::None) return {Reject::Busy,{}};
    const auto m=marker_.status();
    // Une invalidation existante n'est jamais réinitialisée à une révision plus récente.
    if(m.present || !m.verified) return {Reject::Validity,{}};
    const auto revision=journal_.status().revision;
    auto h=marker_.request(true,revision?revision:m.baseline); if(!h.value) return h;
    return begin(Job::Invalidate,*h.value);
  }
  Result<CommitHandle> request_clear_invalidation() {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {Reject::Busy,{}};
    if(job_!=Job::None) return {Reject::Busy,{}};
    const auto m=marker_.status(); const auto r=journal_.status();
    if(!m.verified || !m.present || r.validity!=RecordValidity::Valid || !r.revision || (m.baseline && !sequence_newer(*r.revision,*m.baseline))) return {Reject::Validity,{}};
    // Conserver une frontière durable même après clôture : seuls le record
    // de remplacement et ses successeurs restent éligibles, jamais l'ancien.
    auto h=marker_.request(false,*r.revision-1u); if(!h.value) return h; return begin(Job::Clear,*h.value);
  }
  CommitResult poll(CommitHandle h) const override {
    std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()) return {h,CommitState::Pending,{},Reject::Busy};
    if(!h.value || h.value!=result_.handle.value) return {h,CommitState::Failed,{},Reject::Sequence};
    return result_;
  }
  void work() {
    std::lock_guard<std::mutex> lock(mutex_);
    if(job_==Job::None) return;
    if(job_==Job::Record) journal_.work(); else marker_.work();
    auto r=job_==Job::Record?journal_.poll(inner_):marker_.poll(inner_);
    if(r.state!=CommitState::Pending) {r.handle=result_.handle; result_=r; job_=Job::None;}
  }
private:
  Result<CommitHandle> begin(Job job,CommitHandle inner) {
    job_=job; inner_=inner; result_={CommitHandle{++seq_},CommitState::Pending,{},Reject::None}; return {Reject::None,result_.handle};
  }
};
} // namespace rc::settings
