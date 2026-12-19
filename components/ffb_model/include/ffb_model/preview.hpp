#pragma once
#include "ffb_model/model.hpp"
#include <algorithm>
#include <cmath>

namespace rc::ffb {
// Pure replay. No device handle, USB queue, or change to the live model.
struct Preview {
  std::array<int,5> peaks{}; // absolute per-effect contributions, before mixing, per mille
  int cap{}, peak{};
  bool valid{}, stale_stop{};
};
inline Preview preview(const contracts::ProfileSettings& profile) {
  Preview result{};
  Model model;
  Input in{};
  in.allowed=in.input_valid=in.imu_valid=true;
  in.settings=profile;
  in.cap_permille=50;
  in.imu_age_ms=4;
  for (int tick=0;tick<=100;++tick) {
    in.now_ms=tick*10;
    in.ax_m_s2=1;
    in.x=std::clamp((tick-30)/25.,0.,0.75);
    in.ay_m_s2=tick>=55?3.:0.;
    in.yaw_rad_s=tick>=65?1.5:0.;
    in.az_m_s2=tick==80?5.:0.;
    const auto out=model.step(in);
    if (!out.valid || out.stop_requested) return {};
    const auto& tr=model.trace();
    const double values[]={tr.center,tr.damp,tr.lateral,tr.yaw,tr.road};
    for (unsigned j=0;j<5;++j)
      result.peaks[j]=std::max(result.peaks[j],int(std::lround(1000*std::abs(values[j]))));
    result.cap=tr.limit_permille;
    result.peak=std::max(result.peak,std::abs(int(out.command_permille)));
    if (result.peak>result.cap) return {};
  }
  in.now_ms+=10;
  in.imu_age_ms=30;
  const auto stop=model.step(in);
  result.stale_stop=stop.stop_requested && !stop.valid && stop.command_permille==0;
  result.valid=true;
  return result;
}
}
