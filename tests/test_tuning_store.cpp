// Validation du vrai codage et des erreurs de stockage avec une NVS en mémoire.
#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>

using nvs_handle_t=unsigned;
using esp_err_t=int;
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
constexpr esp_err_t ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NVS_NOT_FOUND=0x1102;
namespace {
enum Failure { None, Init, Open, Read, Write, Commit, Mismatch };
Failure failure{};
std::vector<unsigned char> data,pending;
unsigned writes{},opens{};
bool writing{};
esp_err_t nvs_flash_init() { return failure==Init?ESP_FAIL:ESP_OK; }
esp_err_t nvs_open(const char* ns,nvs_open_mode_t mode,nvs_handle_t* out) {
  assert(!std::strcmp(ns,"rustler_ffb") && !opens);
  if(failure==Open) return ESP_FAIL;
  if(mode==NVS_READONLY && data.empty()) return ESP_ERR_NVS_NOT_FOUND;
  writing=mode==NVS_READWRITE;
  *out=++opens;
  return ESP_OK;
}
void nvs_close(nvs_handle_t handle) {
  assert(handle==1 && opens==1);
  pending.clear();
  --opens;
}
esp_err_t nvs_get_blob(nvs_handle_t handle,const char* key,void* out,std::size_t* n) {
  assert(handle==1 && opens==1 && !writing && !std::strcmp(key,"profiles"));
  if(failure==Read || data.size()>*n) return ESP_FAIL;
  *n=data.size();
  std::memcpy(out,data.data(),*n);
  if(failure==Mismatch) static_cast<unsigned char*>(out)[2]=35;
  return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t handle,const char* key,const void* bytes,std::size_t n) {
  assert(handle==1 && opens==1 && writing && !std::strcmp(key,"profiles") && n==20);
  ++writes;
  if(failure==Write) return ESP_FAIL;
  const auto* r=static_cast<const unsigned char*>(bytes);
  pending.assign(r,r+n);
  return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle) {
  assert(handle==1 && opens==1 && writing && !pending.empty());
  if(failure==Commit) return ESP_FAIL;
  data=pending;
  return ESP_OK;
}
}
#define RC_TUNING_TEST_NVS 1
#include "tuning_store.hpp"

using namespace rc::steer;
void defaults(const Tuning& v) {
  assert(v.active==0);
  auto b=v.profiles[1];
  assert(b.gain_pct==5 && b.center_pct==100 && !b.damping_pct);
  assert(!b.lateral_pct && !b.yaw_pct && !b.road_pct);
  for(auto p:{v.profiles[0],v.profiles[2]}) {
    assert(p.gain_pct==5 && p.center_pct==5 && p.damping_pct==5);
    assert(p.lateral_pct==5 && p.yaw_pct==5 && p.road_pct==5);
  }
}
int main() {
  TuningStore a;
  Tuning v;
  assert(!a.save(v) && a.begin(v));
  defaults(v);
  assert(!opens && !writes);
  v.active=2;
  v.profiles[0]={0,5,10,15,20,25};
  v.profiles[1]={30,35,40,45,50,55};
  v.profiles[2]={60,65,70,75,80,100};
  assert(a.save(v) && a.save(v) && writes==1);
  const std::vector<unsigned char> expected{1,2,0,5,10,15,20,25,30,35,40,45,50,55,60,65,70,75,80,100};
  assert(data==expected && !opens);
  Tuning restored;
  TuningStore restarted;
  assert(restarted.begin(restored) && restored.active==2);
  assert(restarted.save(restored) && writes==1 && data==expected);
  restored.active=3;
  assert(!restarted.save(restored));
  restored.active=2;
  restored.profiles[2].road_pct=105;
  assert(!restarted.save(restored));
  restored.profiles[2].road_pct=99;
  assert(!restarted.save(restored) && writes==1);
  const auto reject=[&] {
    restored=v;
    TuningStore invalid;
    assert(!invalid.begin(restored));
    defaults(restored);
    assert(!invalid.save(v) && !opens && writes==1);
  };
  for(auto f:{Init,Open,Read}) { failure=f; reject(); }
  failure=None;
  for(std::size_t i=0;i<20;++i) {
    data=expected;
    data[i]=i==0?2:i==1?3:12;
    reject();
  }
  data=expected; data.pop_back(); reject();
  data=expected; data.push_back(0); reject();
  data=expected;
  for(auto f:{Open,Read,Write,Commit,Mismatch}) {
    Tuning alt=v;
    alt.profiles[1].yaw_pct=85;
    failure=f;
    assert(!a.save(alt) && !opens);
    failure=None;
    assert(a.save(v) && data==expected && !opens);
  }
  std::puts("NVS simulée : trois profils, gains à 5 %, P2 ressort seul, relecture et erreurs OK");
}
