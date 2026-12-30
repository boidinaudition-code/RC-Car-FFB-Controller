#pragma once
#include "contracts/types.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#ifdef ESP_PLATFORM
#include "nvs.h"
#include "nvs_flash.h"
#endif

namespace rc::steer {
struct Tuning {
  std::array<contracts::ProfileSettings,3> profiles{{
    {5,5,5,5,5,5},    // P1, tous les effets au premier cran.
    {5,100,0,0,0,0},  // P2, ressort seul pour comparer au banc V5.3.
    {5,5,5,5,5,5}     // P3, second profil libre.
  }};
  std::uint8_t active{}; // P1 = 0, P2 = 1, P3 = 2.
};

#if defined(ESP_PLATFORM) || defined(RC_TUNING_TEST_NVS)
// Un enregistrement NVS pour l'ensemble. L'armement et l'autorisation
// du retour de force ne sont jamais restaurés. Ne pas effacer la NVS.
class TuningStore {
  using Record=std::array<std::uint8_t,20>;
  static constexpr const char* ns="rustler_ffb";
  static constexpr const char* key="profiles";
  static constexpr std::uint8_t schema=1;
  bool ready_{};
  Record saved_{};

  static bool valid(const Record& bytes) {
    if(bytes[0]!=schema || bytes[1]>=3) return false;
    for(std::size_t i=2;i<bytes.size();++i)
      if(bytes[i]>100 || bytes[i]%5) return false;
    return true;
  }
  static Record encode(const Tuning& t) {
    Record r{schema,t.active};
    std::size_t i=2;
    for(const auto& p:t.profiles) {
      r[i++]=p.gain_pct;
      r[i++]=p.center_pct;
      r[i++]=p.damping_pct;
      r[i++]=p.lateral_pct;
      r[i++]=p.yaw_pct;
      r[i++]=p.road_pct;
    }
    return r;
  }
  static esp_err_t read(Record& bytes) {
    nvs_handle_t h{};
    auto result=nvs_open(ns,NVS_READONLY,&h);
    if(result!=ESP_OK) return result;
    std::size_t size=bytes.size();
    result=nvs_get_blob(h,key,bytes.data(),&size);
    nvs_close(h);
    if(result!=ESP_OK) return result;
    return size==bytes.size() && valid(bytes) ? ESP_OK : ESP_FAIL;
  }

 public:
  bool begin(Tuning& dst) {
    ready_=false;
    saved_={};
    dst=Tuning{};
    if(nvs_flash_init()!=ESP_OK) return false;
    Record r{};
    const auto result=read(r);
    if(result==ESP_OK) {
      dst.active=r[1];
      std::size_t i=2;
      for(auto& p:dst.profiles) {
        p={r[i],r[i+1],r[i+2],r[i+3],r[i+4],r[i+5]};
        i+=6;
      }
      saved_=r;
    } else if(result!=ESP_ERR_NVS_NOT_FOUND) return false;
    ready_=true;
    return true;
  }

  // Appeler après validation, uniquement à l'arrêt et hors effet actif.
  bool save(const Tuning& t) {
    const auto bytes=encode(t);
    if(!ready_ || !valid(bytes)) return false;
    if(bytes==saved_) return true;
    nvs_handle_t h{};
    if(nvs_open(ns,NVS_READWRITE,&h)!=ESP_OK) return false;
    saved_={}; // Après un échec, ne jamais présumer que l'ancienne valeur subsiste.
    const bool ok=nvs_set_blob(h,key,bytes.data(),bytes.size())==ESP_OK &&
                  nvs_commit(h)==ESP_OK;
    nvs_close(h);
    Record check{};
    if(!ok || read(check)!=ESP_OK || check!=bytes) return false;
    saved_=check;
    return true;
  }
};
#endif
} // namespace rc::steer
