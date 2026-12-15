#pragma once
#include "settings/storage.hpp"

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
 private:
  settings::CalibrationJournal vehicle_,imu_;
  enum class Job { None, Record, Clear, Invalidate };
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
