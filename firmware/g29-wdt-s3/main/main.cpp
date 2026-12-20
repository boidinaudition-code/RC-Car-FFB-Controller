#include "plan.hpp"
#include "usb_idf_host.hpp"
#include "esp_system.h"
#include "esp_rom_sys.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "esp_intr_alloc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <atomic>
#include <cstdio>
#include <cstring>

#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_ESP_INT_WDT || !CONFIG_ESP_TASK_WDT_INIT || !CONFIG_ESP_TASK_WDT_PANIC
#error "This bench requires S3 IWDT and TWDT with panic"
#endif
#if !defined(RC_G29_LED_SILENCE) || defined(G29_RAMP_QUAL) || defined(RC_FFB_FAKE_MOTOR) || defined(RC_G29_WD24)
#error "LED-only profile required"
#endif
extern "C" void probe_rtc(void);
extern "C" void probe_irq(void);
namespace {
using namespace rc::usb;
Transport bus;
IdfHost client(bus);
nvs_handle_t nv;
std::atomic<bool> failed{false};
bool started=false, locked=false;
Trial previous=Trial::None, trial=Trial::None;
uint32_t t0=0, epoch=0;
const char* phase="usb_off";
uint32_t ms() { return static_cast<uint32_t>(esp_timer_get_time()/1000); }
const char* reason() {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_SW: return "software";
    case ESP_RST_INT_WDT: return "interrupt_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_BROWNOUT: return "brownout";
    default: return "other";
    }
}
bool journal(unsigned char id) {
    return nvs_set_u8(nv,"pending",id)==ESP_OK && nvs_commit(nv)==ESP_OK;
}
void library(void*) {
    for (;;) {
        uint32_t flags=0;
        auto e=usb_host_lib_handle_events(portMAX_DELAY,&flags);
        if (e!=ESP_OK && e!=ESP_ERR_TIMEOUT) {
            failed=true;
            vTaskSuspend(nullptr);
        }
    }
}
bool connect() {
    usb_host_config_t config{};
    config.intr_flags=ESP_INTR_FLAG_LEVEL1;
    if (usb_host_install(&config)!=ESP_OK ||
        xTaskCreate(library,"usb_library",4096,nullptr,5,nullptr)!=pdPASS) return false;
    client.enable_station_idle();
    return client.start()==ESP_OK;
}
bool target() {
    return started && !failed && bus.connected() && !bus.compat_mode() &&
        client.observed_vid()==0x046d && client.observed_pid()==0xc24f &&
        client.observed_bcd_device()==0x6401 && client.stop_sequence() &&
        !client.ffb_errors() && !bus.hid_dropped();
}
void status() {
    const auto& w=client.wd_trace;
    std::printf("{\"profile\":\"G29_WDT_S3_QUAL\",\"phase\":\"%s\",\"previous\":\"%s\","
                "\"reset\":\"%s\",\"raw_reset\":%u,\"usb_started\":%u,\"native\":%u,"
                "\"epoch\":%u,\"report_valid\":%u,\"stops\":%u,\"led_ack\":%u,\"errors\":%u}\n",
                phase,names[index_of(previous)],reason(),unsigned(esp_rom_get_reset_reason(0)),
                unsigned(started),unsigned(target()),unsigned(bus.epoch()),unsigned(bus.latest().valid),
                client.stop_sequence(),unsigned(w.led_ack),client.ffb_errors());
}
void stall_task(void*) {
    if (esp_task_wdt_add(nullptr)!=ESP_OK) failed=true;
    vTaskDelay(pdMS_TO_TICKS(7000));
    esp_task_wdt_delete(nullptr);
    vTaskDelete(nullptr);
}
void inject() {
    locked=true;
    if (!journal(static_cast<unsigned char>(trial))) { phase="journal_error"; return; }
    std::printf("{\"inject\":\"%s\",\"led_ack\":1,\"uptime_ms\":%u}\n",names[index_of(trial)],unsigned(ms()));
    std::fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    phase="waiting_reset";
    switch (trial) {
    case Trial::Soft: esp_restart(); break;
    case Trial::Task:
        if (xTaskCreate(stall_task,"ffb_sim",4096,nullptr,4,nullptr)!=pdPASS) failed=true;
        break;
    case Trial::Usb:
        // app_main is the task running the USB client, outside all USB locks.
        if (esp_task_wdt_add(nullptr)!=ESP_OK) { failed=true; break; }
        vTaskDelay(pdMS_TO_TICKS(7000));
        esp_task_wdt_delete(nullptr);
        break;
    case Trial::Progress: {
        // Model a producer no longer advancing while the USB client still runs.
        esp_task_wdt_user_handle_t user=nullptr;
        if (esp_task_wdt_add_user("no_progress",&user)!=ESP_OK) failed=true;
        break;
    }
    case Trial::Irq: probe_irq(); failed=true; break;
    case Trial::Rtc: probe_rtc(); failed=true; break;
    default: failed=true;
    }
    t0=ms();
}
void step() {
    if (!started) return;
    client.step(ms());
    if (bus.connected() && bus.compat_mode() && !locked) client.try_auto_mode_switch();
    Transport::HidEvent event{};
    while (bus.hid_pop_event(event)) {}
    if (locked) {
        if (trial!=Trial::None && (failed || ms()-t0>=6000) &&
            std::strcmp(phase,"waiting_reset")==0) {
            phase="no_reset";
            journal(0);
            status();
        }
        return;
    }
    if (failed) { locked=true; phase="usb_error"; return; }
    if (trial==Trial::None) return;
    const auto& w=client.wd_trace;
    if (!target() || bus.epoch()!=epoch || ms()-t0>=6000 ||
        (client.ffb_state()==4 && std::strcmp(w.result,"window_complete")!=0)) {
        phase="marker_failed"; locked=true; status(); return;
    }
    if (w.fixed_ack && w.led_ack && w.watchdog_ack && !w.suspended &&
        std::strcmp(w.result,"window_complete")==0) inject();
}
void command(std::string_view line) {
    if (line=="wd_status" || line=="status") { status(); return; }
    if (locked || trial!=Trial::None) { std::puts("{\"error\":\"locked\"}"); return; }
    if (line=="wd_connect" && !started) {
        started=connect(); locked=!started;
        phase=started?"connected_client":"usb_error";
        status(); return;
    }
    if (line=="get_report" && started) {
        std::puts(client.request_get_report()?"{\"queued\":true}":"{\"queued\":false}"); return;
    }
    const auto which=parse_trial(line);
    if (which!=Trial::None && target() && !client.ffb_state() &&
        client.ffb_request(kLedControl)) {
        epoch=bus.epoch(); t0=ms(); trial=which; phase="marker";
        std::puts("{\"queued\":true}"); return;
    }
    std::puts("{\"queued\":false,\"check\":\"command_or_usb_ready\"}");
}
} // namespace
extern "C" void app_main() {
    unsigned char id=0;
    if (nvs_flash_init()!=ESP_OK || nvs_open("s3wdqual",NVS_READWRITE,&nv)!=ESP_OK) {
        locked=true; phase="nvs_error";
    } else {
        const auto err=nvs_get_u8(nv,"pending",&id);
        if ((err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) || id>index_of(Trial::Rtc) ||
            (id && !journal(0))) { locked=true; phase="journal_error"; }
        else previous=static_cast<Trial>(id);
    }
    status();
    char line[64]; unsigned n=0; bool discard=false;
    for (;;) {
        step();
        for (int i=0;i<64;++i) {
            int c=std::getchar();
            if (c==EOF) { std::clearerr(stdin); break; }
            if (c=='\n' || c=='\r') {
                if (!discard && n) command({line,n});
                n=0; discard=false;
            } else if (c<32 || c>126 || n>=sizeof(line)) discard=true;
            else line[n++]=static_cast<char>(c);
        }
        vTaskDelay(1);
    }
}
