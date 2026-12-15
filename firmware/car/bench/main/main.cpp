#include "console.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "imu/idf_i2c.hpp"
#include <cstdio>

#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG || CONFIG_FREERTOS_HZ != 1000
#error "Bench requires ESP32-S3, USB Serial/JTAG console and 1 ms ticks"
#endif
extern "C" void app_main() {
  rc::imu::IdfI2c bus;
  const auto error = bus.open(CAR_IMU_ADDRESS);
  if (error == rc::imu::Error::None) {
    run_imu_bench(bus, CAR_IMU_ADDRESS, esp_timer_get_time,
                  [](unsigned ms) { vTaskDelay(pdMS_TO_TICKS(ms)); });
  } else {
    std::printf("bench open addr=0x%02x error=%s sample=none\n", CAR_IMU_ADDRESS, bench_error(error));
  }
  const auto cleanup = bus.close();
  if (cleanup != rc::imu::Error::None) std::printf("bench close error=%s\n", bench_error(cleanup));
}
