#include "imu/imu.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
using namespace rc::imu;
namespace c = rc::contracts;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; std::exit(1); } } while (false)

// Synthetic signed mounting, raw-frame biases and exact nominal acquisition clock.
constexpr Transform kMount{0,-1,0,1,0,0,0,0,1};
constexpr std::array<std::int32_t,3> kAccelBias{100000,-80000,40000};
constexpr std::array<std::int32_t,3> kGyroBias{1000,-2000,3000};
constexpr unsigned kOdr = 208;
constexpr unsigned kFlatLast = 3*kOdr;
constexpr unsigned kWarmSamples = 42;
constexpr std::uint64_t kTxPeriodUs = 20000;

RawSample sample(unsigned seq, Vec f = {0,0,kGravity}, double yaw_rad_s = 0) {
  const Vec raw_accel{f[1]+kAccelBias[0]/1e6,-f[0]+kAccelBias[1]/1e6,f[2]+kAccelBias[2]/1e6};
  const Vec raw_gyro{kGyroBias[0]/1e6,kGyroBias[1]/1e6,yaw_rad_s+kGyroBias[2]/1e6};
  return {raw_accel,raw_gyro,1000000+std::uint64_t{seq}*1000000/kOdr,seq,true,true,true};
}

void start_flat(Pipeline& p, unsigned first) {
  for (unsigned i = first; i < first+kFlatLast; ++i) CHECK(!p.initialize_flat(sample(i)));
  CHECK(p.initialize_flat(sample(first+kFlatLast)));
  CHECK(p.attitude_initialized());
}

void warm(Pipeline& p, unsigned last_flat) {
  for (unsigned i = 1; i < kWarmSamples; ++i) {
    CHECK(!p.process(sample(last_flat+i)));
    const auto reading = p.reading(sample(last_flat+i).acquired_us);
    CHECK(!reading.sample.valid && reading.error == Error::Warmup);
  }
  CHECK(p.process(sample(last_flat+kWarmSamples)));
}

void configure(Pipeline& p) {
  c::ImuCalibrationV1 rec{};
  rec.transform = kMount;
  rec.accel_bias_um_s2 = kAccelBias;
  rec.gyro_bias_urad_s = kGyroBias;
  c::CalibrationContext context{};
  context.identity_attested = true;
  context.attested_transform = kMount;
  CHECK(p.calibration(rec,context));
  CHECK(!p.reading(sample(0).acquired_us).sample.valid);
}

void yaw_at_50_hz(Vec lever_m, double yaw_rad_s) {
  Pipeline p;
  configure(p);
  start_flat(p,0);
  warm(p,kFlatLast);

  // Rigid body at constant yaw about a fixed origin: omega x (omega x r).
  // No tangential term (alpha = 0). Gravity remains along vehicle +Z.
  const double ax = -yaw_rad_s*yaw_rad_s*lever_m[0];
  const double ay = -yaw_rad_s*yaw_rad_s*lever_m[1];
  unsigned seq = kFlatLast+kWarmSamples;
  const auto start_us = sample(seq).acquired_us;
  unsigned checked = 0;
  for (unsigned tick = 1; tick <= 100; ++tick) {
    const auto tx_us = start_us + tick*kTxPeriodUs;
    while (sample(seq+1).acquired_us <= tx_us) CHECK(p.process(sample(++seq,{ax,ay,kGravity},yaw_rad_s)));
    const auto out = p.reading(tx_us);
    const auto measured = sample(seq);
    CHECK(out.sample.valid && out.sample.sample_seq == seq);
    CHECK(out.sample.sampled_ms == measured.acquired_us/1000);
    CHECK(out.age_ms == (tx_us-measured.acquired_us)/1000);
    // Observe the settled low-pass output, not the unfiltered step edge.
    if (tick <= 50) continue;
    CHECK(std::abs(out.sample.ax_m_s2-ax) < 1e-5);
    CHECK(std::abs(out.sample.ay_m_s2-ay) < 1e-5);
    CHECK(std::abs(out.sample.az_m_s2) < 1e-5);
    CHECK(std::abs(out.sample.gz_rad_s-yaw_rad_s) < 1e-5);
    ++checked;
  }
  CHECK(checked == 50);
  std::cout << "yaw=" << yaw_rad_s << " r=(" << lever_m[0] << ',' << lever_m[1]
            << ") expected ax/ay=" << ax << '/' << ay << " at 50 Hz PASS\n";
}

void anti_alias_before_50_hz() {
  Pipeline p;
  configure(p);
  start_flat(p,0);
  warm(p,kFlatLast);
  unsigned seq = kFlatLast+kWarmSamples;
  const unsigned first = seq;
  const auto start_us = sample(first).acquired_us;
  double energy = 0;
  for (unsigned tick = 1; tick <= 150; ++tick) {
    const auto tx_us = start_us + tick*kTxPeriodUs;
    while (sample(seq+1).acquired_us <= tx_us) {
      ++seq;
      const double yaw = std::sin(2*kPi*40*(seq-first)/kOdr);
      CHECK(p.process(sample(seq,{0,0,kGravity},yaw)));
    }
    const auto out = p.reading(tx_us);
    CHECK(out.sample.valid);
    if (tick > 50) energy += out.sample.gz_rad_s*out.sample.gz_rad_s;
  }
  // Unit 40 Hz input would alias to 10 Hz at TX. Compare its residual
  // amplitude with the 208 Hz filter response, allowing for ZOH timing.
  const double db = 10*std::log10(energy/50);
  CHECK(std::abs(db-(-46.076)) < 0.5);
  std::cout << "40 Hz gyro at 50 Hz TX: residual " << db << " dB PASS\n";
}

void fault_and_recovery(Error fault) {
  Pipeline p;
  configure(p);
  start_flat(p,0);
  warm(p,kFlatLast);
  unsigned seq = kFlatLast+kWarmSamples;
  const auto last_us = sample(seq).acquired_us;
  CHECK(p.reading(last_us+14999).sample.valid);
  if (fault == Error::Stale) {
    const auto stale = p.reading(last_us+15000);
    CHECK(!stale.sample.valid && stale.error == fault);
  } else {
    auto bad = sample(++seq);
    if (fault == Error::Gap) ++bad.sequence; // missing FIFO sample, nominal dt
    if (fault == Error::Saturation) bad.accel[0] = 0.98*16*kGravity;
    CHECK(!p.process(bad));
    const auto invalid = p.reading(bad.acquired_us);
    CHECK(!invalid.sample.valid && invalid.error == fault);
    CHECK(!diagnostic(p,bad.acquired_us,0).wire_values);
  }
  CHECK(!p.attitude_initialized());
  CHECK(!p.process(sample(++seq))); // healthy sample alone must not resurrect validity
  CHECK(!p.reading(sample(seq).acquired_us).sample.valid);
  start_flat(p,++seq);
  warm(p,seq+kFlatLast);
  const auto recovered = p.reading(sample(seq+kFlatLast+kWarmSamples).acquired_us);
  CHECK(recovered.sample.valid && recovered.error == Error::None);
  CHECK(std::abs(recovered.sample.ax_m_s2) < 1e-6 && std::abs(recovered.sample.gz_rad_s) < 1e-6);
}
} // namespace

int main() {
  // Purely fictitious offsets, not vehicle measurements (44 mm is RX spacing).
  yaw_at_50_hz({},2);
  yaw_at_50_hz({0.18,-0.07,0.02},2);
  yaw_at_50_hz({0.18,-0.07,0.02},-2);
  anti_alias_before_50_hz();
  for (auto fault : {Error::Gap,Error::Saturation,Error::Stale}) fault_and_recovery(fault);
  std::cout << "gap, saturation and stale invalidate until flat reinitialization and warm-up PASS\n";
}
