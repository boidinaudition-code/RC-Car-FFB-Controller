#include "observation.hpp"
#include "radio/esp_now_backend.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdio>
namespace { uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time()/1000); } }
void run_role(rc::radio::EspNowBackend& radio) {
  bench::Receiver receiver;
  auto previous=bench::State::LinkLost;
  puts("bench link=lost sample=none");
  for(;;) {
    bool accepted=false;
    bool usable=radio.encrypted_peer_ready() && !radio.bench_loss();
    if(!usable) receiver.invalidate();
    for(unsigned i=0;i<8;++i) {
      auto p=radio.bench_receive(); if(!p) break;
      if(usable) accepted |= receiver.accept(p->data.data(),p->size,p->received_ms,now_ms());
    }
    auto state=receiver.state(now_ms());
    if(accepted || state!=previous) {
      if(state==bench::State::LinkLost) puts("bench link=lost sample=none");
      else if(state==bench::State::Unavailable) puts("bench sensor=unavailable sample=none");
      else {
        auto& a=receiver.axes;
        printf("bench accel_m_s2=%.3f,%.3f,%.3f gyro_rad_s=%.3f,%.3f,%.3f\n",
          a[0]/1000.,a[1]/1000.,a[2]/1000.,a[3]/1000.,a[4]/1000.,a[5]/1000.);
      }
    }
    previous=state; vTaskDelay(pdMS_TO_TICKS(10));
  }
}