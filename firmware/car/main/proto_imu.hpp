#pragma once

#include "contracts/types.hpp"
#include <optional>

namespace rc::car {
// Call once after nvs_flash_init(). Success only means that the worker started.
bool imu_start();

// From the car control loop, never an ESP-NOW callback. No I2C/NVS work here.
// Refresh the session and the independent isolation checks on EVERY iteration.
void imu_interlock(contracts::SessionIdentity session, bool isolated_and_healthy);
bool imu_request(const contracts::ImuCalRequest& request);
std::optional<contracts::ImuCalStatus> imu_status();
bool imu_sampling();
bool imu_busy(); // Excludes ARM/RUN until the tuple changes after a BEGIN.
bool imu_telemetry(contracts::Telemetry& telemetry);
} // namespace rc::car
