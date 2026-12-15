#pragma once
#include "imu/imu.hpp"
void run_imu_bench(rc::imu::I2c&, unsigned address, int64_t (*now_us)(), void (*delay_ms)(unsigned));
const char* bench_error(rc::imu::Error);
