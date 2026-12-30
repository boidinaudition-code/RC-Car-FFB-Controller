#include <Arduino.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

#ifdef NDEBUG
#error Assertions désactivées
#endif
void setup();
void loop();
MockSerial Serial;

namespace {
struct Inputs {
    uint32_t status = 0, raw = 0, conf = 0;
    int available = 0;
    bool overrun = false, error = false;
};
Inputs input, after_begin;
uint32_t clock_us = 0;
constexpr uint32_t kBeginUs = 137;
constexpr uint32_t kTxLimitUs = 1000000;
unsigned begun = 0, hw_samples = 0, driver_samples = 0, formats = 0;
unsigned pin_calls = 0;
int failures = 0, room = 128, capacity = 0;
size_t fail_after = std::string::npos;
bool fail_format = false, in_loop = false;
std::string tx, events;
std::vector<std::pair<int, size_t>> blocks;
constexpr std::string_view kPrefix = "D1 UARTDIAG V1 ";

// Assertions non fatales : le RED doit exposer plusieurs écarts mesurables.
#define CHECK(x) do { if (!(x)) { \
    std::fprintf(stderr, "%s:%d: assertion: %s\n", __FILE__, __LINE__, #x); \
    ++failures; \
} } while (false)

void tick(uint32_t at) {
    clock_us = at;
    const size_t sent = tx.size(), nblocks = blocks.size();
    in_loop = true;
    loop();
    in_loop = false;
    CHECK(tx.size() - sent <= 64);
    CHECK(blocks.size() - nblocks <= 1);
}

std::string sample(const char* body) { return std::string(kPrefix) + body + '\n'; }
std::string end(const char* mask) { return sample((std::string("END pre_mask=") + mask).c_str()); }

void at_delays(uint32_t post) {
    tick(post + 29999u);
    CHECK(hw_samples == 3 && tx.empty() && formats == 0);
    tick(post + 30000u);
    CHECK(hw_samples == 4 && tx.empty() && formats == 0);
    tick(post + 249999u);
    CHECK(hw_samples == 4 && tx.empty() && formats == 0);
    tick(post + 250000u);
    CHECK(hw_samples == 5 && driver_samples == 3 && tx.empty());
}
void drain(uint32_t since) {
    for (uint32_t i = 1; i <= 80; ++i) tick(since + i);
}

void exact_report() {
    clock_us = 90;
    input = {0x8065, 0x80000101u, 0xff123456u, 0, true, true};
    after_begin = {0x8002, 0x00000004u, 0x01000010u, 17, true, true};
    setup();
    CHECK(events == "SICtpppSICtBSICtAOR");
    CHECK(begun == 1 && pin_calls == 3 && hw_samples == 3 && driver_samples == 1);
    CHECK(!input.overrun && !input.error && tx.empty() && formats == 0);
    const uint32_t post = 227;
    tick(post + 29999u);
    CHECK(hw_samples == 3 && tx.empty() && formats == 0);
    input = {0x7f0000u, 0x00000088u, 0x03000000u, 0, false, false};
    tick(post + 34021u);
    CHECK(hw_samples == 4 && tx.empty() && formats == 0);
    input = {0x8010, 0x00000010u, 0x80000000u, 35, false, true};
    tick(post + 250000u - 1);
    CHECK(hw_samples == 4 && tx.empty() && formats == 0);
    tick(post + 257777u);
    CHECK(hw_samples == 5 && driver_samples == 3 && !input.error && tx.empty());
    drain(post + 257777u);
    const std::string expected = sample("BOOT")
        + sample("FIRST us=90 fifo=101 raw=80000101 timeout=1 frame=0 parity=0 break=0 overflow=0 rxd=1 to_en=1 to_thr=127 avail=- overrun=- rxerr=-")
        + sample("PRE us=90 fifo=101 raw=80000101 timeout=1 frame=0 parity=0 break=0 overflow=0 rxd=1 to_en=1 to_thr=127 avail=- overrun=- rxerr=-")
        + sample("POST us=227 fifo=2 raw=00000004 timeout=0 frame=0 parity=1 break=0 overflow=0 rxd=1 to_en=0 to_thr=1 avail=17 overrun=1 rxerr=1")
        + sample("LATE30 us=34248 fifo=0 raw=00000088 timeout=0 frame=1 parity=0 break=1 overflow=0 rxd=0 to_en=0 to_thr=3 avail=0 overrun=0 rxerr=0")
        + sample("LATE250 us=258004 fifo=16 raw=00000010 timeout=0 frame=0 parity=0 break=0 overflow=1 rxd=1 to_en=1 to_thr=0 avail=35 overrun=0 rxerr=1")
        + end("00006");
    CHECK(tx == expected);
    CHECK(formats > 0);
    const std::string settled = events;
    input = {255, 0xffffffffu, 0xffffffffu, 300, true, true};
    tick(2000000);
    tick(3000000);
    CHECK(tx == expected && events == settled && begun == 1 && pin_calls == 3);
    CHECK(input.available == 300 && input.overrun && input.error);
}

void mask_case(uint32_t raw, unsigned fifo, const char* mask, const char* decoded) {
    input = {fifo, raw, 0, 0, true, true};
    after_begin = {255, 0xffffffffu, 0, 255, true, true};
    setup();
    at_delays(kBeginUs);
    drain(kBeginUs + 250000u);
    const auto pre = tx.find(" PRE ");
    CHECK(pre != std::string::npos);
    if (pre != std::string::npos) {
        const auto line = tx.substr(pre, tx.find('\n', pre) - pre);
        CHECK(line.find(decoded) != std::string::npos);
        CHECK(line.find("avail=- overrun=- rxerr=-") != std::string::npos);
    }
    const auto suffix = end(mask);
    CHECK(tx.size() >= suffix.size() && tx.compare(tx.size() - suffix.size(), suffix.size(), suffix) == 0);
}

void different_first() {
    input = {42, 0x100, 0}; // Le premier pinMode fait changer le matériel.
    clock_us = 100;
    setup();
    CHECK(events == "SICtpppSICtBSICtAOR");
    at_delays(244);
    drain(250244);
    CHECK(tx.find(" FIRST us=100 fifo=42 raw=00000100") != std::string::npos);
    CHECK(tx.find(" PRE us=107 fifo=0 raw=00000000") != std::string::npos);
    CHECK(tx.find(" POST us=244 fifo=0 raw=00000000") != std::string::npos);
    CHECK(tx.find(end("00000")) != std::string::npos);
}

void clock_wrap() {
    clock_us = std::numeric_limits<uint32_t>::max() - kBeginUs - 10000u + 1u;
    setup();
    const uint32_t post = clock_us;
    at_delays(post);
    drain(post + 250000u);
    CHECK(tx.find(" LATE30 us=20000 ") != std::string::npos);
    CHECK(tx.find(" LATE250 us=240000 ") != std::string::npos);
    CHECK(tx.find(end("00000")) != std::string::npos);
}

void overdue() {
    setup();
    tick(400137);
    CHECK(hw_samples == 4 && tx.empty() && formats == 0);
    tick(410137);
    CHECK(hw_samples == 5 && tx.empty());
    drain(410137);
    CHECK(tx.find(" LATE30 us=400137 ") != std::string::npos);
    CHECK(tx.find(" LATE250 us=410137 ") != std::string::npos);
}

void tx_limits() {
    setup();
    at_delays(kBeginUs);
    const uint32_t start = kBeginUs + 250000u;
    room = 0;
    tick(start + 1u);
    room = 1;
    tick(start + 2u);
    CHECK(tx.empty());
    room = 2;
    tick(start + 3u);
    CHECK(tx == "D");
    room = 11;
    tick(start + 4u);
    CHECK(tx == "D1 UARTDIAG");
    room = 65;
    tick(start + 5u);
    CHECK(tx.size() == 75);
    room = 128;
    drain(start + 5u);
    for (const auto& block : blocks) {
        CHECK(block.second <= 64);
        CHECK(block.second == 0 || static_cast<int>(block.second) < block.first);
    }
    CHECK(tx.find(end("00000")) != std::string::npos);
    size_t lines = 0;
    for (const char c : tx) {
        if (c == '\n') ++lines;
        else CHECK(c >= ' ' && c <= '~');
    }
    CHECK(lines == 7);
}

void tx_timeout(bool partial) {
    const uint32_t start = std::numeric_limits<uint32_t>::max() - 300u;
    clock_us = start - 250000u - kBeginUs;
    setup();
    at_delays(start - 250000u);
    room = partial ? 2 : 1;
    tick(start + 1u);
    room = 1;
    tick(start + kTxLimitUs - 1u);
    room = 128;
    tick(start + kTxLimitUs); // L'échéance inclusive gagne sur la place libre.
    const auto nblocks = blocks.size();
    drain(start + kTxLimitUs);
    CHECK(tx == (partial ? "D" : ""));
    CHECK(blocks.size() == nblocks);
    CHECK(begun == 1 && driver_samples == 3);
}

void tx_failure(bool final_lf) {
    setup();
    at_delays(kBeginUs);
    // Longueur indépendante, via la grammaire et les 5 captures par défaut.
    if (final_lf) {
        const std::string hardware = " fifo=0 raw=00000000 timeout=0 frame=0 parity=0 break=0 overflow=0 rxd=0 to_en=0 to_thr=0";
        const std::string old = " avail=- overrun=- rxerr=-";
        const std::string now = " avail=0 overrun=0 rxerr=0";
        fail_after = (sample("BOOT") + sample(("FIRST us=0" + hardware + old).c_str())
                      + sample(("PRE us=0" + hardware + old).c_str())
                      + sample(("POST us=137" + hardware + now).c_str())
                      + sample(("LATE30 us=30137" + hardware + now).c_str())
                      + sample(("LATE250 us=250137" + hardware + now).c_str()) + end("00000")).size() - 1;
    } else {
        fail_after = 63;
    }
    const unsigned start = 250000u + kBeginUs;
    drain(start);
    CHECK(tx.size() == fail_after && !tx.empty() && tx.back() != '\n');
    CHECK(tx.find(end("00000")) == std::string::npos);
    fail_after = std::string::npos;
    const auto nblocks = blocks.size();
    const auto saved = tx;
    drain(start + 80u);
    CHECK(tx == saved && blocks.size() == nblocks);
}

void formatting_failure() {
    setup();
    fail_format = true;
    at_delays(kBeginUs);
    drain(kBeginUs + 250000u);
    CHECK(formats > 0 && tx.empty() && blocks.empty());
    fail_format = false;
    const auto n = formats;
    drain(kBeginUs + 250100u);
    CHECK(formats == n && tx.empty());
}
} // namespace

uint32_t micros() { events += 't'; return clock_us; }
uint32_t sim_reg(char reg) {
    events += reg;
    if (reg == 'S') return input.status;
    if (reg == 'I') return input.raw;
    CHECK(reg == 'C');
    ++hw_samples;
    return input.conf;
}
void pinMode(uint8_t pin, uint8_t mode) {
    events += 'p';
    CHECK(hw_samples == 1 && begun == 0 && pin_calls < 3);
    CHECK(pin == (pin_calls == 0 ? 14 : pin_calls == 1 ? 12 : 13));
    CHECK(mode == (pin_calls == 0 ? INPUT_PULLUP : INPUT));
    if (++pin_calls == 1 && clock_us == 100) {
        input = {};
        clock_us += 7;
    }
}
void MockSerial::begin(unsigned long baud, uint8_t config) {
    events += 'B';
    CHECK(++begun == 1 && !in_loop && hw_samples == 2 && pin_calls == 3);
    CHECK(baud == 115200 && config == SERIAL_8N1);
    // Effacement normal par le SDK, puis arrivée éventuelle de nouveaux états.
    input = {};
    clock_us += kBeginUs;
    input = after_begin;
}
int MockSerial::available() {
    events += 'A';
    CHECK(begun == 1 && hw_samples == driver_samples + 3 && driver_samples < 3);
    return input.available;
}
bool MockSerial::hasOverrun() {
    CHECK(begun == 1 && !events.empty() && events.back() == 'A');
    events += 'O';
    return std::exchange(input.overrun, false);
}
bool MockSerial::hasRxError() {
    CHECK(begun == 1 && !events.empty() && events.back() == 'O');
    events += 'R';
    ++driver_samples;
    return std::exchange(input.error, false);
}
int MockSerial::availableForWrite() {
    events += 'W';
    CHECK(in_loop && begun == 1 && hw_samples == 5 && driver_samples == 3);
    capacity = room;
    blocks.emplace_back(room, 0);
    return room;
}
size_t MockSerial::write(uint8_t byte) {
    CHECK(in_loop && !blocks.empty() && capacity > 1);
    if (blocks.empty() || capacity <= 1 || tx.size() == fail_after) return 0;
    --capacity;
    ++blocks.back().second;
    tx += static_cast<char>(byte);
    return 1;
}

extern "C" int __wrap_snprintf(char* dest, size_t count, const char* fmt, ...) {
    CHECK(in_loop && hw_samples == 5 && driver_samples == 3);
    ++formats;
    if (fail_format) return static_cast<int>(count);
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(dest, count, fmt, args);
    va_end(args);
    return n;
}

int main() {
    struct Case { const char* name; void (*run)(); };
    const Case cases[] = {
        {"rapport exact, begin, ordre, clear-on-read, silence final", exact_report},
        {"vide", [] { mask_case(0, 0, "00000", "timeout=0 frame=0 parity=0 break=0 overflow=0"); }},
        {"données seules", [] { mask_case(0, 255, "00002", "timeout=0 frame=0 parity=0 break=0 overflow=0"); }},
        {"UITO seul", [] { mask_case(0x100, 0, "00004", "timeout=1 frame=0 parity=0 break=0 overflow=0"); }},
        {"UIFR seul", [] { mask_case(0x008, 0, "00004", "timeout=0 frame=1 parity=0 break=0 overflow=0"); }},
        {"UIPE seul", [] { mask_case(0x004, 0, "00004", "timeout=0 frame=0 parity=1 break=0 overflow=0"); }},
        {"UIBD seul", [] { mask_case(0x080, 0, "00004", "timeout=0 frame=0 parity=0 break=1 overflow=0"); }},
        {"UIOF seul", [] { mask_case(0x010, 0, "00004", "timeout=0 frame=0 parity=0 break=0 overflow=1"); }},
        {"bits ignorés", [] { mask_case(0xfffffe63u, 0, "00000", "timeout=0 frame=0 parity=0 break=0 overflow=0"); }},
        {"données et inactivité", [] { mask_case(0x100, 1, "00006", "timeout=1 frame=0 parity=0 break=0 overflow=0"); }},
        {"données et trame/parité", [] { mask_case(0x00c, 1, "00006", "timeout=0 frame=1 parity=1 break=0 overflow=0"); }},
        {"combinaison des cinq bits", [] { mask_case(0x19c, 15, "00006", "timeout=1 frame=1 parity=1 break=1 overflow=1"); }},
        {"FIRST différent de PRE", different_first},
        {"wrap de l'horloge", clock_wrap},
        {"loop tardive, passages réels", overdue},
        {"pression TX, marge, plafond et LF", tx_limits},
        {"TX saturée, échéance et wrap", [] { tx_timeout(false); }},
        {"TX partielle, abandon, aucune reprise", [] { tx_timeout(true); }},
        {"échec d'écriture du corps", [] { tx_failure(false); }},
        {"échec d'écriture du LF final", [] { tx_failure(true); }},
        {"troncature de formatage", formatting_failure},
    };
    unsigned total = 0, passed = 0;
    for (const auto& item : cases) {
        ++total;
        // Chaque processus part des mêmes statiques vierges, comme un boot.
        const pid_t child = fork();
        if (child == 0) {
            item.run();
            std::_Exit(failures == 0 ? 0 : 1);
        }
        int status = 0;
        const bool ok = child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (ok) ++passed;
        std::printf("%s : %s\n", ok ? "PASS" : "FAIL", item.name);
        std::fflush(stdout);
    }
    std::printf("Fonctionnel : %u/%u réussis ; %u échecs.\n", passed, total, total - passed);
    return passed == total ? 0 : 1;
}
