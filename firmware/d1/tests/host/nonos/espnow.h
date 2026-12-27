#pragma once
// Contract double: no RF, no emulation of cryptography.
using esp_now_recv_cb_t=void (*)(uint8_t*,uint8_t*,uint8_t);
using esp_now_send_cb_t=void (*)(uint8_t*,uint8_t);
constexpr uint8_t ESP_NOW_ROLE_COMBO=3;
inline esp_now_recv_cb_t rxCallback=nullptr;
inline esp_now_send_cb_t txCallback=nullptr;
inline bool initialized=false,kokSet=false,peerAdded=false;
inline uint8_t encryptedCount=1;
inline d1::Packet outbound;
inline unsigned transmissions=0;

inline int esp_now_init() { initialized=true; return 0; }
inline int esp_now_set_self_role(uint8_t role) { return role==ESP_NOW_ROLE_COMBO ? 0 : -1; }
inline int esp_now_set_kok(uint8_t* key,uint8_t n) {
    assert(initialized && key && n==testPair.pmk.size() && std::equal(key,key+n,testPair.pmk.begin()));
    kokSet=true;
    return 0;
}
inline void checkPeer(uint8_t* station) {
    assert(station && std::equal(testPair.station.begin(),testPair.station.end(),station));
}
inline int esp_now_add_peer(uint8_t* station,uint8_t role,uint8_t channel,uint8_t* key,uint8_t n) {
    checkPeer(station);
    assert(kokSet && role==ESP_NOW_ROLE_COMBO && channel==testPair.channel);
    assert(key && n==testPair.lmk.size() && std::equal(key,key+n,testPair.lmk.begin()));
    peerAdded=true;
    return 0;
}
inline int esp_now_register_recv_cb(esp_now_recv_cb_t cb) { rxCallback=cb; return 0; }
inline int esp_now_register_send_cb(esp_now_send_cb_t cb) { txCallback=cb; return 0; }
inline int esp_now_get_cnt_info(uint8_t* total,uint8_t* encrypted) {
    assert(peerAdded);
    *total=1; *encrypted=encryptedCount;
    return 0;
}
inline int esp_now_get_peer_channel(uint8_t* station) { checkPeer(station); return testChannel; }
inline int esp_now_get_peer_key(uint8_t* station,uint8_t* key,uint8_t* n) {
    checkPeer(station);
    assert(*n==testPair.lmk.size());
    std::copy(testPair.lmk.begin(),testPair.lmk.end(),key);
    return 0;
}
inline int esp_now_send(uint8_t* station,uint8_t* data,int n) {
    checkPeer(station);
    assert(peerAdded && encryptedCount==1 && txCallback && rxCallback);
    assert(n>0 && size_t(n)<=outbound.bytes.size() && !outbound.size);
    std::copy_n(data,n,outbound.bytes.begin());
    outbound.size=n;
    ++transmissions;
    return 0; // test completes the asynchronous send outside loop()
}
inline int esp_now_unregister_recv_cb() { rxCallback=nullptr; return 0; }
inline int esp_now_unregister_send_cb() { txCallback=nullptr; return 0; }
inline int esp_now_deinit() { initialized=kokSet=peerAdded=false; return 0; }