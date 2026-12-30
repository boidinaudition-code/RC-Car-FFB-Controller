#if !defined(RC_D1_SERVO_CAPTURE) || RC_D1_SERVO_CAPTURE != 1 || defined(RC_D1_PWM_SCOPE) || defined(RC_D1_BENCH) || defined(RC_D1_RADIO)
#error Expected the isolated servo_capture image
#endif
#include <Arduino.h>
#include <user_interface.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "console.hpp"
#include "window.hpp"

namespace {
using namespace capture;
static_assert(D5 == 14 && D6 == 12 && D7 == 13 && F_CPU == 80000000L);
constexpr uint32_t kNcBit = 1u << D5, kPwmBit = 1u << D6, kIrqMode = 0xfu << GPCI;
constexpr unsigned kRingSize = 128, kRxBudget = 64, kEdgeBudget = 64, kCommandSlots = 4;
constexpr uint32_t kNcSettleUs = 30000, kCommandMaxAgeUs = 250000;

struct IrqLock {
    IrqLock() { ps = xt_rsil(15); }
    ~IrqLock() { xt_wsr_ps(ps); }
    uint32_t ps;
};

// ISR-owned producer, task consumer. All task access is under IrqLock.
struct Edge { uint32_t at; bool high; };
volatile Edge edges[kRingSize];
volatile unsigned edge_in = 0, edge_out = 0;
volatile bool acquiring = false, overflow = false, nc_irq = false;
volatile uint32_t first_us = 0, duration_us = 0;

inline __attribute__((always_inline)) void mask_pwm_irq() {
    GPC(D6) &= ~kIrqMode; // Interrupt configuration only, not the output latch.
    acquiring = false;
}

void IRAM_ATTR on_nc_change() {
    // CHANGE records even a brief open/close whose sampled level is low.
    nc_irq = true;
    mask_pwm_irq();
}

void IRAM_ATTR on_pwm_change() {
    if (!acquiring) return;
    const uint32_t at = micros();
    const bool high = (GPI & kPwmBit) != 0;
    if (at - first_us >= duration_us) {
        mask_pwm_irq();
        return;
    }
    const unsigned slot = edge_in;
    const unsigned next = (slot + 1) & (kRingSize - 1);
    if (next == edge_out) {
        overflow = true;
        mask_pwm_irq();
        return;
    }
    edges[slot].at = at;
    edges[slot].high = high;
    edge_in = next;
}

Window window;
Console console;
uint32_t active_id = 0, result_id = 0, sealed_at = 0;
Result result;
bool sealed = false, radio_off = false, isolated = false;
bool nc_open = true, nc_healthy = false, nc_latched = false, nc_note = false;
uint32_t nc_closed_since = 0, nc_event_us = 0;
bool quarantine = false;
unsigned revoked_rx = 0;
bool revoked_line = false, unhealthy_line = false;
uint32_t uart_faults = 0, dropped_commands = 0;

struct Request { Command command; uint32_t at; };
Request commands[kCommandSlots];
unsigned command_in = 0, command_out = 0, command_count = 0;
void clear_commands() { command_in = command_out = command_count = 0; }

// Exactly one serialized line in flight; no blocking on TX and no interleaving.
char tx[512];
size_t tx_pos = 0, tx_end = 0;
bool tx_idle() { return tx_pos == tx_end; }
void stage(int length) {
    if (length > 0 && static_cast<size_t>(length) < sizeof tx) {
        tx_pos = 0;
        tx_end = length;
    }
}

void pump_tx() {
    if (tx_idle()) return;
    const int free = Serial.availableForWrite();
    if (free <= 1) return;
    // Core reports 128 at empty, but starts waiting at 127 occupied.
    const size_t n = std::min({size_t(32), tx_end - tx_pos, static_cast<size_t>(free - 1)});
    tx_pos += Serial.write(reinterpret_cast<const uint8_t*>(tx + tx_pos), n);
}

const char* quality_name(Quality q) {
    switch (q) {
        case Quality::Complete: return "OBSERVED";
        case Quality::TooFew: return "TOO_FEW";
        case Quality::Gap: return "SIGNAL_GAP_OR_CADENCE";
        case Quality::Sequence: return "EDGE_SEQUENCE";
        case Quality::Timing: return "WINDOW_TIMING";
        case Quality::Overflow: return "EDGE_OVERFLOW";
        case Quality::Stop: return "STOP";
        case Quality::NcOpen: return "NC_EVENT";
        case Quality::Exit: return "SERVICE_EXIT";
        case Quality::Uart: return "UART_LOSS_OR_BACKLOG";
        default: return "INCOMPLETE";
    }
}

void response(uint32_t id, const char* status, const char* code, const char* data = "null") {
    char req[11] = "null";
    if (id) std::snprintf(req, sizeof req, "%lu", static_cast<unsigned long>(id));
    stage(std::snprintf(tx, sizeof tx, "{\"kind\":\"response\",\"req_id\":%s,\"status\":\"%s\",\"code\":\"%s\",\"data\":%s}\n",
                        req, status, code, data));
}

void send_result() {
    const bool ok = result.quality == Quality::Complete;
    char metrics[144] = "null";
    if (ok) {
        std::snprintf(metrics, sizeof metrics,
                      "{\"high_us\":{\"min\":%lu,\"max\":%lu,\"mean\":%lu},\"period_us\":{\"min\":%lu,\"max\":%lu,\"mean\":%lu}}",
                      static_cast<unsigned long>(result.high.min_us), static_cast<unsigned long>(result.high.max_us),
                      static_cast<unsigned long>(result.high.mean_us(result.samples)),
                      static_cast<unsigned long>(result.period.min_us), static_cast<unsigned long>(result.period.max_us),
                      static_cast<unsigned long>(result.period.mean_us(result.samples)));
    }
    char data[416];
    const int n = std::snprintf(data, sizeof data,
        "{\"quality\":\"%s\",\"start_us_u32\":%lu,\"duration_us\":%lu,\"elapsed_us\":%lu,"
        "\"samples\":%lu,\"edges_processed\":%lu,\"clipped_start\":%lu,\"clipped_end\":%lu,\"rejected\":%lu,\"stats\":%s}",
        quality_name(result.quality), static_cast<unsigned long>(result.start_us), static_cast<unsigned long>(result.duration_us),
        static_cast<unsigned long>(result.elapsed_us), static_cast<unsigned long>(result.samples),
        static_cast<unsigned long>(result.edges), static_cast<unsigned long>(result.clipped_start),
        static_cast<unsigned long>(result.clipped_end), static_cast<unsigned long>(result.rejected), metrics);
    const char* code = ok ? "OK" : result.quality == Quality::NcOpen ? "NOT_HEALTHY" :
        (result.quality == Quality::Stop || result.quality == Quality::Exit) ? "WRONG_STATE" : "IO_ERROR";
    if (n > 0 && static_cast<size_t>(n) < sizeof data) response(result_id, ok ? "OK" : "ERR", code, data);
    else response(result_id, "ERR", "IO_ERROR");
    result_id = 0;
    result = {};
}

void finish(uint32_t now, Quality fault = Quality::Pending) {
    {
        const IrqLock lock;
        mask_pwm_irq();
        GPIEC = kPwmBit;
        edge_out = edge_in;
    }
    result = window.finish(now, fault);
    result_id = active_id;
    active_id = 0;
}

bool observe_nc_locked(uint32_t now) {
    const bool pending = (GPIE & kNcBit) != 0;
    const bool event = nc_irq || pending;
    nc_irq = false;
    if (pending) GPIEC = kNcBit;
    const bool open = (GPI & kNcBit) != 0;
    if (open || event) mask_pwm_irq();
    if (event || (open && !nc_open)) {
        nc_latched = nc_note = true;
        nc_event_us = now;
        isolated = false;
        clear_commands();
        revoked_line = console.in_line();
        // Core 3.1.2 counts the SW ring and HW FIFO separately. Hold the IRQ
        // lock so UART ISR cannot move bytes between those two reads.
        revoked_rx = Serial.available();
    }
    if (open || event || nc_open) {
        nc_healthy = false;
        nc_closed_since = now;
    } else if (now - nc_closed_since >= kNcSettleUs) {
        nc_healthy = true;
    }
    nc_open = open;
    return open || event;
}

void poll_nc() {
    uint32_t now;
    bool trip;
    {
        const IrqLock lock;
        now = micros();
        trip = observe_nc_locked(now);
    }
    if (trip && active_id) finish(now, Quality::NcOpen);
}

bool port_fault() {
    const bool overrun = Serial.hasOverrun();
    const bool error = Serial.hasRxError();
    if (!overrun && !error) return false;
    ++uart_faults;
    quarantine = true;
    console.poison();
    clear_commands();
    isolated = false;
    poll_nc();
    if (active_id) finish(micros(), Quality::Uart);
    return true;
}

void poll_console() {
    port_fault();
    console.expire(micros());
    bool stopped = false;
    for (unsigned i = 0; i < kRxBudget && Serial.available(); ++i) {
        const int c = Serial.read();
        if (c < 0) continue;
        const bool revoked_byte = revoked_rx != 0;
        if (revoked_byte) --revoked_rx;
        if (quarantine) continue;
        revoked_line |= revoked_byte;
        unhealthy_line |= !nc_healthy;
        const uint32_t now = micros();
        Command cmd = console.feed(now, static_cast<uint8_t>(c));
        if (c != '\n') continue;
        const bool revoked = revoked_line, unhealthy = unhealthy_line;
        revoked_line = unhealthy_line = false;
        if (cmd.op == Op::Stop) {
            // Neither command mailbox nor TX can delay an already decoded STOP.
            isolated = false;
            clear_commands();
            stopped = true;
            poll_nc();
            if (active_id) finish(micros(), Quality::Stop);
            if (tx_idle() && !result_id) response(0, "OK", "OK");
        } else if (cmd.op != Op::None) {
            // Keep framing and diagnostic lines; never reinterpret a suffix
            // as a new command, or lose a valid STOP at the NC boundary.
            if (revoked && (cmd.op == Op::Enter || cmd.op == Op::Capture || cmd.op == Op::Exit)) continue;
            if (unhealthy && cmd.op == Op::Enter) cmd = {Op::Invalid, cmd.req_id, 0, "NOT_HEALTHY"};
            if (cmd.op == Op::Exit && isolated) {
                poll_nc();
                if (isolated) {
                    isolated = false;
                    dropped_commands += command_count;
                    clear_commands();
                    if (active_id) finish(now, Quality::Exit);
                    cmd.op = Op::ExitAck;
                }
            }
            if (stopped || command_count == kCommandSlots) ++dropped_commands;
            else {
                commands[command_in] = {cmd, now};
                command_in = (command_in + 1) % kCommandSlots;
                ++command_count;
            }
        }
    }
    if (!port_fault() && !Serial.available()) quarantine = false;
}

void poll_window() {
    if (!active_id) return;
    Quality fault = Quality::Pending;
    uint32_t now;
    {
        const IrqLock lock;
        now = micros();
        if (observe_nc_locked(now)) fault = Quality::NcOpen;
        else if (overflow) fault = Quality::Overflow;
        else if (!sealed && now - first_us >= duration_us) {
            const bool pending = (GPIE & kPwmBit) != 0;
            mask_pwm_irq();
            if (pending || (GPIE & kPwmBit)) fault = Quality::Timing;
            sealed = true;
            sealed_at = now;
        }
    }
    if (fault != Quality::Pending) return finish(now, fault);
    if (sealed && Serial.available()) {
        isolated = false;
        clear_commands();
        return finish(now, Quality::Uart); // Could hide a complete STOP in the backlog.
    }
    for (unsigned i = 0; i < kEdgeBudget; ++i) {
        Edge edge{};
        bool have_edge;
        {
            const IrqLock lock;
            have_edge = edge_in != edge_out;
            if (have_edge) {
                const unsigned slot = edge_out;
                edge = {edges[slot].at, edges[slot].high};
                edge_out = (slot + 1) & (kRingSize - 1);
            }
        }
        if (!have_edge) {
            if (sealed) {
                poll_nc();
                port_fault();
                if (active_id) finish(sealed_at);
            }
            return;
        }
        window.edge(edge.at, edge.high);
        if (window.quality() != Quality::Pending) {
            poll_nc();
            if (active_id) finish(micros());
            return;
        }
    }
}

void begin_window(Command cmd) {
    Quality fault = Quality::Pending;
    uint32_t now;
    {
        const IrqLock lock;
        now = micros();
        if (observe_nc_locked(now) || !nc_healthy) fault = Quality::NcOpen;
        else {
            edge_in = edge_out = 0;
            overflow = sealed = false;
            duration_us = cmd.seconds * 1000000u;
            GPIEC = kPwmBit;
            GPC(D6) = (GPC(D6) & ~kIrqMode) | (CHANGE << GPCI);
            now = micros();
            first_us = now;
            const bool high = (GPI & kPwmBit) != 0;
            window.start(now, duration_us, high);
            active_id = cmd.req_id;
            acquiring = true;
            if (observe_nc_locked(micros())) fault = Quality::NcOpen;
            else if (GPIE & kPwmBit) fault = Quality::Timing;
        }
    }
    if (fault != Quality::Pending) {
        if (active_id) finish(micros(), fault);
        else response(cmd.req_id, "ERR", "NOT_HEALTHY");
    }
}

void dispatch(Request req) {
    const Command cmd = req.command;
    if (micros() - req.at >= kCommandMaxAgeUs) return response(cmd.req_id, "ERR", "EXPIRED");
    switch (cmd.op) {
        case Op::Invalid: return response(cmd.req_id, "ERR", cmd.error);
        case Op::Status: {
            char data[300];
            const int n = std::snprintf(data, sizeof data,
                "{\"mode\":\"%s\",\"isolation_attested\":%s,\"nc_open\":%s,\"nc_healthy\":%s,"
                "\"nc_event_latched\":%s,\"radio_off\":%s,\"capturing\":%s,\"uart_faults\":%lu,\"dropped_commands\":%lu}",
                isolated ? "SERVICE_PASSIVE" : "PASSIVE_IDLE", isolated ? "true" : "false", nc_open ? "true" : "false",
                nc_healthy ? "true" : "false", nc_latched ? "true" : "false", radio_off ? "true" : "false",
                active_id ? "true" : "false", static_cast<unsigned long>(uart_faults), static_cast<unsigned long>(dropped_commands));
            if (n > 0 && static_cast<size_t>(n) < sizeof data) return response(cmd.req_id, "OK", "OK", data);
            return response(cmd.req_id, "ERR", "IO_ERROR");
        }
        case Op::Enter: {
            uint32_t now;
            bool trip, healthy, already_isolated;
            {
                const IrqLock lock;
                now = micros();
                trip = observe_nc_locked(now);
                healthy = radio_off && nc_healthy;
                already_isolated = isolated;
                if (healthy) isolated = true;
            }
            if (trip && active_id) finish(now, Quality::NcOpen);
            if (!healthy) return response(cmd.req_id, "ERR", "NOT_HEALTHY");
            if (already_isolated) return response(cmd.req_id, "ERR", "WRONG_STATE");
            return response(cmd.req_id, "OK", "OK");
        }
        case Op::Exit:
            if (!isolated) return response(cmd.req_id, "ERR", "WRONG_STATE");
            isolated = false;
            if (active_id) finish(micros(), Quality::Exit);
            return response(cmd.req_id, "OK", "OK");
        case Op::ExitAck:
            return response(cmd.req_id, "OK", "OK");
        case Op::Capture:
            if (active_id) return response(cmd.req_id, "BUSY", "BUSY");
            if (!radio_off || !nc_healthy) return response(cmd.req_id, "ERR", "NOT_HEALTHY");
            if (!isolated) return response(cmd.req_id, "ERR", "WRONG_STATE");
            return begin_window(cmd);
        default: return;
    }
}
} // namespace

// ESP8266 Arduino 3.1.2: preserve UART0 RX routing and pull-up until Serial.begin.
// Dropping GPIO3 into generic INPUT during initPins can latch BREAK + RX data.
// Keep the core's reset behavior for all other non-flash pins. Do not clear RX.
static_assert(RX == 3 && NUM_DIGITAL_PINS == 17, "D1 Mini Pro RX mapping required");
extern "C" void resetPins() {
    for (uint8_t pin = 0; pin < NUM_DIGITAL_PINS; ++pin) {
        if (!isFlashInterfacePin(pin) && pin != RX) {
            pinMode(pin, INPUT);
        }
    }
}

void setup() {
    pinMode(D6, INPUT);
    pinMode(D7, INPUT);
    pinMode(D5, INPUT_PULLUP);
    Serial.begin(115200, SERIAL_8N1);
    {
        const IrqLock lock;
        attachInterrupt(digitalPinToInterrupt(D5), on_nc_change, CHANGE);
        attachInterrupt(digitalPinToInterrupt(D6), on_pwm_change, CHANGE);
        mask_pwm_irq();
        GPIEC = kPwmBit;
        nc_open = false; // Make a raw open at boot an observable event.
        nc_closed_since = micros();
        observe_nc_locked(nc_closed_since);
    }
    // Core 3.1.2 sets current opmode OFF and enters modem sleep at boot.
    // Check it, without linking Arduino Wi-Fi controls or writing settings.
    radio_off = wifi_get_opmode() == NULL_MODE;
    constexpr char boot[] = "{\"kind\":\"log\",\"code\":\"BOOT\",\"data\":{\"identity\":\"D1 SERVO_CAPTURE PASSIVE V1\"}}\n";
    std::memcpy(tx, boot, sizeof boot);
    stage(sizeof boot - 1);
}

void loop() {
    poll_nc();
    poll_console();
    poll_nc();
    if (tx_idle() && result_id) send_result();
    if (tx_idle() && command_count && !Serial.available() && !quarantine) {
        poll_nc();
        if (!port_fault() && command_count && !Serial.available()) {
            const Request req = commands[command_out];
            command_out = (command_out + 1) % kCommandSlots;
            --command_count;
            dispatch(req);
        }
    }
    poll_window();
    if (tx_idle() && result_id) send_result();
    if (tx_idle() && nc_note) {
        stage(std::snprintf(tx, sizeof tx,
              "{\"kind\":\"log\",\"code\":\"NC_EVENT\",\"data\":{\"noticed_us_u32\":%lu,\"open_now\":%s}}\n",
              static_cast<unsigned long>(nc_event_us), nc_open ? "true" : "false"));
        nc_note = false;
    }
    pump_tx();
}
