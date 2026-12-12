#include "ffb_model/model.hpp"
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

// Protocole texte réservé aux tests PC, aucun transport de production.
int main() {
  rc::ffb::Model model{rc::ffb::Envelope::HistoricalV1};
  std::cout << std::setprecision(17);
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line == "reset") { model.reset(); continue; }
    std::istringstream row(line);
    rc::ffb::Input i;
    int allowed, wheel, imu, gain, cap, c, d, a, r, b;
    if (!(row >> i.now_ms >> i.x >> i.ax_m_s2 >> i.ay_m_s2 >> i.az_m_s2
              >> i.yaw_rad_s >> i.rx_age_ms >> i.imu_age_ms >> gain >> cap
              >> allowed >> wheel >> imu >> c >> d >> a >> r >> b)) return 2;
    i.allowed=allowed; i.input_valid=wheel; i.imu_valid=imu;
    i.settings={static_cast<std::uint8_t>(gain),static_cast<std::uint8_t>(c),
      static_cast<std::uint8_t>(d),static_cast<std::uint8_t>(a),
      static_cast<std::uint8_t>(r),static_cast<std::uint8_t>(b)};
    i.cap_permille=static_cast<std::uint16_t>(cap);
    auto o=model.step(i);
    const auto& t=model.trace();
    std::cout << t.center << ' ' << t.damp << ' ' << t.lateral << ' ' << t.yaw
      << ' ' << t.road << ' ' << t.gate << ' ' << t.freshness << ' ' << t.dynamic
      << ' ' << t.raw << ' ' << t.limit_permille << ' ' << o.command_permille
      << ' ' << o.valid << ' ' << o.stop_requested << ' ' << o.saturated << ' ' << t.continuous << '\n';
  }
}
