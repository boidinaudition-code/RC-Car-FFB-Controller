#pragma once
#include "settings/storage.hpp"

namespace rc::settings { class ImuRamGuard; }
#ifdef RC_NATIVE_S4
namespace rc::settings { struct S4Locks; }
#endif
namespace rc::car {
using namespace contracts;
// Backend NVS voiture uniquement. open/load/work sont réservés au worker,
// jamais à une callback ou à la boucle de sécurité. Aucun erase automatique.
class CarBlobIo final : public settings::BlobIo {
 public:
  CarBlobIo() = default;
  ~CarBlobIo() override;
  CarBlobIo(const CarBlobIo&)=delete;
  CarBlobIo& operator=(const CarBlobIo&)=delete;
  bool open(); // nvs_flash_init est à la charge du boot ; échec => diagnostic
  static bool allowed_key(const char*);
  settings::IoRead read(const char*,MutableBytes) override;
  bool write(const char*,Bytes) override;
  bool commit() override;
 private:
  std::uint32_t handle_{};
};

enum class ReadOrigin {None, InitialLoad, ImuRecordReadback};
enum class Transition {None, InitialLoad, AcceptedJob, WorkerProgress, Terminal, ProofClosed};
enum class RamJob {None,Record,Invalidate,Clear};
enum class TicketCheck {Unavailable,NotCurrent,Current};
struct Ticket {std::uint64_t incarnation{},generation{};};
struct QualifiedRecord {settings::Blob record; Ticket ticket;};
enum Obstacle : unsigned {
  NotLoaded=1, LoadContractBroken=2, SelectionNotValid=4, ContextNotAttested=8,
  MarkerPresent=16, MarkerUnverified=32, BaselineNotSatisfied=64, GlobalJob=128,
  LocalJob=256, GlobalUncertain=512, LocalUncertain=1024, ProvenanceMismatch=2048,
  IncarnationUnavailable=4096, GenerationExhausted=8192, InconsistentFacts=16384
};
struct RamFacts {
  CalibrationKind kind{},global_kind{}; std::optional<Slot> slot,read_slot;
  RecordValidity validity{}; Reject cause{};
  std::optional<std::uint32_t> revision,baseline,read_revision;
  CalibrationContext supplied{},effective{}; settings::FlagStatus marker{};
  RamJob local_job{},global_job{}; CommitHandle local_inner{},global_inner{};
  CommitResult local{},journal{},flag{},global{};
  bool journal_busy{},flag_busy{},flag_in_flight{},has_accepted_operation{};
  unsigned journal_phase{},flag_phase{},global_phase{};
  ReadOrigin origin{}; CommitHandle read_handle{}; std::uint64_t initial_load_generation{};
  bool clear_required{},clear_verified{};
  Transition transition{}; CommitHandle transition_handle{}; std::uint64_t generation{};
  unsigned obstacles{}; std::optional<QualifiedRecord> qualified_record;
};
// nullopt = acquisition indisponible, jamais une capture partielle.
// Port DEV-02 avec journal DEV-14 par kind. Verified signifie ici : record
// relu ET clôture éventuelle du marqueur relue. Pas seulement blob écrit.
class CarCalibrationStore final : public CalibrationStore {
 public:
  explicit CarCalibrationStore(settings::BlobIo&);
  void load(CalibrationContext vehicle,CalibrationContext imu); // isolé, sans concurrence
  void work(); // une frontière I/O au plus, worker unique
  ConfigCheck config_check(CalibrationKind) const override;
  Result<CommitHandle> request_commit(CalibrationKind,Bytes) override;
  CommitResult poll(CommitHandle) const override;
  Result<CommitHandle> request_invalidation(CalibrationKind);
  std::optional<RamFacts> capture_imu_ram() const;
  TicketCheck check_imu_ticket(Ticket) const;
 private:
#ifdef RC_NATIVE_S6
  friend struct S6Limits;
#endif
#ifdef RC_NATIVE_S4
  friend struct settings::S4Locks;
#endif
  settings::CalibrationJournal vehicle_,imu_;
  using Job=RamJob;
  enum class Load {Fresh,InProgress,Complete,Closed};
  Load load_{Load::Fresh}; CalibrationContext supplied_{};
  const std::uint64_t incarnation_; std::uint64_t generation_{};
  bool exhausted_{}; unsigned phase_{}; Transition transition_{};
  struct Reading {
    ReadOrigin origin{}; CommitHandle handle{}; std::uint64_t load_generation{};
    settings::Blob record; std::optional<Slot> slot; std::optional<std::uint32_t> revision;
    bool clear_required{},clear_verified{};
  } read_;
  void advance(Transition);
  void remember(ReadOrigin,bool);
  RamFacts facts_locked(const settings::ImuRamGuard&) const;
  settings::CalibrationJournal* journal(CalibrationKind);
  const settings::CalibrationJournal* journal(CalibrationKind) const;
  mutable std::mutex mutex_;
  Job job_{Job::None}; CalibrationKind kind_{CalibrationKind::Vehicle};
  CommitHandle inner_{}; CommitResult result_{}; std::uint32_t seq_{};
  std::optional<std::uint32_t> revision_{};
  Result<CommitHandle> begin(Job,CalibrationKind,CommitHandle);
  void uncertain();
};
} // namespace rc::car
