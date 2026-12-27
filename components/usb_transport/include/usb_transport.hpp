#pragma once
#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string_view>

namespace rc::usb {
inline constexpr int kG29BenchCenterRaw=31122; // horizontal mesuré sur le banc
// Qualification FFB isolée : unités protocole, jamais des Nm.
struct BenchSpring {
  int center=kG29BenchCenterRaw;
  unsigned gain=30, strength=25, damping=0;
  bool valid() const {
    return center>=29768 && center<=35768 && gain<=100 && strength<=100 && damping<=100;
  }
};
inline constexpr int kFfbBenchMaxLevel=6; // <= 5 % de la pleine échelle (127)
inline constexpr int kFfbBenchPrepare=100;
inline constexpr int kFfbBenchCenterPositive=101;
inline constexpr int kFfbBenchCenterNegative=-101;
inline constexpr int kFfbBenchNoRequest=99;
// No independently qualified cutoff or spring polarity on the physical board.
#if defined(RC_FFB_FAKE_MOTOR) && defined(ESP_PLATFORM)
#error "Fake motor permissions are forbidden on hardware"
#endif
#ifdef G29_FFB_SUPERVISED_V1
#if !defined(RC_FFB_PREFLIGHT) || defined(RC_G29_WATCHDOG) || defined(RC_FFB_FAKE_MOTOR) || defined(G29_RAMP_QUAL) || defined(RC_G29_LED_SILENCE) || defined(RC_G29_WD24)
#error "Passive supervision excludes all motor, ramp and probe profiles"
#endif
#endif
#ifdef RC_G29_WATCHDOG
#if defined(RC_FFB_FAKE_MOTOR) || !defined(RC_FFB_PREFLIGHT)
#error "Watchdog requires passive preflight"
#endif
inline constexpr int kWdShort=150, kWdLong=200, kWdRefresh=201;
#ifdef G29_RAMP_QUAL
inline constexpr int kRampPlus=220,kRampMinus=221;
inline constexpr unsigned kWdObserveMs=120;
#ifdef G29_RAMP24
inline constexpr int kRampCheck=222;
inline constexpr int ramp_command(std::string_view line) {
  return line=="ramp24_prepare" ? kRampCheck :
         line=="ramp24_run + CONFIRM" ? kRampPlus :
         line=="ramp24_run - CONFIRM" ? kRampMinus : kFfbBenchNoRequest;
}
#else
inline constexpr int ramp_command(std::string_view line) {
  return line=="ramp_run + 24V_OFF" ? kRampPlus :
         line=="ramp_run - 24V_OFF" ? kRampMinus : kFfbBenchNoRequest;
}
#endif
// Classic 3.2.10, F0 only. Four steps of one unit, T=10 loops.
// The two directions are protocol signs, not physical wheel directions.
inline constexpr std::array<std::uint8_t,7> ramp_plus{0x11,9,132,128,1,0xa1,0};
inline constexpr std::array<std::uint8_t,7> ramp_minus{0x11,9,128,124,0,0xa1,0};
#elif defined(RC_G29_LED_SILENCE)
inline constexpr int kLedControl=210,kLed200=211,kLed500=212;
inline constexpr unsigned kWdObserveMs=3000;
inline constexpr int led_command(std::string_view line) {
  return line=="led_run 0 24V_OFF" ? kLedControl :
         line=="led_run 200 24V_OFF" ? kLed200 :
         line=="led_run 500 24V_OFF" ? kLed500 : kFfbBenchNoRequest;
}
#elif defined(RC_G29_WD24)
inline constexpr int kWdRefresh500=202;
inline constexpr unsigned kWdObserveMs=3000;
inline constexpr int wd24_command(std::string_view line) {
  return line=="wd24_run 200 CONFIRM" ? kWdRefresh :
         line=="wd24_run 500 CONFIRM" ? kWdRefresh500 : kFfbBenchNoRequest;
}
#else
inline constexpr unsigned kWdObserveMs=1000;
#endif
#ifdef G29_RAMP24_V2
// One actual position per 10 ms bin. Timestamps are host callback times.
// The first ten slots are a rolling history until the RAMP submission.
struct RampCapture {
  struct Point { std::uint16_t ms{}, raw{}; };
  std::array<Point,42> points{};
  std::uint64_t valid{};
  std::uint32_t base{}, start{}, last{}, next{};
  unsigned before{}, during{}, after{}, gap{};
  int low{}, high{};
  bool sent{};
  void begin(std::uint32_t now) { base=next=now; }
  void trigger(std::uint32_t now) {
    sent=true; start=last=now;
    // Align history to the trigger. Keep the latest actual sample per bin.
    std::array<Point,10> history{};
    std::copy_n(points.begin(),10,history.begin());
    const auto mask=valid;
    valid=0;
    for (unsigned i=0;i<10;++i) {
      if (!(mask&(1ULL<<i))) continue;
      const unsigned age=(now-base)-history[i].ms;
      if (age>100 || !age) continue;
      const unsigned bin=(100-age)/10;
      const auto bit=1ULL<<bin;
      if (!(valid&bit)) ++before;
      else if (points[bin].ms<=age) continue;
      points[bin]={static_cast<std::uint16_t>(age),history[i].raw};
      valid|=bit;
    }
  }
  bool active(std::uint32_t now) const { return !sent || now-start<320; }
  bool due(std::uint32_t now) {
    const auto late=std::uint32_t(now-next);
    if (late>=0x80000000u) return false;
    next+=10*(late/10+1); // skip missed deadlines without a burst
    return true;
  }
  void record(std::uint32_t now, int raw, int origin) {
    const unsigned t=now-(sent?start:base);
    if (sent && t>=320) return;
    const unsigned i=sent?10+t/10:(t/10)%10;
    const auto bit=1ULL<<i;
    if (sent && t<120) {
      if (!(valid&bit)) ++during;
      gap=std::max(gap,unsigned(now-last)); last=now;
      low=std::min(low,raw-origin); high=std::max(high,raw-origin);
    } else if (sent && !(valid&bit)) ++after;
    valid|=bit;
    points[i]={static_cast<std::uint16_t>(t),static_cast<std::uint16_t>(raw)};
  }
};
#endif
struct WatchdogTrace {
  const char* result="idle";
  unsigned cycles{}, epoch{}, elapsed{};
  bool fixed_ack{}, watchdog_ack{}, cleanup_ack{};
  bool refresh{};
  unsigned stop_acks{}, max_gap_ms{};
#ifdef G29_RAMP_QUAL
  bool negative{}, ramp_ack{}, stop_ack{};
#ifdef G29_RAMP24
#ifdef G29_RAMP24_V2
  RampCapture capture{};
#endif
  bool checking{}, ready{};
  int origin{}, peak{};
  unsigned samples{}, last_sample{}, max_gap{}, stop_ms{};
#endif
#elif defined(RC_G29_LED_SILENCE)
  bool used{}, led_ack{}, suspended{};
#endif
#ifdef RC_G29_WD24
  unsigned return_epoch{}, stop_epoch{}, baseline{}, peak_delta{}, samples{};
#endif
};
#endif
inline constexpr bool ffb_bench_command_valid(int c) {
#if defined(G29_FFB_SUPERVISED_V1) || defined(RC_PROTOTYPE)
  return c==0;
#endif
#ifdef G29_RAMP_QUAL
#ifdef G29_RAMP24
  if (c==kRampCheck) return true;
#endif
  return c==0 || c==kRampPlus || c==kRampMinus;
#elif defined(RC_G29_LED_SILENCE)
  return c==0 || c==kLedControl || c==kLed200 || c==kLed500;
#elif defined(RC_G29_WD24)
  return c==0 || c==kWdRefresh || c==kWdRefresh500;
#elif defined(RC_G29_WATCHDOG)
  return c==0 || c==kWdShort || c==kWdLong || c==kWdRefresh;
#endif
#ifndef RC_FFB_FAKE_MOTOR
  return c==0 || c==kFfbBenchPrepare;
#else
  return (c>=-kFfbBenchMaxLevel && c<=kFfbBenchMaxLevel) ||
      c==kFfbBenchPrepare || c==kFfbBenchCenterPositive || c==kFfbBenchCenterNegative;
#endif
}

inline constexpr std::size_t kReportBytes=64, kDescriptorBytes=1024, kQueueSize=8;
enum class Error : std::uint8_t { None, Identity, Interface, Descriptor, Length, Io, Gone, Busy, Stale };

// PID acceptés par select_interface.
inline constexpr std::uint16_t kVendorLogitech  = 0x046d;
inline constexpr std::uint16_t kPidCompatLogitech = 0xc294; // mode compatible (G29/G27/G25/DFGT…)
inline constexpr std::uint16_t kPidG29Native      = 0xc24f; // G29 natif après bascule de mode

// bcdDevice observable sur le G29 en mode compatible (PID 0xC294).
// HYPOTHESIS : valeur à confirmer via DEV-08 capture physique.
// Source : documentation publique new-lg4ff/lgff_wheel_adapter, aucune copie GPL.
inline constexpr std::uint16_t kBcdDeviceG29Compat = 0x1350;

// États de la bascule G29 compat→natif. Défini ici pour éviter une dépendance
// de usb_diagnostic.hpp vers usb_idf_host.hpp (qui tire l'API IDF).
enum class ModeSwitchState : std::uint8_t {
  Idle, Cmd1Pending, Delay, Cmd2Pending, WaitReconnect, Done, Failed
};

struct Interface {
  std::uint8_t  number{}, endpoint{}, interval{};
  std::uint16_t packet_bytes{}, descriptor_bytes{};
  std::uint16_t vid{}, pid{};        // identity validated by select_interface
  std::uint16_t bcd_device{};        // from device descriptor (0 = unknown)
  bool          compat_mode{};       // true = C294 compat ; false = C24F native
  // Endpoint OUT – présent en mode natif et éventuellement en compat.
  bool          has_out{};
  std::uint8_t  out_endpoint{};
  std::uint16_t out_packet_bytes{};
};

// select_interface accepte C294 (compat) ET C24F (natif).
// bcd_device provient de d->bcdDevice dans le device descriptor.
// - C294 : compat_mode=true ; descriptor_bytes peut être 0 si absent.
// - C24F : compat_mode=false ; validation HID complète.
// Retourne Error::Identity si VID≠046D ou PID non supporté.
Error select_interface(std::uint16_t vid, std::uint16_t pid, std::uint16_t bcd_device,
                       const std::uint8_t* config, std::size_t size, Interface& output);

// Surcharge de compatibilité — passe bcd_device=0.
inline Error select_interface(std::uint16_t vid, std::uint16_t pid,
                               const std::uint8_t* config, std::size_t size, Interface& output) {
  return select_interface(vid, pid, 0, config, size, output);
}

struct Report {
  std::array<std::uint8_t,kReportBytes> bytes{};
  std::uint32_t epoch{}, local_ms{};
  std::size_t size{};
  bool valid{};
};
// Mono-propriétaire : tous les appels depuis la tâche USB client.
class Transport {
 public:
  // File d'événements HID pour capturer les transitions rapides (molette, D-pad, boutons).
  struct HidEvent {
    std::array<std::uint8_t, 16> data{};  // rapport HID (max 16 octets pour G29 natif)
    std::size_t size{};
    std::uint32_t timestamp_ms{};
    std::uint32_t epoch{};
  };
  static constexpr std::size_t kHidEventQueueSize = 32;

  Error attach(const Interface& interface);
  Error set_descriptor(std::uint32_t epoch, const std::uint8_t* bytes, std::size_t size);
  Error input(std::uint32_t epoch, const std::uint8_t* bytes, std::size_t size, std::uint32_t now_ms);
  void disconnect();
  void fail(Error error);
  Error capture(std::uint8_t seconds, std::uint32_t now_ms);
  void tick(std::uint32_t now_ms);
  void stop_capture();
  bool take_capture(Report& output);
  bool capturing() const { return capturing_; }
  bool capture_limit_reached() const { return captured_>=512; }
  std::size_t depth() const { return count_; }
  std::uint32_t dropped() const { return dropped_; }
  // Diagnostic : aucun chemin de sortie, même après reconnexion.
  bool try_output(const std::uint8_t*, std::size_t) const { return false; }
  bool connected() const { return connected_; }
  bool compat_mode() const { return interface_.compat_mode; }
  std::uint32_t epoch() const { return epoch_; }
  const Report& latest() const { return latest_; }
  const Interface& interface() const { return interface_; }
  Error error() const { return error_; }
  const auto& descriptor() const { return descriptor_; }
  std::size_t descriptor_size() const { return descriptor_size_; }

  // Accesseurs pour la file d'événements HID (thread-safe producteur/consommateur)
  std::uint32_t hid_dropped() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_dropped_; }
  std::uint32_t hid_received() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_received_; }
  std::uint32_t hid_consumed() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_consumed_; }
  std::uint32_t hid_max_occupancy() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_max_occupancy_; }
  std::uint32_t hid_current_occupancy() const { std::lock_guard<std::mutex> lk(hid_mutex_); return static_cast<std::uint32_t>(hid_count_); }
  std::uint32_t hid_cw_ticks() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_cw_ticks_; }
  std::uint32_t hid_ccw_ticks() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_ccw_ticks_; }
  void hid_increment_cw() { std::lock_guard<std::mutex> lk(hid_mutex_); ++hid_cw_ticks_; }
  void hid_increment_ccw() { std::lock_guard<std::mutex> lk(hid_mutex_); ++hid_ccw_ticks_; }
  bool hid_pop_event(HidEvent& out) { return pop_hid_event(out); }
  void hid_clear();
  bool hid_queue_empty() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_count_ == 0; }
  std::size_t hid_queue_size() const { std::lock_guard<std::mutex> lk(hid_mutex_); return hid_count_; }

 private:
  Interface interface_{};
  Report latest_{};
  std::array<std::uint8_t,kDescriptorBytes> descriptor_{};
  std::size_t descriptor_size_{};
  std::uint32_t epoch_{};
  bool connected_{};
  Error error_{Error::None};
  std::array<Report,kQueueSize> queue_{};
  std::size_t head_{}, count_{};
  std::uint32_t capture_start_{}, capture_duration_{}, dropped_{};
  std::uint16_t captured_{};
  bool capturing_{};

  mutable std::mutex hid_mutex_{};
  std::array<HidEvent, kHidEventQueueSize> hid_events_{};
  std::size_t hid_head_{}, hid_count_{};
  std::uint32_t hid_dropped_{};
  std::uint32_t hid_received_{};
  std::uint32_t hid_consumed_{};
  std::uint32_t hid_max_occupancy_{};
  std::uint32_t hid_cw_ticks_{};   // compteur crans horaire
  std::uint32_t hid_ccw_ticks_{};  // compteur crans antihoraire
  std::uint32_t prev_hid_buttons_{}; // etat precedent boutons pour fronts molette

  void push_hid_event(const std::uint8_t* bytes, std::size_t n, std::uint32_t now, std::uint32_t ep);
  bool pop_hid_event(HidEvent& out);
};
} // namespace rc::usb
