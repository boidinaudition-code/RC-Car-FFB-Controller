#pragma once
#include <cstdint>

namespace capture {
enum class Op { None, Stop, Status, Enter, Exit, ExitAck, Capture, Invalid };
struct Command {
    Op op = Op::None;
    uint32_t req_id = 0;
    uint32_t seconds = 0;
    const char* error = nullptr;
};

class Console {
public:
    Command feed(uint32_t now_us, uint8_t byte);
    void expire(uint32_t now_us);
    void poison();
    bool in_line() const { return length_ || error_; }
private:
    uint32_t first_us_ = 0;
    unsigned length_ = 0;
    char line_[129]{};
    const char* error_ = nullptr;
};
} // namespace capture
