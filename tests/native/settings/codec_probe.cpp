#include "settings/codecs.hpp"
#include <iostream>
#include <string>
#include <vector>
using namespace rc::contracts;
int main(int argc, char** argv) {
  if(argc!=3) return 2;
  std::string hex=argv[2]; std::vector<std::uint8_t> bytes;
  for(std::size_t i=0;i<hex.size();i+=2) bytes.push_back(std::stoul(hex.substr(i,2),nullptr,16));
  if(std::stoi(argv[1])==0) {
    rc::settings::OrdinaryV2 ordinary;
    auto d=ordinary.decode({bytes.data(),bytes.size()});
    if(!d.value) {std::cout << "reject\n"; return 0;}
    std::array<std::uint8_t,34> out{};
    auto e=ordinary.encode(*d.value,{out.data(),out.size()});
    if(!e.value || *e.value!=bytes.size() || !std::equal(bytes.begin(),bytes.end(),out.begin())) return 1;
    std::cout << "accept\n"; return 0;
  }
  rc::settings::CalibrationV1 codec;
  CalibrationContext context{}; context.identity_attested=true; context.confirmed_range_deg=360;
  for(unsigned i=0;i<32;++i) context.current_identity.bytes[i]=i;
  context.attested_transform=std::array<std::int8_t,9>{1,0,0,0,1,0,0,0,1};
  const auto kind=static_cast<CalibrationKind>(std::stoi(argv[1]));
  auto decoded=codec.decode_calibration({bytes.data(),bytes.size()},kind,context);
  if(!decoded.value) {std::cout << "reject\n"; return 0;}
  std::array<std::uint8_t,80> out{};
  auto encoded=codec.encode_calibration(*decoded.value,context,{out.data(),out.size()});
  if(!encoded.value || *encoded.value!=bytes.size() || !std::equal(bytes.begin(),bytes.end(),out.begin())) return 1;
  std::cout << "accept\n";
}
