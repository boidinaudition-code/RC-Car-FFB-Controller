#include "proto_pwm.hpp"
#include "board_profile.hpp"
#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace rc::car {
namespace {
constexpr auto enable = static_cast<gpio_num_t>(board::car::buffer_enable);
constexpr auto led = static_cast<gpio_num_t>(board::car::led);
constexpr auto stop = static_cast<gpio_num_t>(board::car::stop_nc);
constexpr auto servo = static_cast<gpio_num_t>(board::car::servo);
constexpr auto esc = static_cast<gpio_num_t>(board::car::esc);
constexpr UBaseType_t priority = 17;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Demand mailbox{};
Pulses sent{};
bool failed{};
std::uint32_t edges{}, worker_ms{};
bool worker_running{}, qualified{};
VehicleCalibrationV1 profile{};

void nc_open(void*) {
    portENTER_CRITICAL_ISR(&lock);
    ++edges;
    portEXIT_CRITICAL_ISR(&lock);
}

struct Channel {
    rmt_channel_handle_t port{};
    rmt_encoder_handle_t encoder{};
    rmt_symbol_word_t symbol{}; // owns the payload until transmission completes
    bool init(gpio_num_t pin) {
        rmt_tx_channel_config_t cfg{};
        cfg.gpio_num = pin;
        cfg.clk_src = RMT_CLK_SRC_DEFAULT;
        cfg.mem_block_symbols = 48;
        cfg.resolution_hz = 1000000;
        cfg.trans_queue_depth = 1;
        rmt_copy_encoder_config_t copy{};
        return rmt_new_tx_channel(&cfg, &port) == ESP_OK &&
               rmt_new_copy_encoder(&copy, &encoder) == ESP_OK &&
               rmt_enable(port) == ESP_OK;
    }
    bool ready() { return rmt_tx_wait_all_done(port, 0) == ESP_OK; }
    bool pulse(std::uint16_t us) {
        symbol.level0 = 1;
        symbol.duration0 = us;
        symbol.level1 = 0;
        symbol.duration1 = 1;
        rmt_transmit_config_t tx{};
        tx.flags.queue_nonblocking = true;
        return rmt_transmit(port, encoder, &symbol, sizeof(symbol), &tx) == ESP_OK;
    }
};
Channel steering, throttle;

// Single owner. No periodic peripheral with a latched throttle value. If both
// cores stop, the current RMT symbols finish low without another rising edge.
void output_task(void*) {
    PulseGuard guard(profile);
    bool ok = esp_task_wdt_add(nullptr) == ESP_OK;
    std::uint32_t last = 0;
    bool started = false;
    for (;;) {
        auto wake = xTaskGetTickCount();
        portENTER_CRITICAL(&lock);
        const auto d = mailbox;
        const auto current_edges = edges;
        portEXIT_CRITICAL(&lock);
        const auto now = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
        const bool closed = current_edges == d.nc_edges && !gpio_get_level(stop);
        auto p = guard.apply(d, now, closed);
        if (started && p.emit && elapsed_ms(now, last) > 25) ok = false;
        last = now;
        started = true;
        ok = ok && steering.ready() && throttle.ready();
        if (ok && p.emit) {
            ok = gpio_set_level(enable, 1) == ESP_OK && steering.pulse(p.steer_us) &&
                 throttle.pulse(p.esc_us);
        }
        if (!ok || !p.emit) {
            if (gpio_set_level(enable, 0) != ESP_OK) ok = false;
        }
        gpio_set_level(led, ok && p.emit);
        portENTER_CRITICAL(&lock);
        sent = ok ? p : Pulses{};
        failed = !ok;
        worker_ms = now;
        worker_running = true;
        portEXIT_CRITICAL(&lock);
        if (!ok) {
            esp_task_wdt_delete(nullptr);
            vTaskDelete(nullptr);
            return;
        }
        ok = esp_task_wdt_reset() == ESP_OK;
        // Never catch up by emitting a burst after starvation.
        if (xTaskGetTickCount() - wake >= pdMS_TO_TICKS(20)) wake = xTaskGetTickCount();
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(20));
    }
}
} // namespace

bool pins_safe() {
    gpio_config_t outputs{};
    outputs.mode = GPIO_MODE_OUTPUT;
    outputs.pin_bit_mask = (1ULL << enable) | (1ULL << led) | (1ULL << servo) | (1ULL << esc);
    if (gpio_config(&outputs) != ESP_OK) return false;
    for (auto pin : {enable, led, servo, esc}) {
        if (gpio_set_level(pin, 0) != ESP_OK) return false;
    }
    gpio_config_t input{};
    input.pin_bit_mask = 1ULL << stop;
    input.mode = GPIO_MODE_INPUT;
    input.pull_up_en = GPIO_PULLUP_ENABLE;
    input.intr_type = GPIO_INTR_POSEDGE;
    return gpio_config(&input) == ESP_OK && gpio_install_isr_service(0) == ESP_OK &&
           gpio_isr_handler_add(stop, nc_open, nullptr) == ESP_OK;
}

bool pwm_start(const VehicleCalibrationV1& v) {
    if (!valid_vehicle(v)) return true;
    profile = v;
    qualified = true;
    return steering.init(servo) && throttle.init(esc) &&
        xTaskCreatePinnedToCore(output_task, "car_pwm", 4096, nullptr, priority,
                                nullptr, 1) == pdPASS;
}

Feedback pwm_feedback() {
    static std::uint32_t previous_edges = 0;
    portENTER_CRITICAL(&lock);
    const auto p = sent;
    const bool live = mailbox.armed || p.emit;
    const auto count = edges;
    const bool ready = !failed && worker_running;
    const auto tick = worker_ms;
    portEXIT_CRITICAL(&lock);
    const auto now = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
    // Isolated flash commits can suspend both cores. No pulses or recovery
    // commands are pending in service. Keep the 30 ms bound whenever live.
    const auto ok = !qualified || (ready && elapsed_ms(now, tick) < (live ? 30u : 150u));
    const bool closed = previous_edges == count && !gpio_get_level(stop);
    previous_edges = count;
    return {p, ok, closed, count};
}
void pwm_publish(const Demand& d) {
    portENTER_CRITICAL(&lock);
    mailbox = d;
    portEXIT_CRITICAL(&lock);
}
}
