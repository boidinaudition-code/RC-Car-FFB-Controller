#include "window.hpp"

namespace capture {
void Stats::add(uint32_t value) {
    if (!min_us || value < min_us) min_us = value;
    if (value > max_us) max_us = value;
    sum_us += value;
}

void Window::start(uint32_t now, uint32_t duration_us, bool initial_high) {
    *this = Window{};
    result_.start_us = now;
    result_.duration_us = duration_us;
    last_edge_ = now;
    high_ = initial_high;
}

void Window::reject(Quality quality) {
    result_.quality = quality;
    ++result_.rejected;
}

void Window::edge(uint32_t at, bool high) {
    if (result_.quality != Quality::Pending) return;
    const uint32_t age = at - result_.start_us;
    const uint32_t gap = at - last_edge_;
    ++result_.edges;
    if (age >= result_.duration_us || (result_.edges > 1 && age <= last_edge_ - result_.start_us)) {
        return reject(Quality::Timing);
    }
    if (high == high_) return reject(Quality::Sequence);
    if (gap > kMaxGapUs) return reject(Quality::Gap);
    high_ = high;
    last_edge_ = at;
    if (!high) {
        if (have_rise_) fall_ = at;
        else ++result_.clipped_start;
        return;
    }
    if (have_rise_) {
        const uint32_t period = at - rise_, width = fall_ - rise_;
        if (!width || width >= period) return reject(Quality::Timing);
        // A whole missed pulse may still leave alternating levels. Refuse an
        // abrupt cadence jump in either direction, without assuming a rate.
        if (period > kMaxGapUs || (last_period_ &&
            (2 * period > 3 * last_period_ || 2 * last_period_ > 3 * period))) {
            return reject(Quality::Gap);
        }
        if (!last_period_ && 2 * (rise_ - result_.start_us) > 3 * period) {
            return reject(Quality::Gap);
        }
        result_.high.add(width);
        result_.period.add(period);
        ++result_.samples;
        last_period_ = period;
    }
    rise_ = at;
    have_rise_ = true;
}

Result Window::finish(uint32_t now, Quality external) {
    result_.elapsed_us = now - result_.start_us;
    if (external != Quality::Pending) reject(external);
    if (result_.quality == Quality::Pending) {
        const uint32_t duration = result_.duration_us;
        if (result_.elapsed_us < duration || result_.elapsed_us - duration > kCloseSlackUs) {
            reject(Quality::Timing);
        } else {
            const uint32_t edge_gap = duration - (last_edge_ - result_.start_us);
            const uint32_t rise_gap = duration - (rise_ - result_.start_us);
            if (edge_gap > kMaxGapUs || (last_period_ && 2 * rise_gap > 3 * last_period_) ||
                (high_ && result_.samples && 2 * rise_gap > 3 * result_.high.max_us)) {
                reject(Quality::Gap);
            } else if (result_.samples < 2) {
                reject(Quality::TooFew);
            } else {
                result_.clipped_end = 1; // Last rise has no next rise in the window.
                result_.quality = Quality::Complete;
            }
        }
    }
    return result_;
}
} // namespace capture
