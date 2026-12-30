// Diagnostic UART seul, sans commande ni actionneur.
// Le cœur peut activer des diagnostics UART sans DEBUG_ESP_PORT, même avant setup.
#if !defined(RC_D1_UART_DIAG) || RC_D1_UART_DIAG != 1 || !defined(ESP8266) || \
    !defined(ARDUINO_ESP8266_WEMOS_D1MINIPRO) || defined(RC_D1_PWM_STOP) || \
    defined(RC_D1_BENCH) || defined(RC_D1_RADIO) || defined(RC_D1_PWM_SCOPE) || \
    defined(RC_SCOPE_PIN) || defined(RC_D1_LOOPBACK) || defined(RC_D1_SERVO_BENCH) || \
    defined(RC_D1_SERVO_CAPTURE) || defined(RC_D1_PILOT_PREVIEW) || defined(DEBUG_ESP_PORT) || \
    defined(DEBUG_ESP_CORE) || defined(DEBUG_ESP_WIFI) || defined(GDBSTUB_ENABLED) || \
    defined(GDBSTUB_BREAK_ON_INIT) || defined(DEBUG_ESP_HWDT) || \
    defined(DEBUG_ESP_HWDT_NOEXTRA4K) || defined(DEBUG_ESP_MMU) || \
    defined(DEV_DEBUG_PRINT) || defined(DEBUG_ESP_OOM) || defined(UMM_POISON) || \
    defined(UMM_POISON_CHECK) || defined(UMM_POISON_CHECK_LITE) || \
    defined(UMM_INTEGRITY_CHECK) || defined(DEBUG_SERIAL) || defined(DEBUG_WPA2_EAP_PATCH)
#error UARTDIAG: use only the isolated uart_diag_d1 profile
#endif
#include <Arduino.h>
#include <core_version.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#if !defined(ARDUINO_ESP8266_RELEASE_3_1_2)
#error UARTDIAG: requires Arduino ESP8266 3.1.2
#endif
#if !defined(F_CPU) || F_CPU != 80000000L
#error UARTDIAG: requires an 80 MHz CPU
#endif
static_assert(D5 == 14 && D6 == 12 && D7 == 13, "UARTDIAG: D1 Mini Pro pin mapping required");

namespace {
constexpr uint32_t kLate30Us = 30000u, kLate250Us = 250000u;
constexpr uint32_t kTxLimitUs = 1000000u;
constexpr size_t kTxBlock = 64;
constexpr char kBoot[] = "D1 UARTDIAG V1 BOOT\n";
constexpr uint32_t kStopErrors = (1u << UITO) | (1u << UIFR) | (1u << UIPE) |
                                (1u << UIBD) | (1u << UIOF);

struct Hardware {
    uint32_t status, raw, conf, at_us;
};
struct Sample {
    Hardware hw;
    int available;
    bool overrun, error;
};
enum Index { First, Pre, Post, Late30, Late250, Count };
constexpr const char* kNames[Count] = {"FIRST", "PRE", "POST", "LATE30", "LATE250"};
Sample samples[Count];

enum class Phase { Wait30, Wait250, Tx, Done };
Phase phase = Phase::Wait30;
char report[896];
size_t length = 0, sent = 0;

Hardware capture_hardware() {
    // Même ordre que raw_rx() de STOP, sans action entre les deux lectures.
    const uint32_t status = U0S;
    const uint32_t raw = U0IR;
    const uint32_t conf = U0C1;
    return {status, raw, conf, micros()};
}

Sample capture_started() {
    const Hardware hw = capture_hardware();
    // available() inclut FIFO + tampon du pilote ; les flags sont consommés ici.
    const int available = Serial.available();
    const bool overrun = Serial.hasOverrun();
    const bool error = Serial.hasRxError();
    return {hw, available, overrun, error};
}

unsigned fifo_rx(uint32_t status) { return (status >> USRXC) & 0xffu; }
unsigned read_bit(uint32_t reg, unsigned pos) { return (reg >> pos) & 1u; }

bool take_formatted(int n) {
    if (n <= 0 || static_cast<size_t>(n) >= sizeof report - length) return false;
    length += static_cast<size_t>(n);
    return true;
}

bool stage_report() {
    length = sizeof kBoot - 1;
    std::memcpy(report, kBoot, length);
    for (unsigned i = First; i < Count; ++i) {
        const auto& s = samples[i];
        const auto& hw = s.hw;
        char available[12]; // int décimal (compte non signé en pratique) + NUL.
        if (i < Post) {
            available[0] = '-';
            available[1] = '\0';
        } else {
            const int n = std::snprintf(available, sizeof available, "%d", s.available);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof available || s.available < 0) return false;
        }
        if (!take_formatted(std::snprintf(report + length, sizeof report - length,
                "D1 UARTDIAG V1 %s us=%u fifo=%u raw=%08x timeout=%u frame=%u parity=%u "
                "break=%u overflow=%u rxd=%u to_en=%u to_thr=%u avail=%s overrun=%c rxerr=%c\n",
                kNames[i], static_cast<unsigned>(hw.at_us), fifo_rx(hw.status),
                static_cast<unsigned>(hw.raw), read_bit(hw.raw, UITO), read_bit(hw.raw, UIFR),
                read_bit(hw.raw, UIPE), read_bit(hw.raw, UIBD), read_bit(hw.raw, UIOF), read_bit(hw.status, USRXD),
                read_bit(hw.conf, UCTOE), static_cast<unsigned>((hw.conf >> UCTOT) & 0x7fu),
                available, i < Post ? '-' : '0' + s.overrun, i < Post ? '-' : '0' + s.error))) return false;
    }
    const Hardware& pre = samples[Pre].hw;
    const unsigned mask = (fifo_rx(pre.status) ? 2u : 0u) | ((pre.raw & kStopErrors) ? 4u : 0u);
    return take_formatted(std::snprintf(report + length, sizeof report - length,
        "D1 UARTDIAG V1 END pre_mask=%05x\n", mask));
}

void send_block() {
    if (micros() - samples[Late250].hw.at_us >= kTxLimitUs) {
        phase = Phase::Done;
        return;
    }
    const int room = Serial.availableForWrite();
    if (room <= 1) return;
    // Le SDK annonce 128 places, mais write attend à partir de 127 occupées.
    // Seul ce code écrit ; une réserve évite l'attente de write(uint8_t).
    size_t count = length - sent;
    if (count > kTxBlock) count = kTxBlock;
    if (count >= static_cast<size_t>(room)) count = static_cast<size_t>(room) - 1;
    for (size_t i = 0; i < count; ++i) {
        if (Serial.write(static_cast<uint8_t>(report[sent])) != 1) {
            phase = Phase::Done;
            return;
        }
        ++sent;
    }
    if (sent == length) phase = Phase::Done;
}
} // namespace

void setup() {
    samples[First].hw = capture_hardware();
    pinMode(D5, INPUT_PULLUP);
    pinMode(D6, INPUT);
    pinMode(D7, INPUT);
    samples[Pre].hw = capture_hardware();
    Serial.begin(115200, SERIAL_8N1);
    samples[Post] = capture_started();
}

void loop() {
    switch (phase) {
    case Phase::Wait30:
        if (micros() - samples[Post].hw.at_us < kLate30Us) return;
        samples[Late30] = capture_started();
        phase = Phase::Wait250;
        return;
    case Phase::Wait250:
        if (micros() - samples[Post].hw.at_us < kLate250Us) return;
        samples[Late250] = capture_started();
        phase = stage_report() ? Phase::Tx : Phase::Done;
        return;
    case Phase::Tx:
        send_block();
        return;
    case Phase::Done:
        return;
    }
}
