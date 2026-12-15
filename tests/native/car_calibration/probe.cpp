// Sonde PC uniquement : vrai store historique, fichiers POSIX, identité synthétique.
#include "car_calibration_store.hpp"
#include <cassert>
#include <cerrno>
#include <filesystem>
#include <iostream>
#include <string>
#include <fcntl.h>
#include <unistd.h>
using namespace rc::contracts;
using namespace rc::car;
namespace s = rc::settings;
struct FileIo final : s::BlobIo {
  std::filesystem::path root;
  unsigned reads{}, writes{}, commits{};
  bool ambiguous_commit{};
  explicit FileIo(std::filesystem::path p):root(std::move(p)) { std::filesystem::create_directories(root); }
  s::IoRead read(const char* key, MutableBytes b) override {
    ++reads; assert(CarBlobIo::allowed_key(key));
    const int fd=::open((root/key).c_str(),O_RDONLY);
    if(fd<0) return {errno==ENOENT?s::IoStatus::Absent:s::IoStatus::Error,0};
    const auto n=::read(fd,b.data,b.size); ::close(fd);
    return {n<0?s::IoStatus::Error:s::IoStatus::Ok,n<0?0:static_cast<std::size_t>(n)};
  }
  bool write(const char* key, Bytes b) override {
    ++writes; assert(CarBlobIo::allowed_key(key));
    const int fd=::open((root/key).c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);
    if(fd<0) return false;
    const bool ok=::write(fd,b.data,b.size)==static_cast<ssize_t>(b.size) && ::fsync(fd)==0;
    ::close(fd); return ok;
  }
  bool commit() override {
    ++commits; const int fd=::open(root.c_str(),O_RDONLY|O_DIRECTORY); assert(fd>=0);
    const bool ok=::fsync(fd)==0; ::close(fd);
    // Injection : octets synchronisés, mais résultat ambigu pour le propriétaire.
    return ok && !ambiguous_commit;
  }
};
CalibrationContext context() {
  CalibrationContext c{}; c.identity_attested=true; c.current_identity.bytes.fill(1);
  c.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1}; return c;
}
s::Blob record(std::uint32_t rev) {
  ImuCalibrationV1 p{}; p.hardware=context().current_identity; p.transform=*context().attested_transform;
  s::Blob b{}; s::CalibrationV1 codec;
  auto r=codec.encode_calibration({CalibrationKind::Imu,rev,p},context(),{b.bytes.data(),b.bytes.size()});
  assert(r.value); b.size=*r.value; return b;
}
void finish(CarCalibrationStore& store,CommitHandle h) {
  for(int n=0;n<12 && store.poll(h).state==CommitState::Pending;++n) store.work();
  assert(store.poll(h).state==CommitState::Verified);
}
int main(int argc,char** argv) {
  assert(argc==2); FileIo io(argv[1]);
  CarCalibrationStore store(io); store.load(context(),context());
  assert(io.reads==6 && store.config_check(CalibrationKind::Imu).validity==RecordValidity::Absent);
  auto b=record(1); auto h=store.request_commit(CalibrationKind::Imu,b.view()); assert(h.value);
  const auto initial_reads=io.reads; assert(store.poll(*h.value).state==CommitState::Pending);
  assert(io.reads==initial_reads); finish(store,*h.value);
  assert(io.reads==7 && io.writes==1 && io.commits==1);
  CarCalibrationStore loaded(io); auto before=io.reads; loaded.load(context(),context());
  assert(io.reads==before+6 && loaded.config_check(CalibrationKind::Imu).revision==1);
  std::cout<<"READ_EFFECTIVE: load=6 file reads; rev1 Valid; write/commit/read verified\n";
  // Modifier le support après load : config_check n'est pas une nouvelle lecture.
  const auto good=record(1); auto bad=good; bad.bytes[15]^=1;
  assert(io.write("imu_a",bad.view()) && io.commit()); before=io.reads;
  assert(loaded.config_check(CalibrationKind::Imu).validity==RecordValidity::Valid);
  assert(loaded.config_check(CalibrationKind::Imu).revision==1 && io.reads==before);
  CarCalibrationStore corrupt(io); corrupt.load(context(),context());
  assert(corrupt.config_check(CalibrationKind::Imu).validity==RecordValidity::Invalid);
  std::cout<<"CACHE_ONLY: config_check rev1 Valid, zero reads after file corruption; fresh load Invalid\n";
  assert(io.write("imu_a",good.view()) && io.commit());
  CarCalibrationStore cut(io); cut.load(context(),context()); b=record(2);
  h=cut.request_commit(CalibrationKind::Imu,b.view()); assert(h.value);
  cut.work(); assert(cut.poll(*h.value).state==CommitState::Pending);
  io.ambiguous_commit=true; cut.work();
  assert(cut.poll(*h.value).state==CommitState::Uncertain);
  assert(cut.config_check(CalibrationKind::Imu).validity==RecordValidity::Uncertain);
  assert(!cut.request_commit(CalibrationKind::Imu,record(3).view()).value);
  before=io.reads; cut.work(); assert(io.reads==before);
  FileIo restarted_io(argv[1]); CarCalibrationStore restarted(restarted_io);
  restarted.load(context(),context());
  assert(restarted.config_check(CalibrationKind::Imu).validity==RecordValidity::Valid);
  assert(restarted.config_check(CalibrationKind::Imu).revision==2);
  assert(cut.poll(*h.value).state==CommitState::Uncertain);
  std::cout<<"CUT_MODEL: fsync then injected commit failure => live Uncertain, retry refused; reconstructed owner reads rev2 Valid; old handle stays Uncertain\n";
  CarBlobIo nvs; assert(!nvs.open()); CarCalibrationStore unavailable(nvs); unavailable.load(context(),context());
  assert(unavailable.config_check(CalibrationKind::Imu).validity==RecordValidity::Uncertain);
  std::cout<<"NVS_NATIVE: open=false, real CarBlobIo => Uncertain, not Absent; no NVS or physical cut claimed\n";
}
