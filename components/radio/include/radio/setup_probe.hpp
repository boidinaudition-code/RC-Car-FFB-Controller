#pragma once
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <cstdint>
#include <cstdio>

namespace rc::radio {
// Passive commissioning only. No parsing on the device, no change to the
// radio protocol. A blocked console cannot delay a control or sensor task.
class SetupProbe {
    struct Report { unsigned ms, mask; };
    QueueHandle_t queue_{};
    unsigned started_{}, previous_{}, good_{15};
    char role_{};
    static void print_task(void* p) {
        auto& self=*static_cast<SetupProbe*>(p);
        for (;;) {
            Report r{};
            if (xQueueReceive(self.queue_,&r,portMAX_DELAY)!=pdTRUE) continue;
            const auto now=static_cast<unsigned>(esp_timer_get_time()/1000);
            if (now-r.ms<250)
                std::printf("RCCHK1 %c %u %u\n",self.role_,r.ms,r.mask);
        }
    }
public:
    void start(char role) {
        role_=role;
        queue_=xQueueCreate(1,sizeof(Report));
        if (queue_ && xTaskCreate(print_task,"setup_report",3072,this,1,nullptr)!=pdPASS) {
            vQueueDelete(queue_);
            queue_=nullptr;
        }
    }
    void sample(unsigned ms,bool link,bool local,bool sensor,bool calibrated) {
        if (!queue_) return;
        if (!previous_ || ms-previous_>50) { started_=ms; good_=15; }
        previous_=ms;
        good_ &= (link?1u:0u)|(local?2u:0u)|(sensor?4u:0u)|(calibrated?8u:0u);
        if (ms-started_<1000) return;
        const Report report{ms,good_};
        xQueueOverwrite(queue_,&report);
        good_=15;
        started_=ms;
    }
};
}
