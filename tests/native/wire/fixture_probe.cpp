#include "wire/codec.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <vector>
using namespace rc::contracts;
int main() {
  rc::wire::Codec codec;
  int link, direction;
  std::string hex;
  while(std::cin >> link >> direction >> hex) {
    std::vector<std::uint8_t> b;
    for(std::size_t i=0;i<hex.size();i+=2) b.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i,2),nullptr,16)));
    std::array<std::uint8_t,130> out{};
    Result<std::size_t> encoded;
    Reject error;
    const auto d=static_cast<Direction>(direction);
    if(link==0) {
      const auto r=codec.decode_radio({b.data(),b.size()},d); error=r.error;
      if(r.value) encoded=codec.encode_radio(*r.value,d,{out.data(),out.size()});
    } else if(link==2) {
      // Fixture sans séparateur : vérifier le vrai flux, jamais amputer le COBS.
      rc::wire::UartReceiver rx;
      const auto require=[](bool ok) {
        if(!ok) { std::cerr << "UART stream assertion failed\n"; std::exit(2); }
      };
      const auto replay=[&]() {
        for(const auto byte:b) require(!rx.feed(byte,d));
        const auto r=rx.feed(0,d);
        require(r && r->value && r->error==Reject::None);
        require(r->value->header.type==UartType::Snapshot);
        const auto e=codec.encode_uart(*r->value,d,{out.data(),out.size()});
        require(e.value && *e.value==b.size()+1);
        require(std::equal(b.begin(),b.end(),out.begin()) && out[b.size()]==0);
        require(!rx.feed(0,d));  // Pas de seconde livraison au séparateur vide.
        return e;
      };
      encoded=replay();  // Zéro résultat avant 00, exactement un SNAPSHOT après.
      for(std::size_t length=1;length<b.size();++length) {
        for(std::size_t i=0;i<length;++i) require(!rx.feed(b[i],d));
        const auto rejected=rx.feed(0,d);
        require(rejected && !rejected->value && rejected->error!=Reject::None);
        replay();  // Reprise immédiate après chaque préfixe tronqué.
      }
      require(!rx.feed(2,d));  // COBS incomplet.
      const auto malformed=rx.feed(0,d);
      require(malformed && !malformed->value && malformed->error!=Reject::None);
      replay();
      for(std::size_t i=0;i<kMaxCobsBytes+1;++i) require(!rx.feed(1,d));
      for(const auto byte:b) require(!rx.feed(byte,d));  // Suffixe ignoré en overflow.
      const auto overflow=rx.feed(0,d);
      require(overflow && !overflow->value && overflow->error==Reject::Length);
      replay();
      error=Reject::None;
      std::cerr << "fixture UART intacte : attente 00, SNAPSHOT exact, "
                << b.size()-1 << " prefixes rejetes, COBS invalide, overflow et reprises OK\n";
    } else {
      const auto r=codec.decode_uart({b.data(),b.size()},d); error=r.error;
      if(r.value) encoded=codec.encode_uart(*r.value,d,{out.data(),out.size()});
    }
    std::cout << std::dec << static_cast<int>(error) << ' ';
    if(encoded.value) for(std::size_t i=0;i<*encoded.value;i++) std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(out[i]);
    else std::cout << '-';
    std::cout << '\n';
  }
}
