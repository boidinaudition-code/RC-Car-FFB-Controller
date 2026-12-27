#pragma once
#include "wire/codec.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

// Pas de DTO commun aux deux firmwares. Horloge virtuelle en ms.
namespace bench {
using Datagram = std::vector<std::uint8_t>;
void start_car();
void tick_car(unsigned ms);
void to_car(Datagram);
void to_station(Datagram);
void finish_car();
// Laisser le temps d'un premier STOP sur défaut NC puis d'un nouveau HELLO.
constexpr unsigned kLoadStart = 900, kCut = 6500, kResume = 7350;
constexpr bool load(unsigned t) { return t > kLoadStart && t <= kLoadStart + 4000; }
constexpr bool blackout(unsigned t) { return t >= kCut && t < kResume; }
constexpr unsigned kStop = 5050, kDisarm = 5750, kOpen = 8800, kClose = 9050, kEnd = 11500;
}

// Compilé deux fois, dans les espaces de noms propres à chaque lot.
namespace rc::check {
using namespace contracts;
constexpr auto required = unsigned(Fault::ImuInvalid) | unsigned(Fault::ConfigInvalid) | unsigned(Fault::PwmUnsafe);
inline void safe(const Telemetry& t) {
    assert(t.state == State::Failsafe && (t.fault_mask & required) == required);
    assert(!(t.fault_mask & unsigned(Fault::InternalFault)));
    assert(!t.validity && !t.local_accel_cap_pct && t.imu_age_ms == 0xffff);
    assert(!t.ax && !t.ay && !t.az && !t.gx && !t.gy && !t.gz);
    assert(t.steering_pwm_us == 0xffff && t.esc_pwm_us == 0xffff);
    assert(t.rssi == -128 && t.battery_mv == 0xffff);
}
inline RadioFrame canonical(const bench::Datagram& bytes, Direction dir) {
    wire::Codec codec;
    auto f = codec.decode_radio({bytes.data(), bytes.size()}, dir);
    assert(f.value);
    std::array<std::uint8_t, kMaxDecodedBytes> out{};
    auto n = codec.encode_radio(*f.value, dir, {out.data(), out.size()});
    assert(n.value == bytes.size() && std::equal(bytes.begin(), bytes.end(), out.begin()));
    const auto type = f.value->header.type;
    if (dir == Direction::StationToCar) {
        if (type == RadioType::Command) {
            const auto c = std::get<Command>(f.value->payload);
            assert(!c.steering && !c.accelerator && !c.brake);
            assert(!c.flags || c.flags == kCommandStop || c.flags == kCommandDisarm);
        } else assert(type == RadioType::Hello || type == RadioType::Confirm);
    } else if (type == RadioType::Telemetry) safe(std::get<Telemetry>(f.value->payload));
    else assert(type == RadioType::Offer);
    return *f.value;
}
}
