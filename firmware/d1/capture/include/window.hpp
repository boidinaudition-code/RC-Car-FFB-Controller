#pragma once
#include <cstdint>

namespace capture {
constexpr uint32_t kMaxGapUs = 100000; // Limit of observation, not a servo specification.
constexpr uint32_t kCloseSlackUs = 5000;

enum class Quality {
    Complete, Pending, TooFew, Gap, Sequence, Timing, Overflow, Stop, NcOpen, Exit, Uart
};

struct Stats {
    uint32_t min_us = 0, max_us = 0;
    uint64_t sum_us = 0;
    void add(uint32_t value);
    uint32_t mean_us(uint32_t count) const { return count ? sum_us / count : 0; }
};

struct Result {
    Quality quality = Quality::Pending;
    uint32_t start_us = 0, duration_us = 0, elapsed_us = 0;
    uint32_t samples = 0, edges = 0, clipped_start = 0, clipped_end = 0, rejected = 0;
    Stats high, period;
};

class Window {
public:
    void start(uint32_t now, uint32_t duration_us, bool initial_high);
    void edge(uint32_t at, bool high);
    Quality quality() const { return result_.quality; }
    Result finish(uint32_t now, Quality external = Quality::Pending);
private:
    void reject(Quality quality);
    Result result_{};
    uint32_t last_edge_ = 0, rise_ = 0, fall_ = 0, last_period_ = 0;
    bool high_ = false, have_rise_ = false;
};
} // namespace capture
