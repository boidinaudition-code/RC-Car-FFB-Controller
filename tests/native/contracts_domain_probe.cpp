#include "contracts/validation.hpp"
#include <iostream>
using namespace rc::contracts;
// Harnais hôte du validateur de domaine (pas de decode wire).
int main() {
  unsigned tx,req,step,phase,reason,progress,faces,flags,revision;
  while(std::cin>>tx>>req>>step>>phase>>reason>>progress>>faces>>flags>>revision) {
    if(req>65535||step>255||phase>255||reason>255||progress>255||faces>255||flags>255) return 2;
    const ImuCalStatus s{tx,static_cast<std::uint16_t>(req),static_cast<std::uint8_t>(step),
      static_cast<ImuPhase>(phase),static_cast<ImuReason>(reason),static_cast<std::uint8_t>(progress),
      static_cast<std::uint8_t>(faces),static_cast<std::uint8_t>(flags),revision};
    std::cout << valid_imu_status(s) << '\n';
  }
  return std::cin.eof()?0:2;
}
