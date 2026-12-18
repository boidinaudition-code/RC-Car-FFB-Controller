#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace rc::usb {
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
};
} // namespace rc::usb
