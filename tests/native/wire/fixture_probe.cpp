#include "wire/codec.hpp"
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
