#include "radio/esp_now_backend.hpp"
#include "esp_attr.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include <cstring>

namespace rc::radio {
namespace {
std::atomic<EspNowBackend*> active{};
void wipe(void* data, std::size_t n) {
  auto* p=static_cast<volatile std::uint8_t*>(data);
  while(n--) *p++=0;
}
}
EspNowBackend* EspNowBackend::start_local(const LocalPairing& c) {
  if(!valid_pairing(c) || active.load(std::memory_order_acquire)) return nullptr;
  // Pas de destruction/reconfiguration à chaud : callbacks gardent une adresse à vie de boot.
  // Aucun heap/PSRAM pour les tampons RX ni les atomiques des callbacks.
  static DRAM_ATTR EspNowBackend instance(c.peer);
  auto& b=instance; b.channel_=c.channel;
  // Réservation avant tout accès SDK : échec => reboot local sûr, jamais mélange de pairs/clés.
  active.store(&b,std::memory_order_release);
  std::uint8_t channel{}; wifi_second_chan_t second{};
  if(esp_wifi_get_channel(&channel,&second)!=ESP_OK || channel!=c.channel ||
     esp_wifi_get_mac(WIFI_IF_STA,b.local_mac_.data())!=ESP_OK || b.local_mac_==c.peer) return nullptr;
  if(esp_now_init()!=ESP_OK) return nullptr;
  esp_now_peer_info_t peer{};
  std::copy(c.peer.begin(),c.peer.end(),peer.peer_addr);
  std::copy(c.lmk.begin(),c.lmk.end(),peer.lmk);
  peer.channel=c.channel; peer.ifidx=WIFI_IF_STA; peer.encrypt=true;
  bool ok=esp_now_set_pmk(c.pmk.data())==ESP_OK && esp_now_add_peer(&peer)==ESP_OK;
  wipe(peer.lmk,sizeof(peer.lmk));
  ok=ok && esp_now_register_recv_cb(on_receive)==ESP_OK && esp_now_register_send_cb(on_sent)==ESP_OK;
  if(!ok) {
    esp_now_unregister_recv_cb(); esp_now_unregister_send_cb(); esp_now_deinit();
    // Pas de retry de provisioning sur une instance partiellement initialisée : reboot local sûr.
    return nullptr;
  }
  b.ready_.store(true,std::memory_order_release); return &b;
}
bool EspNowBackend::encrypted_peer_ready() const {
  if(!ready_.load(std::memory_order_acquire)) return false;
  esp_now_peer_info_t p{};
  const bool found=esp_now_get_peer(peer_.data(),&p)==ESP_OK;
  std::uint8_t channel{}; wifi_second_chan_t second{};
  const bool ok=found && p.encrypt && p.channel==channel_ && p.ifidx==WIFI_IF_STA &&
      std::equal(peer_.begin(),peer_.end(),p.peer_addr) &&
      esp_wifi_get_channel(&channel,&second)==ESP_OK && channel==channel_;
  wipe(p.lmk,sizeof(p.lmk)); return ok;
}
bool EspNowBackend::fresh_nonce(std::uint64_t& out) {
  if(!encrypted_peer_ready()) return false;
  esp_fill_random(&out,sizeof(out)); return out!=0;
}
bool EspNowBackend::try_send(Bytes bytes) {
  if(!bytes.data || bytes.size==0 || bytes.size>kMaxDecodedBytes || !encrypted_peer_ready()) return false;
  bool expected=false;
  if(!in_flight_.compare_exchange_strong(expected,true,std::memory_order_acq_rel)) return false;
  // IDF copie avant retour (esp_now.h v5.4.2). Pas de file ni retry de mouvement.
  if(esp_now_send(peer_.data(),bytes.data,bytes.size)!=ESP_OK) {
    in_flight_.store(false,std::memory_order_release); tx_failed_.fetch_add(1,std::memory_order_relaxed);
    failed_.store(true,std::memory_order_release); return false;
  }
  return true;
}
void EspNowBackend::on_sent(const std::uint8_t* mac, esp_now_send_status_t status) {
  auto* b=active.load(std::memory_order_acquire); if(!b) return;
  const bool expected=mac && std::equal(b->peer_.begin(),b->peer_.end(),mac)
      && b->in_flight_.load(std::memory_order_acquire);
  // Une perte RF isolée sur le bon pair ne remet pas la session à zéro.
  // Aucun renvoi différé. Les délais COMMAND / ACK restent inchangés.
  if(!expected || status!=ESP_NOW_SEND_SUCCESS)
    b->tx_failed_.fetch_add(1,std::memory_order_relaxed);
  if(!expected) b->failed_.store(true,std::memory_order_release);
  b->in_flight_.store(false,std::memory_order_release);
}
void EspNowBackend::on_receive(const esp_now_recv_info_t* info, const std::uint8_t* data, int length) {
  auto* b=active.load(std::memory_order_acquire); if(!b) return;
  Mac src{}; if(info && info->src_addr) std::copy_n(info->src_addr,src.size(),src.data());
  // L'API IDF ne donne pas de bit CCMP par paquet. Le pilote possède le pair encrypt=true ;
  // la preuve cryptographique RX appartient au SDK, pas au CRC ni à ce booléen.
  const bool allowed=b->ready_.load(std::memory_order_acquire) && info && info->des_addr &&
      std::equal(b->local_mac_.begin(),b->local_mac_.end(),info->des_addr);
  b->ingress_.push(src,allowed,{data,length>0 ? static_cast<std::size_t>(length) : 0},
      static_cast<std::uint32_t>(esp_timer_get_time()/1000),
      info && info->rx_ctrl ? int(info->rx_ctrl->rssi) : -128);
}
std::uint32_t EspNowBackend::poll(Session& session, std::uint32_t now) {
  // Keep the callback's original receipt time. Refresh the deadline clock
  // after dequeue, even if a callback crossed a millisecond or u32 rollover.
  const auto advance=[&]() {
    const auto t=static_cast<std::uint32_t>(esp_timer_get_time()/1000);
    if(sequence_newer(t,now)) now=t;
    return now;
  };
  const bool loss=ingress_.take_loss(); const bool failed=failed_.exchange(false,std::memory_order_acq_rel);
  if(loss || failed || !encrypted_peer_ready()) {
    session.invalidate();
    for(unsigned i=0;i<8;++i) if(!ingress_.pop()) break;
    return advance();
  }
  session.tick(advance());
  for(unsigned i=0;i<8;++i) {
    auto p=ingress_.pop(); if(!p) break;
    session.receive_at({p->data.data(),p->size},p->received_ms,advance(),p->rssi);
  }
  const auto before=now;
  if(advance()!=before) session.tick(now);
  return now;
}
} // namespace rc::radio
