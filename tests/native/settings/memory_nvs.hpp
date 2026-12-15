#pragma once
#include "settings/storage.hpp"
#include <map>
#include <string>
#include <vector>
namespace rc::settings::test {
// NVS synthétique : un blob est ancien ou complet après reboot ; les échecs
// peuvent avoir persisté avant de perdre l'acquittement (commit incertain).
struct MemoryNvs : BlobIo {
  std::map<std::string,std::vector<std::uint8_t>> durable, staged;
  int operations{}, writes{}, commits{}, fail_at{-1}; bool persist_on_failure{}, persist_on_write{};
  IoRead read(const char* key, MutableBytes out) override {
    if(++operations==fail_at) return {IoStatus::Error,0};
    const auto it=durable.find(key); if(it==durable.end()) return {IoStatus::Absent,0};
    if(it->second.size()>out.size) return {IoStatus::Error,0};
    std::copy(it->second.begin(),it->second.end(),out.data); return {IoStatus::Ok,it->second.size()};
  }
  bool write(const char* key, Bytes b) override {
    ++writes;
    const bool fail=++operations==fail_at;
    if(persist_on_write && (!fail || persist_on_failure)) durable[key]={b.data,b.data+b.size};
    if(fail) return false;
    staged[key]={b.data,b.data+b.size}; return true;
  }
  bool commit() override {
    ++commits;
    bool fail=++operations==fail_at;
    if(!fail || persist_on_failure) for(const auto& item:staged) durable[item.first]=item.second;
    staged.clear(); return !fail;
  }
  void power_loss() {staged.clear(); fail_at=-1;}
};
}
