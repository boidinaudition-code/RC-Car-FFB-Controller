#pragma once
#include "settings/storage.hpp"

namespace rc::car {
// The validated local file is the sole source of permission to provision.
// Reading an old slot on its own cannot authorize the vehicle.
inline contracts::VehicleCalibrationV1 sync_vehicle(settings::BlobIo& io,
        const contracts::CalibrationContext& context,
        const contracts::VehicleCalibrationV1& vehicle, std::uint32_t revision) {
    using namespace contracts;
    if (!revision || vehicle.brake_mode != BrakeMode::NeutralOnly) return {};
    constexpr auto kind = CalibrationKind::Vehicle;
    settings::Blob target{};
    const auto n = settings::CalibrationV1{}.encode_calibration(
        CalibrationRecord{kind, revision, vehicle}, context,
        {target.bytes.data(), target.bytes.size()});
    if (!n.value) return {};
    target.size = *n.value;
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
}
}
