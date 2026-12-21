#include "proto_car.hpp"
#include "proto_imu.hpp"
#include "proto_pwm.hpp"
#include "proto_vehicle.hpp"
#include "radio/prototype.hpp"
#ifndef RC_CAR_REVISION
#include "radio/setup_probe.hpp"
#endif
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace rc::car {
namespace {
constexpr char tag[] = "car";
static_assert(configTICK_RATE_HZ == 1000, "Use a fresh prototype SDKCONFIG");
std::uint32_t ms() { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); }

bool changed(const ImuCalStatus& a, const ImuCalStatus& b) {
    return a.transaction_id != b.transaction_id || a.request_id != b.request_id ||
        a.phase != b.phase || a.step != b.step || a.reason != b.reason ||
        a.record_flags != b.record_flags || a.accepted_faces != b.accepted_faces ||
        a.durable_revision != b.durable_revision;
}

// Ordinary traffic always wins. The IMU status can use a separate slot,
// never the COMMAND ACK slot nor the radio driver's in-flight buffer.
class Reporter {
    std::uint32_t last_t_{}, last_s_{};
    std::optional<ImuCalStatus> last_{};
public:
    void tick(radio::Session& session, radio::EspNowBackend& backend,
              const Frame& in, bool revoked, bool service_allowed) {
        const auto now = in.now_ms;
        if (revoked || !in.link.session.valid || !in.link.command_health.valid) {
            last_.reset();
            last_t_ = now;
            return;
        }
        if (!backend.tx_available()) return;
        if (elapsed_ms(now, last_t_) >= radio::kNominalPeriodMs) {
            session.send_telemetry(now);
            last_t_ = now;
            return;
        }
        if (!service_allowed) {
            last_.reset();
            return;
        }
        const auto status = imu_status();
        if (status && (!last_ || changed(*status, *last_) || elapsed_ms(now, last_s_) >= 100)) {
            if (session.send_service(*status, now)) {
                last_s_ = now;
                last_ = status;
            }
        }
    }
};

std::uint32_t reset_fault() {
    switch (esp_reset_reason()) {
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return safety::bit(Fault::WatchdogReset);
    case ESP_RST_BROWNOUT: return safety::bit(Fault::PowerFault);
    case ESP_RST_PANIC: return safety::bit(Fault::InternalFault);
    default: return 0;
    }
}
} // namespace
} // namespace rc::car

extern "C" void app_main() {
    using namespace rc;
    using namespace rc::car;
    if (!pins_safe() || nvs_flash_init() != ESP_OK) {
        ESP_LOGE(tag, "Boot GPIO/NVS failed, outputs inhibited");
        return; // never erase a calibration on a failed boot
    }
    auto* backend = radio::start_prototype(radio::Role::Car);
    if (!backend) return;
    const auto vehicle = load_vehicle();
    if (!pwm_start(vehicle) || !imu_start()) {
        ESP_LOGE(tag, "Output/IMU startup failed");
        return;
    }
    const auto start = ms();
    while (!pwm_feedback().healthy && elapsed_ms(ms(), start) < 100) vTaskDelay(1);
    if (!pwm_feedback().healthy || esp_task_wdt_add(nullptr) != ESP_OK) {
        ESP_LOGE(tag, "PWM/Watchdog unavailable");
        return;
    }
    static radio::Session session(radio::Role::Car, *backend);
    Control control(vehicle);
    Reporter reporter;
#ifndef RC_CAR_REVISION
    static radio::SetupProbe probe;
    probe.start('C');
#endif
    auto first_fault = reset_fault();
    ESP_LOGI(tag, "Prototype. PWM profile=%s, cap=%u%%, NC=%s",
             valid_vehicle(vehicle) ? "loaded" : "disabled",
             unsigned(vehicle.local_cap_pct), pwm_feedback().nc_clear ? "closed" : "OPEN");
    vTaskPrioritySet(nullptr, 10);
    for (;;) {
        auto wake = xTaskGetTickCount();
        Frame in{};
        in.now_ms = backend->poll(session, ms());
        in.link = session.observation(in.now_ms);
        in.command = session.take_command();
        in.stop = session.take_received_stop();
        in.disarm = session.take_disarm();
        (void)session.take_stop(); // lost tuples handled in car_step()
        const auto request = session.take_service();
        const auto fb = pwm_feedback();
        in.initialized = true;
        in.pwm_healthy = fb.healthy;
        in.nc_clear = fb.nc_clear;
        in.fault = first_fault;
        first_fault = 0;
        if (fb.sent.expired) in.fault |= safety::bit(Fault::CommandTimeout);
        in.service = imu_busy();
        Telemetry imu{};
        in.imu_healthy = imu_telemetry(imu);

        auto out = control.step(in);
        pwm_publish({in.now_ms, in.link.command_health.last_valid_ms, fb.nc_edges,
                     out.steer_us, out.esc_us, out.pwm, out.center_allowed});
        if (out.invalidate) session.invalidate();
        const bool isolated = !out.pwm && !fb.sent.emit && fb.healthy;
        const bool allowed = isolated && out.service_allowed;
        const SessionIdentity identity = out.invalidate ? SessionIdentity{} : in.link.session;
        imu_interlock(identity, allowed);
        if (in.service && !allowed && !out.invalidate && identity.valid) {
            session.invalidate();
            out.invalidate = true;
        }
        if (request && allowed && elapsed_ms(in.now_ms, request->received_ms) < radio::kCommandTimeoutMs) {
            const auto* r = std::get_if<ImuCalRequest>(&request->frame.payload);
            if (r && (r->action != ImuAction::Begin || out.can_begin)) {
                imu_request(*r);
            }
        }
        session.inhibit_driving(imu_busy());
        auto& t = out.telemetry;
        if (in.link.command_health.valid && in.link.command_rssi > -128) {
            t.rssi = in.link.command_rssi;
            t.validity |= 1u << 4;
        }
        if (in.imu_healthy) {
            t.ax = imu.ax; t.ay = imu.ay; t.az = imu.az;
            t.gx = imu.gx; t.gy = imu.gy; t.gz = imu.gz;
            t.validity |= imu.validity;
            t.imu_age_ms = imu.imu_age_ms;
        }
        if (fb.healthy && fb.sent.emit) {
            t.steering_pwm_us = fb.sent.steer_us;
            t.esc_pwm_us = fb.sent.esc_us;
            t.validity |= 0x0cu;
        }
        session.set_outputs_safe(isolated);
        session.set_local_telemetry(t);
        reporter.tick(session, *backend, in, out.invalidate, allowed);
#ifndef RC_CAR_REVISION
        const bool radio_ok=!out.invalidate && in.link.session.valid &&
            safety::fresh(in.link.command_health,in.now_ms,radio::kCommandTimeoutMs) &&
            safety::fresh(in.link.ack_health,in.now_ms,radio::kCommandTimeoutMs,true);
        const bool nc_ok=fb.nc_clear && !(t.fault_mask & safety::bit(contracts::Fault::StopNc));
        probe.sample(in.now_ms,radio_ok,nc_ok && isolated,imu_sampling(),in.imu_healthy);
#endif
        if (esp_task_wdt_reset() != ESP_OK) {
            pwm_publish({});
            session.invalidate();
            return;
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(5));
    }
}
