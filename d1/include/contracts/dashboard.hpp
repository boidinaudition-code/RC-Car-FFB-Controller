#pragma once
#include <cstdint>

namespace rc::contracts {
enum class Screen : std::uint8_t {
  Offline, Drive, GearConfirmed, GearPending, GearPedals, GearNeutral,
  Profile, ProfilePedals, GainUp, GainDown, Settings, Saved, Diagnostic, HoldDiag,
  Wheel, Centering, CenterStopped, Car, Imu, Neutral, Ready, HoldFfb, HoldArm,
  Arming, Stop, Lost, Usb, FfbLost, NoImu, Fault, SaveError, GearBusy, Wait,
  ZeroGain, GearDisabled, Count
};
enum class Power : std::uint8_t { Disarmed, Armed, Arming, Stop, Fault };
enum class Force : std::uint8_t { Off, Ready, On };
enum class Cut : std::uint8_t { None, PS, Share, Square, Stop, Usb, Link, Imu, Ffb, Other };
enum class Gear : std::uint8_t { Unknown, Forward, Reverse };
struct Dashboard {
  Screen screen{};
  Power power{};
  Force force{};
  Gear gear{}, requested{};
  Cut last_cut{};
  std::uint8_t profile{1}, gain{}, gas{}, brake{}, progress{}, row{}, draft{};
  std::int8_t command{}; // % positif vers la gauche
  bool edit{};
  std::uint8_t center{}, damping{}, lateral{}, yaw{}, road{};
  static constexpr std::int16_t invalid=-32768;
  std::int16_t roll{invalid}, yaw_rate{invalid}, angle{invalid}; // dixièmes ° ou °/s
  std::uint16_t steer_us{65535}, esc_us{65535}, age_ms{65535};
};
}  // namespace rc::contracts
