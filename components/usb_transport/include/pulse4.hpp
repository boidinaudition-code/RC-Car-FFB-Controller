#pragma once
#include <cstdint>
namespace rc::usb {
struct Pulse4 {
  enum Phase { Idle, Ready, Before, Playing, Stopping, After, Done, Abort };
  Phase phase=Idle;
  unsigned epoch{}, prepared{}, begin{}, last{}, sent{}, stop_ms{}, ack_ms{}, baseline{};
  unsigned pre{}, samples{}, post{}, gap{};
  int center{}, origin{}, low{}, high{}, sign{};
  bool played{}, play_ack{}, stop_ack{}, cancelled{};
  bool active() const { return phase>=Ready && phase<=After; }
  bool collecting() const { return phase>=Before && phase<=After; }
  const char* name() const {
    constexpr const char* labels[]={"idle","ready","before","playing","stopping","after","done","abort"};
    return labels[phase];
  }
};
}
