#include "proto_vehicle.hpp"
#include "proto_vehicle_store.hpp"
#include "car_calibration_store.hpp"

namespace rc::car {
VehicleCalibrationV1 load_vehicle() {
#ifndef RC_CAR_REVISION
    // Even an older valid record is not an actuator authorization.
    return {};
#else
    const auto context = vehicle_context();
    const VehicleCalibrationV1 vehicle{
        vehicle_identity(), RC_CAR_SERVO_US, RC_CAR_ESC_US, 0xffff,
        BrakeMode::NeutralOnly, RC_CAR_CAP_PCT, 50
    };
    CarBlobIo io;
    if (!io.open()) return {};
    return sync_vehicle(io, context, vehicle, RC_CAR_REVISION);
#endif
}
}
