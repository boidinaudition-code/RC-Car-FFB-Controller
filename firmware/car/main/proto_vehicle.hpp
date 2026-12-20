#pragma once
#include "contracts/ports.hpp"

#if defined(RC_HAS_LOCAL_PAIRING) && __has_include("rc_car_local.hpp")
#include "rc_car_local.hpp"
#endif
#ifndef CAR_IMU_ADDRESS
#define CAR_IMU_ADDRESS 0x6a
#endif
#ifndef RC_IMU_AXES
#define RC_IMU_AXES ""
#endif

namespace rc::car {
inline contracts::Fingerprint vehicle_identity() {
#ifdef RC_CAR_IDENTITY
    return RC_CAR_IDENTITY;
#else
    return {};
#endif
}
inline contracts::CalibrationContext vehicle_context() {
    contracts::CalibrationContext context{};
    context.current_identity = vehicle_identity();
    context.identity_attested = context.current_identity.bytes != contracts::Fingerprint{}.bytes;
    return context;
}
// Boot only. An absent, unverified or obsolete profile never drives a pin.
contracts::VehicleCalibrationV1 load_vehicle();
}
