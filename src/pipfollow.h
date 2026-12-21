// pipfollow.h — where the map belongs on a picture-in-picture cluster (clusterhud's someip-pip back end: the G-series High clusters
// g30-high and supra-mid). Used by the map player (pipplayer.cpp chsFollow) and the tester pictures (cptest.h Test::open).
//
// Such a car has one video sink, and the car puts it on one display at a time: on the HUD while the HUD is on, on the cluster when the
// driver switches the HUD off. clusterhud reports the map area available (CHS_KIND_VIDEO in `available`) only on the display the sink is
// on. Only that back end offers video in the map area of both displays: the MOST back end strips CHS_KIND_VIDEO from what it reports
// (most.c), so a MOST-only car never moves. Needs clusterhud.h first.
#pragma once

namespace pipf {

// both displays' map areas take video: a picture-in-picture car
inline bool isPip(const struct chs_caps &c) {
  return (c.display[CHS_DISPLAY_CLUSTER].area[CHS_AREA_MAP].installed & CHS_KIND_VIDEO) &&
         (c.display[CHS_DISPLAY_HUD].area[CHS_AREA_MAP].installed & CHS_KIND_VIDEO);
}

// The display the map goes to: `cur` while the sink is there (or the car is not picture-in-picture, or the sink is on neither display
// yet), else the other one when the sink is there.
inline unsigned char target(const struct chs_caps &c, unsigned char cur) {
  if (cur >= CHS_DISPLAYS || !isPip(c))
    return cur;
  const unsigned char other = cur == CHS_DISPLAY_CLUSTER ? CHS_DISPLAY_HUD : CHS_DISPLAY_CLUSTER;
  if (c.display[cur].area[CHS_AREA_MAP].available & CHS_KIND_VIDEO)
    return cur;
  return (c.display[other].area[CHS_AREA_MAP].available & CHS_KIND_VIDEO) ? other : cur;
}

}  // namespace pipf
