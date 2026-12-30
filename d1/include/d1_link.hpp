#pragma once
#include "radio/session.hpp"
#include <array>
#include <atomic>
#include <cstring>

namespace d1 {
using Mac = std::array<std::uint8_t,6>;
using Key = std::array<std::uint8_t,16>;
struct Pair { Mac station, car; std::uint8_t channel; Key pmk, lmk; bool isolated; };
inline bool valid(const Pair& p) {
    return p.isolated && p.channel >= 1 && p.channel <= 11 &&
        !(p.station[0] & 1) && !(p.car[0] & 1) && p.station != p.car &&
        p.station != Mac{} && p.car != Mac{} &&
        p.pmk != p.lmk && p.pmk != Key{} && p.lmk != Key{};
}
using Buffer = std::array<std::uint8_t, rc::contracts::kMaxDecodedBytes>;
static_assert(rc::contracts::kMaxDecodedBytes <= 250, "ESP-NOW v1 MTU");
struct Packet { Buffer bytes{}; std::uint32_t ms{}; std::size_t size{}; };

// Single producer (NONOS WiFi task), single consumer (loop). No decoder,
// logging, storage, retry, allocation or I2C inside a WiFi callback.
class RxQueue {
public:
    static constexpr unsigned capacity=6;
    void push(const Mac& expected, const std::uint8_t* src, const std::uint8_t* data,
              std::size_t n, std::uint32_t ms) {
        if (!src || !data || !n || n > Buffer{}.size() || failed() ||
            std::memcmp(src,expected.data(),expected.size())) return;
        const unsigned i=head_.load(std::memory_order_relaxed);
        if (next(i)==tail_.load(std::memory_order_acquire)) {
            lost_.store(true,std::memory_order_release); return;
        }
        auto& p=queue_[i]; p.size=n; p.ms=ms;
        std::memcpy(p.bytes.data(),data,n);
        head_.store(next(i),std::memory_order_release);
    }
    bool pop(Packet& out) {
        const unsigned i=tail_.load(std::memory_order_relaxed);
        if (failed() || i==head_.load(std::memory_order_acquire)) return false;
        out=queue_[i]; tail_.store(next(i),std::memory_order_release);
        return !failed();
    }
    bool failed() const { return lost_.load(std::memory_order_acquire); }
    void clear() {
        tail_.store(head_.load(std::memory_order_acquire),std::memory_order_release);
        lost_.store(false,std::memory_order_release);
    }
private:
    static unsigned next(unsigned i) { return i==capacity ? 0 : i+1; }
    Packet queue_[capacity+1]{};
    std::atomic<unsigned> head_{0},tail_{0};
    std::atomic<bool> lost_{false};
};

// The radio library owns one immutable copy until its completion callback.
// A missing, late or misaddressed completion is terminal until an explicit reset:
// the SDK callback does not include an application-level cookie.
class TxSlot {
    enum Phase : unsigned { Idle, Busy, Error };
public:
    bool idle() const { return phase_.load()==Idle; }
    bool failed() const { return phase_.load()==Error; }
    bool expired(std::uint32_t ms) const {
        return phase_.load()==Busy && ms-started_>=rc::radio::kCommandTimeoutMs;
    }
    bool start(rc::contracts::Bytes b, std::uint32_t ms) {
        if (!idle() || !b.data || !b.size || b.size>buf_.size()) return false;
        std::memcpy(buf_.data(),b.data,b.size); length_=b.size; started_=ms;
        phase_.store(Busy); return true;
    }
    void finish(bool ok,std::uint32_t ms) {
        phase_.store(ok && phase_.load()==Busy && !expired(ms) ? Idle : Error);
    }
    std::uint8_t* data() { return buf_.data(); }
    int size() const { return static_cast<int>(length_); }
private:
    std::atomic<unsigned> phase_{Idle};
    Buffer buf_{}; std::size_t length_{}; std::uint32_t started_{};
};

// Open on the first observation/edge. Delay *only* the return to closed.
class StopLatch {
public:
    bool poll(bool low, std::uint32_t edges, std::uint32_t now) {
        if (!low || !candidate_ || edges!=edges_) {
            since_=now; edges_=edges; candidate_=low; closed_=false;
        } else if (now-since_>=30) closed_=true;
        return closed_;
    }
    bool closed() const { return closed_; }
private:
    std::uint32_t since_{},edges_{};
    bool closed_{},candidate_{};
};
} // namespace d1
