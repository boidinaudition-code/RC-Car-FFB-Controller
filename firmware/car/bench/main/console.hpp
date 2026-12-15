#pragma once
#include "imu/imu.hpp"
using BenchSample = void (*)(int64_t start_us, const rc::imu::Vec* accel, const rc::imu::Vec* gyro);
void run_imu_bench(rc::imu::I2c&, unsigned address, int64_t (*now_us)(), void (*delay_ms)(unsigned), BenchSample = nullptr);
const char* bench_error(rc::imu::Error);
