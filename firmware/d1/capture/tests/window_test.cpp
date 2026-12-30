#include "window.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace capture;

static Result periodic(uint32_t start, uint32_t period, uint32_t w1, uint32_t w2,
                       bool initial_high = false) {
    Window window;
    window.start(start, 1000000, initial_high);
    if (initial_high) window.edge(start + 10, false);
    uint32_t i = 0;
    for (uint32_t t = 100; t < 1000000; t += period, ++i) {
        window.edge(start + t, true);
        const uint32_t fall = t + (i % 2 ? w2 : w1);
        if (fall < 1000000) window.edge(start + fall, false);
    }
    return window.finish(start + 1000000);
}

static void nominal() {
    const auto a = periodic(0, 20000, 1000, 1500);
    assert(a.quality == Quality::Complete && a.samples == 49);
    assert(a.high.min_us == 1000 && a.high.max_us == 1500 && a.high.mean_us(a.samples) == 1244);
    assert(a.period.min_us == 20000 && a.period.max_us == 20000 && a.period.mean_us(a.samples) == 20000);
    assert(a.clipped_start == 0 && a.clipped_end == 1 && a.rejected == 0 && a.edges == 100);
    const auto b = periodic(UINT32_MAX - 1000, 7000, 500, 3000, true);
    assert(b.quality == Quality::Complete && b.samples == 142 && b.clipped_start == 1);
    assert(b.high.min_us == 500 && b.high.max_us == 3000 && b.high.mean_us(b.samples) == 1750);
    assert(b.period.min_us == 7000 && b.period.max_us == 7000);
    assert(b.elapsed_us == 1000000 && b.start_us == UINT32_MAX - 1000);
    const auto c = periodic(9, 9990, 200, 300);
    assert(c.quality == Quality::Complete && c.clipped_end == 1); // boundary cuts a high
}

static void reject() {
    Window w;
    w.start(0, 1000000, false);
    assert(w.finish(1000000).quality == Quality::Gap);

    w.start(0, 1000000, false);
    w.edge(10, false); // orphan, not a cut of a high at the start
    assert(w.finish(1000000).quality == Quality::Sequence);
    w.start(0, 1000000, false);
    w.edge(10, true);
    w.edge(10, false);
    assert(w.finish(1000000).quality == Quality::Timing);
    w.start(UINT32_MAX - 3, 1000000, false);
    w.edge(5, true);
    w.edge(4, false);
    assert(w.finish(999996).quality == Quality::Timing);
    w.start(0, 1000000, true);
    w.edge(20, false);
    assert(w.finish(500000).quality == Quality::Timing); // shortened window
    w.start(0, 1000000, false);
    assert(w.finish(1005001).quality == Quality::Timing); // stalled consumer
    w.start(0, 1000000, false);
    w.edge(1000000, true);
    assert(w.finish(1000000).quality == Quality::Timing); // exclusive end

    for (const auto why : {Quality::Overflow, Quality::NcOpen, Quality::Stop, Quality::Exit, Quality::Uart}) {
        w.start(500, 1000000, false);
        w.edge(510, true);
        w.edge(512, true); // explicit interruption takes priority over sequence fault
        const auto result = w.finish(530, why);
        assert(result.quality == why && result.elapsed_us == 30 && result.rejected > 0);
    }
}

static void loss() {
    Window w;
    w.start(0, 1000000, false);
    for (uint32_t t = 100; t < 1000000; t += 20000) {
        if (t == 60100) continue; // one whole pulse missing, levels still alternate
        w.edge(t, true);
        w.edge(t + 1000, false);
    }
    assert(w.finish(1000000).quality == Quality::Gap);
    w.start(0, 1000000, false);
    for (uint32_t t = 100; t < 960000; t += 20000) {
        w.edge(t, true);
        w.edge(t + 1000, false);
    }
    assert(w.finish(1000000).quality == Quality::Gap); // short final silence, detected by cadence
    w.start(0, 1000000, false);
    w.edge(100, true);
    w.edge(1100, false);
    w.edge(20100, true);
    w.edge(40100, true);
    assert(w.finish(1000000).quality == Quality::Sequence); // lost fall
}

int main() {
    nominal();
    loss();
    reject();
    std::puts("window: nominal, boundaries, loss, stops, anomalies and wrap OK");
}
