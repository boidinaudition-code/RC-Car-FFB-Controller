// Only the I2C register boundary and time are synthetic. No target fixtures.
#include "console.hpp"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string_view>
using namespace rc::imu;
// Registers tick only during the simulated conversion delay.
namespace {
std::string_view scenario;
int64_t now;
unsigned windows;
bool fresh_gyro, fresh_accel;
struct Finished {};
void delay(unsigned ms) {
  now += ms * 1000;
  if (ms == 10) {
    assert(!fresh_gyro && !fresh_accel);
    ++windows;
    fresh_gyro = scenario != "stalled";
    fresh_accel = true;
    if (scenario == "late") now += 40000;
  }
  else { assert(ms >= 200); if (windows >= 2 || !windows) throw Finished{}; }
}
struct Registers : I2c {
  uint8_t regs[256]{};
  Error write(uint8_t r, uint8_t v, unsigned timeout) override {
    assert(timeout == 1 && scenario != "wrong" && scenario != "absent");
    regs[r] = r == 0x12 && v == 1 ? 0 : v;
    return Error::None;
  }
  Error read(uint8_t r, uint8_t* out, size_t n, unsigned timeout) override {
    assert(timeout == 1);
    if (scenario == "absent") return Error::Io;
    if (r == 0x0f) *out = scenario == "wrong" ? 0x69 : 0x6c;
    else if (r == 0x1e) *out = (fresh_gyro ? 2 : 0) | (fresh_accel ? 1 : 0);
    else if (r == 0x22 || r == 0x28) {
      assert(n == 6);
      (r == 0x22 ? fresh_gyro : fresh_accel) = false;
      if (scenario == "loss" && windows == 2 && r == 0x28) return Error::Timeout;
      const uint8_t data[]{0xe8, 3, 0x18, 0xfc, uint8_t(r == 0x28 ? 2 : 1), 0};
      std::memcpy(out, data, n);
      if (r == 0x22 && (scenario == "gyro_pos" || scenario == "gyro_neg")) {
        const int sign = scenario == "gyro_pos" ? 1 : -1;
        const uint16_t x = static_cast<uint16_t>(sign * (windows < 2 ? 27999 : 28000));
        out[0] = static_cast<uint8_t>(x); out[1] = static_cast<uint8_t>(x >> 8);
      }
      if (windows == 2 && r == 0x22 && scenario == "gyro_2100") {
        out[0] = 0x30; out[1] = 0x75;
      }
      if (windows == 2 && r == 0x28 && scenario == "accel_rail") {
        out[4] = 0x71; out[5] = 0x7d; // +32113: raw rail, still below 15.68 g
      }
    } else { assert(n == 1); *out = regs[r]; }
    return Error::None;
  }
};
}
int main(int argc, char** argv) {
  assert(argc == 2); scenario = argv[1]; Registers bus;
  fresh_gyro = fresh_accel = true; // both old outputs must first be consumed
  try { run_imu_bench(bus, 0x6a, [] { return now; }, delay); } catch (Finished&) {}
}
