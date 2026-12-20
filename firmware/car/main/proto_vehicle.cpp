#include "proto_vehicle.hpp"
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
    constexpr auto kind = CalibrationKind::Vehicle;
    settings::Blob target{};
    const auto n = settings::CalibrationV1{}.encode_calibration(
        CalibrationRecord{kind, RC_CAR_REVISION, vehicle}, context,
        {target.bytes.data(), target.bytes.size()});
    if (!n.value) return {};
    target.size = *n.value;
    CarBlobIo io;
    if (!io.open()) return {};
    settings::DurableFlag marker(io, settings::invalidation_key(kind));
    marker.load();
    auto flag = marker.status();
    if (flag.present || !flag.verified) return {};
    settings::Journal journal(io, settings::calibration_key(kind, false),
        settings::calibration_key(kind, true), false, kind);
    journal.load(context, flag.baseline);
    auto live = journal.cached();
    if (live.value && settings::equal(target, *live.value)) return vehicle;
    // Reject conflicting same-revision settings and ambiguous/uncertain slots.
    // The operator must supply a new revision to update an existing profile.
    const auto handle = journal.request(target.view());
    if (!handle.value) return {};
    for (int i = 0; i < 3; ++i) journal.work(); // isolated boot, write/commit/read
    if (journal.poll(*handle.value).state != CommitState::Verified) return {};
    journal.load(context, flag.baseline);
    live = journal.cached();
    return live.value && settings::equal(target, *live.value) ? vehicle : VehicleCalibrationV1{};
#endif
}
}
