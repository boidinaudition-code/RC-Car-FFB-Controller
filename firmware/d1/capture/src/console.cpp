#include "console.hpp"
#include <cstring>

namespace capture {
namespace {
constexpr unsigned kLineMax = 128;
constexpr uint32_t kTimeoutUs = 250000;

Command invalid(uint32_t id, const char* code) { return {Op::Invalid, id, 0, code}; }
bool digit(char c) { return c >= '0' && c <= '9'; }

Command parse(const char* line) {
    if (!std::strcmp(line, "STOP")) return {Op::Stop};
    const char* p = line;
    uint32_t id = 0;
    if (*p < '1' || *p > '9') return invalid(0, "BAD_SYNTAX");
    while (digit(*p)) {
        const unsigned n = *p++ - '0';
        if (id > (UINT32_MAX - n) / 10) return invalid(0, "BAD_SYNTAX");
        id = id * 10 + n;
    }
    if (*p++ != ' ') return invalid(0, "BAD_SYNTAX");
    for (const char* q = p; *q; ++q) {
        if (*q == ' ' && (q == p || q[1] == ' ' || q[1] == '\0')) return invalid(id, "BAD_SYNTAX");
        if (*q == '\\' || *q == '"' || *q == '\'' || *q == ';' || *q == '$' || *q == '`' ||
            *q == '|' || *q == '/' || *q == '<' || *q == '>' || *q == '&') return invalid(id, "BAD_SYNTAX");
    }
    if (!*p) return invalid(id, "BAD_SYNTAX");
    if (!std::strcmp(p, "status")) return {Op::Status, id};
    if (!std::strcmp(p, "service enter isolated")) return {Op::Enter, id};
    if (!std::strcmp(p, "service exit")) return {Op::Exit, id};
    if (!std::strncmp(p, "capture pwm ", 12)) {
        const char* s = p + 12;
        if (!std::strcmp(s, "10")) return {Op::Capture, id, 10};
        if (*s >= '1' && *s <= '9' && !s[1]) return {Op::Capture, id, uint32_t(*s - '0')};
        return invalid(id, "BAD_ARG");
    }
    if (!std::strcmp(p, "service enter")) return invalid(id, "NOT_ISOLATED");
    if (!std::strcmp(p, "service") || !std::strncmp(p, "service ", 8) ||
        !std::strncmp(p, "status ", 7) || !std::strcmp(p, "capture") ||
        !std::strncmp(p, "capture ", 8)) return invalid(id, "BAD_ARG");
    return invalid(id, "UNKNOWN_CMD");
}
} // namespace

void Console::expire(uint32_t now_us) {
    if (length_ && !error_ && now_us - first_us_ >= kTimeoutUs) error_ = "EXPIRED";
}

void Console::poison() {
    length_ = 0;
    error_ = "IO_ERROR"; // Never interpret the suffix of a line after a transport loss.
}

Command Console::feed(uint32_t now_us, uint8_t byte) {
    expire(now_us);
    if (byte == '\n') {
        unsigned len = length_;
        if (len && line_[len - 1] == '\r') --len;
        line_[len] = '\0';
        const Command cmd = error_ ? invalid(0, error_) : parse(line_);
        length_ = 0;
        error_ = nullptr;
        return cmd;
    }
    if (error_) return {};
    if (!length_) first_us_ = now_us;
    if (length_ == kLineMax) error_ = "BAD_LENGTH";
    else if ((byte != '\r' && (byte < 0x20 || byte > 0x7e)) ||
             (length_ && line_[length_ - 1] == '\r')) error_ = "BAD_SYNTAX";
    else line_[length_++] = static_cast<char>(byte);
    return {};
}
} // namespace capture
