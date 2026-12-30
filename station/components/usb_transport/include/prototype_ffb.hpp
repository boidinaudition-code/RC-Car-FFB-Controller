#pragma once

// The prototype is a different image from all bench / fault injection builds.
#if !defined(RC_PROTOTYPE) || !defined(RC_FFB_PREFLIGHT) || defined(RC_FFB_FAKE_MOTOR) || \
    defined(G29_FFB_SUPERVISED_V1) || defined(G29_FFB_SUPERVISED_V2) || \
    defined(G29_FFB_SUPERVISED_V3) || defined(G29_FFB_SUPERVISED_V4) || \
    defined(G29_FFB_DRIVE_V5) || defined(G29_RAMP_QUAL) || defined(G29_RAMP24_V2) || \
    defined(RC_G29_LED_SILENCE) || defined(RC_G29_WD24) || defined(RC_G29_WATCHDOG)
#error "Prototype FFB requires preflight and excludes bench profiles"
#endif
#include <array>
#include <atomic>
#include <cstdint>

namespace rc::usb::proto {
#if defined(RC_FFB_QUALIFIED) && RC_FFB_QUALIFIED
inline constexpr bool qualified=true;
#else
inline constexpr bool qualified=false;
#endif
// Standalone V8 uses a native, position-dependent spring.
#if defined(RC_IMU_SPRING_V8) && RC_IMU_SPRING_V8 && defined(RC_PEDALS_BENCH)
inline constexpr bool spring_enabled=true;
#else
inline constexpr bool spring_enabled=qualified;
#endif
#if defined(RC_IMU_SPRING_V8) && RC_IMU_SPRING_V8 && defined(RC_PEDALS_BENCH)
inline constexpr int max_permille=1000;
#else
inline constexpr int max_permille=50;
#endif
inline constexpr unsigned lease_ms=40;
inline std::atomic<unsigned> usb_cycles{};
inline std::atomic<unsigned> generation{1};

// Urgent cancellation never needs the profile mutex, the mailbox or USB.
inline void revoke() { ++generation; }

struct Lease {
  unsigned token{}, epoch{};
  std::uint32_t sent_ms{}, rx_ms{}, hid_ms{};
  int center{}, command{}; // command positive to the left, raw increases to the right
  bool current(unsigned usb_epoch) const {
    return spring_enabled && token && token==generation.load() && epoch && epoch==usb_epoch;
  }
  bool valid(std::uint32_t now) const {
    return center>=29768 && center<=35768 && command>=-max_permille && command<=max_permille &&
           now-sent_ms<lease_ms && now-hid_ms<lease_ms && now-rx_ms<150;
  }
};

// One station writer, one USB reader and no waiting on the other core. Odd
// sequence means a write is in progress. Every field is atomic so that even a
// discarded read has defined behaviour. A collision never extends a lease.
class Mailbox {
 public:
  void publish(const Lease& value) {
    const unsigned seq=sequence_.load();
    sequence_=seq+1;
    token_=value.token;
    epoch_=value.epoch;
    sent_=value.sent_ms;
    rx_=value.rx_ms;
    hid_=value.hid_ms;
    center_=value.center;
    command_=value.command;
    sequence_=seq+2;
  }
  void read(Lease& last) const {
    const unsigned seq=sequence_.load();
    if (seq&1) return;
    const Lease candidate{token_.load(),epoch_.load(),sent_.load(),rx_.load(),
                          hid_.load(),center_.load(),command_.load()};
    if (seq==sequence_.load()) last=candidate;
  }
 private:
  std::atomic<unsigned> sequence_{},token_{},epoch_{};
  std::atomic<std::uint32_t> sent_{},rx_{},hid_{};
  std::atomic<int> center_{},command_{};
};
inline Mailbox mailbox{};

inline bool stop_button(const std::uint8_t* p) {
  // G29 button word begins after the four D-pad bits. Square, Share, PS.
  return (p[0]&0x20) || (p[1]&0x10) || (p[3]&0x10);
}
inline int raw(const std::uint8_t* p) { return int(p[4]) | int(p[5])<<8; }

// Only a restoring component survives. There is no offset or constant command.
// Round down to the protocol's 8-bit clip. Keep one 11-bit centre cell quiet.
inline unsigned clip(int command,int center,int position) {
  if (command < -max_permille || command > max_permille || center<29768 || center>35768 ||
      position<0 || position>65535 || (command>0 ? position<=center+32 : position>=center-32))
    return 0;
  const unsigned scaled=unsigned(command<0 ? -command : command)*255/1000;
  // A small positive setting (e.g. 5% of 5%) gets the first digital step.
  return command && !scaled ? 1u : scaled;
}
using Packet=std::array<std::uint8_t,7>;
inline Packet packet(const Lease& lease,int position,bool refresh) {
  const unsigned limit=clip(lease.command,lease.center,position);
  if (!limit) return {0x13};
  const unsigned d=unsigned(lease.center)>>5;
  // Symmetric high-resolution spring. Vary both the slope and the clip:
  // a change in clip alone is imperceptible below saturation.
  const unsigned k=15*limit/255; // V5.3 native mapping. K=0 is not STOP.
  return {std::uint8_t(refresh?0x1c:0x11),0x0b,std::uint8_t(d>>3),std::uint8_t(d>>3),
          std::uint8_t(k*17),std::uint8_t((d&7)*34),std::uint8_t(limit)};
}
} // namespace rc::usb::proto
