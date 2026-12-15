#include "settings/storage.hpp"
#include "memory_nvs.hpp"
#include <cassert>
using namespace rc::settings;
int main() {
  OrdinaryV2 codec; std::array<std::uint8_t,34> bytes{};
  OrdinaryRecordV2 old{7,defaults()}, next{8,defaults()}; next.settings.profiles[0].gain_pct=25;
  assert(codec.encode(old,{bytes.data(),bytes.size()}).value);
  test::MemoryNvs base; base.durable["ordinary_v2_a"]={bytes.begin(),bytes.end()};
  for(int boundary=0;boundary<=3;++boundary) {
    auto io=base; OrdinaryJournal store(io); store.load();
    codec.encode(next,{bytes.data(),bytes.size()});
    const auto request=store.request_commit({bytes.data(),bytes.size()}); assert(request.value);
    // La requête copie les octets et ne fait aucune I/O.
    const int before=io.operations; bytes.fill(0);
    assert(store.poll(*request.value).state==CommitState::Pending && before==io.operations);
    for(int step=0;step<boundary;++step) store.work();
    io.power_loss(); OrdinaryJournal reboot(io); reboot.load();
    auto restored=reboot.read_verified(); assert(restored.value);
    assert(restored.value->revision==(boundary>=2?8u:7u));
  }
  auto io=base; OrdinaryJournal store(io); store.load();
  codec.encode(next,{bytes.data(),bytes.size()});
  auto request=store.request_commit({bytes.data(),bytes.size()}); assert(request.value);
  assert(!store.request_commit({bytes.data(),bytes.size()}).value);
  store.work(); store.work(); assert(store.poll(*request.value).state==CommitState::Pending);
  store.work(); assert(store.poll(*request.value).state==CommitState::Verified);
  assert(store.read_verified().value->settings.profiles[0].gain_pct==25);
  // Même revision divergente : ne pas écraser le dernier valide.
  next.settings.profiles[0].gain_pct=20; codec.encode(next,{bytes.data(),bytes.size()});
  assert(!store.request_commit({bytes.data(),bytes.size()}).value);
}
