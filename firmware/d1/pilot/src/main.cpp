#if !defined(RC_D1_PILOT_PREVIEW) || !defined(ARDUINO_ARCH_ESP8266) || defined(RC_D1_PWM_SCOPE) || defined(RC_D1_BENCH) || defined(RC_D1_RADIO)
#error Diagnostic D1 isolé uniquement
#endif
#include "steering.hpp" // Avant Arduino.h, qui définit la macro bit().
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include "d1_link.hpp"

namespace {
using namespace rc::pilot;
static_assert(D5 == 14 && D6 == 12 && D7 == 13, "Brochage D1 Mini Pro attendu");
constexpr std::uint32_t kNcMask = 1u << D5;
volatile std::uint32_t nc_generation;
d1::StopLatch stop_latch;
Authority steering; // Absence volontaire de calibration, de producteur et de sink.
bool wifi_off;
std::uint32_t last_report;

void IRAM_ATTR nc_change() { ++nc_generation; }

Inputs read_inputs() {
    Inputs in{};
    in.now_ms = millis();
    const auto irq = xt_rsil(15);
    in.nc_generation = nc_generation;
    in.nc_low = (GPI & kNcMask) == 0;
    in.edge_pending = (GPIE & kNcMask) != 0;
    xt_wsr_ps(irq);
    // Une réouverture même brève impose 30 ms de fermeture observée stable.
    in.nc_closed = stop_latch.poll(in.nc_low && !in.edge_pending, in.nc_generation, in.now_ms);
    in.initialized = true;
    return in;
}

void report(const Inputs& in) {
    const auto inhibit = steering.inhibition(in);
    const char* cause = inhibit == Inhibition::Nc ? "NC" :
                        inhibit == Inhibition::Calibration ? "NO_KIND3" : "LOCKED";
    Serial.printf("D1 PILOT inhibit=%s nc_low=%u nc_closed=%u pending=%u gen=%lu wifi=%s\n",
        cause, unsigned(in.nc_low), unsigned(in.nc_closed), unsigned(in.edge_pending),
        static_cast<unsigned long>(in.nc_generation), wifi_off ? "OFF" : "OFF_FAILED");
}
} // namespace

void setup() {
    pinMode(D6, INPUT);
    pinMode(D7, INPUT);
    pinMode(D5, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(D5), nc_change, CHANGE);
    WiFi.persistent(false);
    wifi_off = WiFi.mode(WIFI_OFF) && WiFi.getMode() == WIFI_OFF;
    Serial.begin(115200);
    Serial.println(F("RC_D1_PILOT_PREVIEW_V1 INHIBITED D5_NC D6_D7_INPUT NO_RADIO_NO_SINK"));
    const auto in = read_inputs();
    last_report = in.now_ms;
    report(in);
}

void loop() {
    const auto in = read_inputs();
    if (in.now_ms - last_report >= 250u && Serial.availableForWrite() >= 96) {
        last_report = in.now_ms;
        report(in);
    }
    yield();
}
