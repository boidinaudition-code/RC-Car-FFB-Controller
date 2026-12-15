#include "console.hpp"
#include "observation.hpp"
#include "radio/esp_now_backend.hpp"
#include "imu/idf_i2c.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cmath>
namespace {
rc::radio::EspNowBackend* tx;
uint64_t boot;
uint32_t sequence;
void wait_ms(unsigned ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
void publish(int64_t start,const rc::imu::Vec* accel,const rc::imu::Vec* gyro) {
  if(sequence==UINT32_MAX) return;
  bench::Axes axes{};
  if(accel && gyro) for(unsigned i=0;i<3;++i) {
    axes[i]=std::lround((*accel)[i]*1000); axes[i+3]=std::lround((*gyro)[i]*1000);
  }
  const auto frame=bench::encode(boot,++sequence,accel && gyro && esp_timer_get_time()-start<50000 ? &axes : nullptr);
  tx->try_send({frame.data(),frame.size()}); // busy/error: abandon; never queue or retry a sample
}
}
void run_role(rc::radio::EspNowBackend& radio) {
  tx=&radio; if(!tx->fresh_nonce(boot)) return;
  rc::imu::IdfI2c bus;
  do {
    if(bus.open(CAR_IMU_ADDRESS)==rc::imu::Error::None)
      run_imu_bench(bus,CAR_IMU_ADDRESS,esp_timer_get_time,wait_ms,publish);
    publish(0,nullptr,nullptr); wait_ms(200);
  } while(bus.close()==rc::imu::Error::None);
  // Cleanup failed: never re-open an uncertain I2C owner.
  for(;;) { publish(0,nullptr,nullptr); wait_ms(200); }
}