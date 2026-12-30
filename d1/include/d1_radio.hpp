#pragma once
#include "d1_link.hpp"
#include "radio/session.hpp"
#include <cstring>

namespace d1 {
class Offline final : public rc::radio::Backend {
public:
    bool encrypted_peer_ready() const override { return false; }
    bool try_send(rc::contracts::Bytes) override { return false; }
    bool fresh_nonce(std::uint64_t&) override { return false; }
};

// One NONOS callback context. Never parse frames, log or block in an SDK callback.
template<class Driver> class Radio final : public rc::radio::Backend {
    Driver& sdk_;
    Pair cfg_{};
    inline static Radio* owner_{};
    RxQueue rx_;
    TxSlot tx_;
    bool live_{}, attempted_{};
public:
    explicit Radio(Driver& driver) : sdk_(driver) {}
    Radio(const Radio&)=delete;
    Radio& operator=(const Radio&)=delete;
    ~Radio() { close(); }
    bool begin(const Pair& cfg) {
        if (owner_ || attempted_ || !valid(cfg)) return false;
        attempted_=true;
        cfg_=cfg;
        owner_=this;
        live_=sdk_.open(cfg_,onRx,onTx) && sdk_.paired(cfg_);
        if (!live_) close();
        return live_;
    }
    void close() {
        if (owner_!=this) return;
        live_=false;
        owner_=nullptr;
        sdk_.close();
        rx_.clear();
    }
    bool encrypted_peer_ready() const override {
        return live_ && !rx_.failed() && !tx_.failed() && !tx_.expired(sdk_.millis()) && sdk_.paired(cfg_);
    }
    bool fault() const { return !encrypted_peer_ready(); }
    bool canSend() const { return tx_.idle() && encrypted_peer_ready(); }
    bool pop(Packet& p) { return encrypted_peer_ready() && rx_.pop(p); }
    bool try_send(rc::contracts::Bytes b) override {
        if (!canSend() || !tx_.start(b,sdk_.millis())) return false;
        if (sdk_.send(tx_.data(),tx_.size())) return true;
        // The SDK refused the packet synchronously and did not take ownership.
        // Returning false invalidates the session. A new handshake can reuse this slot.
        tx_.finish(true,sdk_.millis());
        return false;
    }
    bool fresh_nonce(std::uint64_t& v) override {
        v=0;
        return encrypted_peer_ready() && sdk_.nonce(v) && v!=0;
    }
    static void onRx(std::uint8_t* src,std::uint8_t* data,std::uint8_t n) {
        auto* r=owner_;
        if (r && r->live_) r->rx_.push(r->cfg_.station,src,data,n,r->sdk_.millis());
    }
    static void onTx(std::uint8_t* dest,std::uint8_t /*status*/) {
        auto* r=owner_;
        if (r && r->live_) {
            // A completed unicast frees its slot even on RF loss. Only a fresh
            // inbound COMMAND with an accepted telemetry ACK renews the lease.
            const bool ok=dest && std::memcmp(dest,r->cfg_.station.data(),r->cfg_.station.size())==0;
            r->tx_.finish(ok,r->sdk_.millis());
        }
    }
};
} // namespace d1
