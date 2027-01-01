#pragma once
#include <algorithm>
namespace rc::g29range {
// Keep 900 degrees at the USB layer. Empirical +/-90 measurements taken
// on this G29, extended linearly; changing USB range would rescale HID.
inline constexpr int center=33007, left90=26483, right90=39899;
constexpr int left(int deg) { return center-((center-left90)*deg+45)/90; }
constexpr int right(int deg) { return center+((right90-center)*deg+45)/90; }
constexpr int full=135, onset=127, release=124;
constexpr int angle10(int raw) {
  const int span=raw<center?center-left90:right90-center;
  return (raw-center)*900/span;
}
// Positive means left torque. Geometry, not elapsed time or profile,
// sets the approach curve. At the limit the digital clip reaches 255.
constexpr int wall(int raw,bool engaged=false) {
  if(raw<0 || raw>65535) return 0;
  const int inner=engaged?release:onset;
  if(raw<left(inner)) return -std::min(1000,(left(inner)-raw)*1000/(left(inner)-left(full)));
  if(raw>right(inner)) return std::min(1000,(raw-right(inner))*1000/(right(full)-right(inner)));
  return 0;
}
// Peak memory on the return stroke, bounded by the wider curve. A
// stationary wheel cannot charge this effect. No jump on first contact,
// no abrupt toggle when the rim bounces across the 127 degree boundary.
constexpr int contact(int raw,int previous) {
  const int start=wall(raw), back=wall(raw,true);
  if(back>0 && previous>0) return std::max(start,std::min(back,previous));
  if(back<0 && previous<0) return std::min(start,std::max(back,previous));
  return start;
}
static_assert(left(full)==23221 && right(full)==43345);
}
