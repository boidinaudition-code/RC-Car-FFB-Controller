#include "console.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

using namespace capture;

namespace {
Command line(Console& parser, std::string_view text, uint32_t now = 0) {
    Command result;
    for (char c : text) {
        assert(result.op == Op::None);
        result = parser.feed(now, static_cast<uint8_t>(c));
    }
    return result;
}
void err(Console& p, std::string_view input, std::string_view code, uint32_t id = 0) {
    const auto cmd = line(p, input);
    assert(cmd.op == Op::Invalid && cmd.req_id == id && cmd.error == code);
}
} // namespace

int main() {
    Console p;
    assert(line(p, "STOP\r\n").op == Op::Stop);
    assert(line(p, "STOP\n").op == Op::Stop);
    err(p, "STOP x\n", "BAD_SYNTAX");
    err(p, " STOP\n", "BAD_SYNTAX");
    err(p, "STOP\rX\n", "BAD_SYNTAX");
    err(p, "stop\n", "BAD_SYNTAX");
    err(p, "0 status\n", "BAD_SYNTAX");
    err(p, "01 status\n", "BAD_SYNTAX");
    err(p, "4294967296 status\n", "BAD_SYNTAX");
    err(p, "7\tstatus\n", "BAD_SYNTAX");
    err(p, "7  status\n", "BAD_SYNTAX", 7);
    err(p, "7 status \n", "BAD_SYNTAX", 7);
    err(p, "7 status a\n", "BAD_ARG", 7);
    err(p, "7 status $(ls)\n", "BAD_SYNTAX", 7);
    err(p, "7 service enter\n", "NOT_ISOLATED", 7);
    err(p, "7 capture pwm 2 extra\n", "BAD_ARG", 7);
    err(p, std::string_view("7 status\0STOP\n", 14), "BAD_SYNTAX");
    err(p, std::string(126, '9') + "\r\n", "BAD_SYNTAX");
    err(p, std::string("1 ") + std::string(125, 'x') + "\r\n", "UNKNOWN_CMD", 1); // Exactly 128 before LF.
    err(p, std::string("1 ") + std::string(126, 'x') + "\r\n", "BAD_LENGTH");
    err(p, std::string("7 status") + std::string(120, 'a') + "STOP\n", "BAD_LENGTH");
    assert(line(p, "8 service enter isolated\r\n").op == Op::Enter);
    assert(line(p, "4294967295 status\n").req_id == UINT32_MAX);
    assert(line(p, "9 capture pwm 10\n").seconds == 10);
    assert(line(p, "9 capture pwm 1\n").seconds == 1);

    const uint32_t t = UINT32_MAX - 1000;
    assert(line(p, "ST", t).op == Op::None);
    assert(line(p, "OP\n", t + 249999).op == Op::Stop);
    assert(line(p, "2 stat", t).op == Op::None);
    const auto expired = line(p, "us\n", t + 250000);
    assert(expired.op == Op::Invalid && std::string_view(expired.error) == "EXPIRED");
    assert(line(p, "10 status\n", t + 250001).op == Op::Status);
    p.poison();
    err(p, "1 service enter isolated\n", "IO_ERROR");
    assert(line(p, "11 service exit\n").op == Op::Exit);
    std::puts("console: exact framing, bounds, rejection, resync, timeout and wrap OK");
}
