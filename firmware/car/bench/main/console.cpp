#include "console.hpp"
#include <cmath>
#include <cstdio>

using namespace rc::imu;
const char* bench_error(Error e) {
  switch (e) {
    case Error::None: return "ok";
    case Error::Io: return "io";
    case Error::Timeout: return "timeout";
    case Error::Identity: return "identity";
    case Error::Configuration: return "configuration";
    case Error::Stale: return "stale";
    case Error::Saturation: return "saturation";
    default: return "unexpected";
  }
}
namespace {
// DS12814: OUTX_L_G followed by OUTX_L_A; BDU and IF_INC set by configure().
Error output_registers(I2c& bus, uint8_t (&words)[2][6]) {
  auto e = bus.read(0x22, words[0], 6, 1);
  return e == Error::None ? bus.read(0x28, words[1], 6, 1) : e;
}
int signed_word(const uint8_t* b) {
  const int value = b[0] + 256 * b[1];
  return value >= 32768 ? value - 65536 : value;
}
}
void run_imu_bench(I2c& bus, unsigned address, int64_t (*now_us)(), void (*delay_ms)(unsigned), BenchSample publish) {
  Lsm6dsox sensor(bus);
  auto e = sensor.configure();
  std::printf("bench probe addr=0x%02x who_am_i=", address);
  if (sensor.identity()) std::printf("0x%02x", unsigned(*sensor.identity()));
  else std::printf("unknown");
  std::printf(" result=%s sample=none\n", bench_error(e));
  if (e != Error::None) return;

  // No FIFO timing backend here. Stop batching; only observe output registers.
  e = bus.write(0x0a, 0, 1);
  uint8_t mode = 0xff;
  if (e == Error::None) e = bus.read(0x0a, &mode, 1, 1);
  if (e == Error::None && mode != 0) e = Error::Configuration;
  while (e == Error::None) {
    uint8_t words[2][6]{};
    const auto start = now_us();
    e = output_registers(bus, words); // discard any previously latched outputs
    if (e != Error::None) break;
    delay_ms(10);
    uint8_t status = 0;
    e = bus.read(0x1e, &status, 1, 1);
    if (e != Error::None) break;
    if ((status & 3) != 3) e = Error::Stale; // require BOTH new-data bits
    else e = output_registers(bus, words);
    if (e != Error::None && e != Error::Stale) break;
    Vec gyro{}, accel{};
    if (e == Error::None) {
      for (unsigned i = 0; i < 3; ++i) {
        const int g = signed_word(words[0] + 2*i), a = signed_word(words[1] + 2*i);
        if (std::abs(g) >= 0.98*32768 || std::abs(a) >= 0.98*32768) e = Error::Saturation;
        gyro[i] = g * 0.070 * kPi / 180;
        accel[i] = a * 0.000488 * kGravity;
        // Same physical limits as sample_error(), without claiming FIFO timing.
        if (std::abs(gyro[i]) >= 0.98*2000*kPi/180 || std::abs(accel[i]) >= 0.98*16*kGravity)
          e = Error::Saturation;
      }
      if (now_us() - start >= 50000) e = Error::Stale;
    }
    if (publish) publish(start, e == Error::None ? &accel : nullptr, e == Error::None ? &gyro : nullptr);
    else if (e == Error::None)
      std::printf("bench accel_m_s2=%.5f,%.5f,%.5f gyro_rad_s=%.5f,%.5f,%.5f\n",
                  accel[0], accel[1], accel[2], gyro[0], gyro[1], gyro[2]);
    else std::printf("bench error=%s sample=none\n", bench_error(e));
    delay_ms(200);
    e = Error::None;
  }
  std::printf("bench stopped error=%s sample=none\n", bench_error(e));
}
