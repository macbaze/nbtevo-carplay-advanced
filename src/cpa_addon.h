// SPDX-License-Identifier: MIT
// cpa_addon.h - the interface between CarPlay Advanced Settings and its addons (docs/ADDONS.md). This one header is under the MIT
// licence so that an addon under any licence, closed ones included, may include it; the rest of CarPlay Advanced is not.
//
// An addon is a shared library for the head unit (ARMv7, QNX 6.5; no libstdc++, no static constructors, no floating point needed)
// that exports one C function:
//
//   const struct cpa_addon *cpa_addon_entry(void);
//
// The returned struct (static, never freed) says which interface version it was built for and what it offers: `main` for a process
// addon (run by libcpaddon.so in a process of its own), `junction` for a renderer addon (called in mm-ipod by librghook-chs.so).
// Everything an addon gets from CarPlay Advanced comes through the pointers it is handed; it links against nothing of ours.
#pragma once
#include <stdint.h>
#include "clusterhud.h"  // clusterhud's public header: the client functions in struct cpa_chs take its types

#ifdef __cplusplus
extern "C" {
#endif

#define CPA_ADDON_ABI 1

// ---- the iPhone's route guidance, as librghook publishes it (its record at /var/iap/pps/routeguidance, rghook.c RG_PPS)
struct cpa_route {
  int32_t valid;           // 0: no route guidance from the iPhone (no CarPlay session, or the switch off): the rest is zero
  int32_t route_state;     // iAP2: 0 no route, 1 active, 2 arrived, 3 loading, 4 locating, 5 rerouting
  int32_t maneuver_type;   // iAP2 0..53 of the current maneuver; -1 not known
  int32_t exit_angle;      // degrees, -180..180; 0 not known
  int32_t driving_side;    // 0 right-hand traffic, 1 left-hand
  int32_t junction_type;   // iAP2: 0 intersection, 1 roundabout
  uint32_t distance_m;     // to the maneuver, metres (rounded); 0xFFFFFFFF not known
  uint32_t step_length_m;  // the maneuver's step, metres; 0 not known
  uint32_t maneuver_index; // as the iPhone numbers them
  uint32_t lanes;          // lanes of the current set (at most 8), from the left
  uint8_t lane_status[8];  // 0 not good, 1 good, 2 preferred
  int16_t lane_angle[8];   // the highlighted (else first) angle of each lane, degrees
  char distance_text[24];  // the iPhone's own distance text and unit, "450 m", UTF-8
  char road[128];          // the street of the maneuver (else the current road), UTF-8
};

// ---- a menu row of the addon's fragment was used
struct cpa_menu_event {
  uint32_t action;  // the local action number (menu.xml)
  int32_t value;    // checkbox 0 / 1, radio button 1 (the one chosen), button 1
};

// ---- the clusterhud client, as libcpaddon.so has it built in (clusterhud's include/clusterhud.h for the meaning of each)
struct cpa_chs {
  uint32_t abi;  // CHS_ABI of the client built in
  chs_t *(*open)(const char *app, uint32_t abi);
  void (*close)(chs_t *c);
  int (*poll)(chs_t *c, struct chs_event *ev);
  int (*caps)(chs_t *c, struct chs_caps *out);
  int (*claim)(chs_t *c, uint8_t display, uint8_t area, uint8_t kinds, uint32_t flags);
  int (*release)(chs_t *c, uint8_t display, uint8_t area);
  int (*urgent)(chs_t *c, uint8_t display, uint8_t area, uint8_t level, uint32_t ms);
  int (*bitmap_probe)(chs_t *c, uint8_t display, uint8_t area, struct chs_bitmap_info *out);
  int (*bitmap)(chs_t *c, uint8_t display, uint8_t area, const struct chs_bitmap *b);
  int (*last_limit)(chs_t *c, struct chs_limit *out);
};

// ---- what a process addon is handed (valid for the whole of main)
struct cpa_host {
  uint32_t abi;            // CPA_ADDON_ABI of the runner
  const char *name;        // the addon's name (its folder)
  const char *data_dir;    // /var/opt/hmi/data/rw/carplaymenu/addon/<name>: the addon's own files (exists)
  void (*log)(const char *line);  // one line to /dev/shmem/cpa-<name>.log
  uint64_t (*now_ms)(void);       // a monotonic clock
  void (*sleep_ms)(uint32_t ms);
  int (*running)(void);           // 0: stop now (the addon removed or asked to stop); main should return soon
  int (*menu_poll)(struct cpa_menu_event *ev);  // 1 an event filled in, 0 none
  int32_t (*setting)(uint32_t local_action, int32_t if_unset);  // a row's value (checkbox 0/1; radio 1 for the chosen one)
  int (*route)(struct cpa_route *out);  // 1 filled in (valid may still be 0), 0 could not read
  int (*carplay)(void);           // 1 a CarPlay session runs (an mm-ipod process), 0 not
  int32_t (*speed_kmh)(void);     // the car's speed from the head unit's GPS where librghook publishes it; -1 not known
  const struct cpa_chs *chs;      // the clusterhud client
};

// ---- a renderer addon: the maneuver picture of a turn-arrow style (request version 3)
#define CPA_JUNCTION_MAX_W 288
#define CPA_JUNCTION_MAX_H 176
struct cpa_junction_req {
  uint32_t version;  // 3
  uint8_t *out;      // w * h * 4 bytes B, G, R, A (alpha 0 = nothing), at most CPA_JUNCTION_MAX_W x CPA_JUNCTION_MAX_H
  int32_t w, h;
  uint32_t type;
  int32_t angle, lht;
  uint32_t n, take;
  const int32_t *ang;
  uint32_t nang, grow, far, n0, take0, lm, marks, marks0;
  int32_t night;
  uint32_t post, post_n, post_take;
  int32_t next;
  uint32_t next_type;
  int32_t next_angle;
  uint32_t next_n, next_take, next_marks;
  const int32_t *next_ang;
  uint32_t next_nang;
};
struct cpa_junction {
  uint32_t version;  // 3: the request above
  int (*has_kind)(int kind);
  int (*render)(const struct cpa_junction_req *r);  // 1 written, 0 nothing
  uint32_t (*drive_ms)(uint32_t type, int32_t angle, int32_t lht, int32_t next);
};

// ---- what the addon exports
struct cpa_addon {
  uint32_t abi;        // CPA_ADDON_ABI the addon was built with; another value: the addon is not used
  const char *name;    // its name, as its folder and addon.json
  const char *version; // its version text
  int (*main)(const struct cpa_host *host);  // a process addon: runs until it returns (0 = done); 0 pointer = none
  const struct cpa_junction *junction;        // a renderer addon; 0 = none
};

typedef const struct cpa_addon *(*cpa_addon_entry_fn)(void);
#define CPA_ADDON_ENTRY "cpa_addon_entry"

#ifdef __cplusplus
}
#endif
