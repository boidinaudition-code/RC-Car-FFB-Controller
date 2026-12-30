#pragma once
#include "contracts/ports.hpp"
#include <algorithm>
#include <atomic>

namespace rc::radio {
using Mac=std::array<std::uint8_t,6>;
struct Packet {
  std::array<std::uint8_t,contracts::kMaxDecodedBytes> data{};
  std::size_t size{}; std::uint32_t received_ms{}; std::int8_t rssi{-128};
};
// SPSC : un producteur Wi-Fi sérialisé, un consommateur tâche radio.
// Aucun codec, allocation, attente, log ou actionneur dans le callback.
class Ingress {
 public:
  explicit Ingress(Mac peer) : peer_(peer) {}
  bool push(const Mac& mac, bool encrypted_peer, contracts::Bytes bytes, std::uint32_t ms, int rssi=-128) {
    if(mac!=peer_ || !encrypted_peer || !bytes.data || bytes.size==0 || bytes.size>contracts::kMaxDecodedBytes) {
      rejected_.fetch_add(1,std::memory_order_relaxed); return false;
    }
    const auto w=write_.load(std::memory_order_relaxed);
    if(w-read_.load(std::memory_order_acquire)>=packets_.size()) {
      dropped_.fetch_add(1,std::memory_order_relaxed); loss_.store(true,std::memory_order_release); return false;
    }
    auto& p=packets_[w%packets_.size()];
    std::copy_n(bytes.data,bytes.size,p.data.data()); p.size=bytes.size; p.received_ms=ms;
    p.rssi=(rssi>=-127 && rssi<=0)?static_cast<std::int8_t>(rssi):-128;
    write_.store(w+1,std::memory_order_release); return true;
  }
  std::optional<Packet> pop() {
    const auto r=read_.load(std::memory_order_relaxed);
    if(r==write_.load(std::memory_order_acquire)) return {};
    auto p=packets_[r%packets_.size()]; read_.store(r+1,std::memory_order_release); return p;
  }
  bool take_loss() { return loss_.exchange(false,std::memory_order_acq_rel); }
  std::uint32_t rejected() const { return rejected_.load(std::memory_order_relaxed); }
  std::uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }
 private:
  // IDF N16R8 peut émuler ces atomiques via ses sections critiques
  // (STDATOMIC_S32C1I_SPIRAM_WORKAROUND). Aucune garantie lock-free/temps RF.
  // Objets statiques internes uniquement ; aucun mutex applicatif ni attente de file.
  const Mac peer_; std::array<Packet,8> packets_{};
  std::atomic<std::uint32_t> write_{}, read_{}, rejected_{}, dropped_{};
  std::atomic<bool> loss_{};
};
} // namespace rc::radio
