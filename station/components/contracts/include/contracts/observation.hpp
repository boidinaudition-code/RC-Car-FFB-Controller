#pragma once
#include <cstdint>

namespace rc::contracts {
// Passive host slice. Never reinterpret historical telemetry flags as a diagnosis.
enum class ImuNotice : std::uint8_t { Unknown, SensorFault, CalibrationRequired };
struct ObservationProbe { std::uint8_t version{1}; std::uint32_t token{}; };
struct RadioProbe : ObservationProbe { std::uint64_t cyd_epoch{}; };
// v2 carries the car's decision rather than asking either receiver to decide.
struct CarNotice { std::uint8_t version{2}; std::uint64_t cyd_epoch{};
  std::uint32_t token{}, generation{}; ImuNotice notice{}; };
struct ScreenNotice { std::uint8_t version{2}; std::uint32_t token{}; std::uint64_t vehicle_boot{};
  std::uint32_t generation{}, snapshot_seq{}; ImuNotice notice{}; };
}
