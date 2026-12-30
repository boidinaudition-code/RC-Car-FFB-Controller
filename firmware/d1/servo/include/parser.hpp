#pragma once
#include "model.hpp"
#include <string_view>

namespace servo_bench {
using Text = std::string_view;
enum class Verb : uint8_t { Invalid, Stop, Help, Version, Status, Health, Pwm, Enter, Exit,
                            Prepare, Confirm, Hold, Cancel, Unsupported };
struct Request {
    uint32_t id = 0, seq = 0;
    Ms rx = 0;
    Verb verb = Verb::Invalid;
    Code error = Code::BadSyntax;
    Preset preset = Preset::Center;
    Token token{};
};
inline bool decimal(Text s, uint32_t& v) {
    if (s.empty() || s[0] == '0') return false;
    uint32_t n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<uint32_t>(c - '0');
        if (n > (UINT32_MAX - digit) / 10) return false;
        n = n * 10 + digit;
    }
    v = n;
    return true;
}
inline bool decode_token(Text s, Token& token) {
    if (s.size() != 32) return false;
    auto hex = [](char c) { return c >= '0' && c <= '9' ? c-'0' : c >= 'a' && c <= 'f' ? c-'a'+10 : -1; };
    for (size_t i = 0; i < token.size(); ++i) {
        const int hi = hex(s[i * 2]), lo = hex(s[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        token[i] = static_cast<uint8_t>(hi * 16 + lo);
    }
    return token != Token{};
}
inline Request parse(Text line, Ms rx) {
    Request r;
    r.rx = rx;
    if (line == "STOP") { r.verb = Verb::Stop; return r; }
    std::array<Text, 5> word{};
    size_t count = 0;
    for (;;) {
        const auto end = line.find(' ');
        if (line.empty() || end == 0) return r;
        if (count < word.size()) word[count] = line.substr(0, end);
        ++count;
        if (end == Text::npos) break;
        line.remove_prefix(end + 1);
    }
    r.error = Code::BadArg;
    if (!decimal(word[0], r.id)) return r;
    const auto a = word[1], b = word[2], c = word[3], d = word[4];
    if (count == 2 && a == "help") r.verb = Verb::Help;
    else if (count == 2 && a == "version") r.verb = Verb::Version;
    else if (count == 2 && a == "status") r.verb = Verb::Status;
    else if (count == 2 && a == "health") r.verb = Verb::Health;
    else if (count == 3 && a == "pwm" && b == "status") r.verb = Verb::Pwm;
    else if (count == 4 && a == "service" && b == "enter" && c == "isolated") r.verb = Verb::Enter;
    else if (count == 3 && a == "service" && b == "exit") r.verb = Verb::Exit;
    else if (count == 3 && a == "bench" && b == "cancel") r.verb = Verb::Cancel;
    else if (a == "bench" && b == "prepare") {
        if (count != 5) return r;
        if (c == "servo") {
            if (d == "center") r.preset = Preset::Center;
            else if (d == "left") r.preset = Preset::Left;
            else if (d == "right") r.preset = Preset::Right;
            else return r;
            r.verb = Verb::Prepare;
        } else if ((c == "esc" && (d == "neutral" || d == "forward_signal")) ||
                   (c == "ffb" && (d == "positive" || d == "negative" || d == "zero"))) {
            r.verb = Verb::Unsupported;
        }
    } else if (a == "bench" && (b == "confirm" || b == "hold")) {
        if (count != (b == "confirm" ? 4u : 5u) || !decode_token(c, r.token)) return r;
        if (b == "hold" && !decimal(d, r.seq)) return r;
        r.verb = b == "hold" ? Verb::Hold : Verb::Confirm;
    } else if (a == "capture") {
        uint32_t seconds = 0;
        if (count == 4 && (b == "pwm" || b == "usb" || b == "imu" || b == "radio" || b == "ui") &&
            decimal(c, seconds) && seconds <= 10) r.verb = Verb::Unsupported;
    } else if (a == "ui" && b == "pattern") {
        if (count == 4 && (c == "red" || c == "green" || c == "blue" || c == "white" ||
                           c == "black" || c == "grid")) r.verb = Verb::Unsupported;
    } else if (count == 3 && ((a == "config" && b == "check") ||
               (a == "usb" && (b == "describe" || b == "axes")) ||
               ((a == "imu" || a == "radio" || a == "ui" || a == "ffb") && b == "status"))) {
        r.verb = Verb::Unsupported;
    } else {
        r.error = Code::UnknownCmd;
    }
    return r;
}

class Framing {
public:
    void expire(Ms now) {
        if (discard_ == Code::Ok && used_ && elapsed(now, start_) >= 250) discard_ = Code::BadSyntax;
    }
    void fault() { discard_ = Code::IoError; }
    bool ingest(Ms now, Ms rx, uint8_t byte, Request& result) {
        expire(now);
        if (byte == '\n') {
            if (discard_ != Code::Ok) { result = {}; result.error = discard_; }
            else {
                const size_t length = used_ && line_[used_ - 1] == '\r' ? used_ - 1 : used_;
                result = parse(Text(line_.data(), length), rx);
            }
            line_.fill('\0');
            used_ = 0;
            discard_ = Code::Ok;
            return true;
        }
        if (discard_ != Code::Ok) return false;
        if (!used_) start_ = now;
        if (used_ == line_.size()) discard_ = Code::BadLength;
        else if ((byte != '\r' && (byte < 0x20 || byte > 0x7e)) ||
                 (used_ && line_[used_ - 1] == '\r')) discard_ = Code::BadSyntax;
        else line_[used_++] = static_cast<char>(byte);
        return false;
    }
private:
    std::array<char, 128> line_{};
    size_t used_ = 0;
    Ms start_ = 0;
    Code discard_ = Code::Ok;
};
} // namespace servo_bench
