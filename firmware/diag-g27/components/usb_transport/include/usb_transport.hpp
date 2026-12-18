#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace rc::usb {
inline constexpr std::size_t kReportBytes=64, kDescriptorBytes=1024, kQueueSize=8;
enum class Error : std::uint8_t { None, Identity, Interface, Descriptor, Length, Io, Gone, Busy, Stale };
struct Interface {
  std::uint8_t number{}, endpoint{}, interval{};
  std::uint16_t packet_bytes{}, descriptor_bytes{};
  std::uint16_t vid{}, pid{};  // identity validated by select_interface
};
// Une seule interface HID non-boot/alt0 et un seul endpoint IN interrupt.
// Aucun numéro d'interface supposé, aucune chaîne/numéro de série exporté.
Error select_interface(std::uint16_t vid, std::uint16_t pid, const std::uint8_t* config,
                       std::size_t size, Interface& output);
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
