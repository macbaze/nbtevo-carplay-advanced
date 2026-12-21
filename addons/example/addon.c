// SPDX-License-Identifier: MIT
// The example addon (docs/ADDONS.md): the template for addon authors. A process addon with one menu page:
//   "Show a test square" (checkbox, local action 3): while on, the addon claims the map area of the HUD (else of the cluster) and
//                                                     shows a small square there; off: the area is given back
//   "Flash it" (button, local action 4):              the square blinks 3 times
// addon.json says start=flag with flag 3, so the runner only runs while the checkbox is on; the addon still follows the checkbox's
// events, as a start=boot addon would. Built by build.sh into out/addons/example/addon.so (not part of the release).
#include "cpa_addon.h"

// QNX's libc.so.3 has no EABI helpers: the compiler calls these for struct copies and clears, so an addon keeps hidden copies
// (an undefined __aeabi_* makes the dynamic loader refuse the library)
#define HID __attribute__((visibility("hidden")))
HID void __aeabi_memclr(void *p, unsigned n) {
  for (volatile unsigned char *b = (unsigned char *)p; n--;)
    *b++ = 0;
}
HID void __aeabi_memclr4(void *p, unsigned n) {
  __aeabi_memclr(p, n);
}
HID void __aeabi_memclr8(void *p, unsigned n) {
  __aeabi_memclr(p, n);
}
HID void __aeabi_memcpy(void *d, const void *s, unsigned n) {
  volatile unsigned char *o = (unsigned char *)d;
  for (const unsigned char *i = (const unsigned char *)s; n--;)
    *o++ = *i++;
}
HID void __aeabi_memcpy4(void *d, const void *s, unsigned n) {
  __aeabi_memcpy(d, s, n);
}
HID void __aeabi_memcpy8(void *d, const void *s, unsigned n) {
  __aeabi_memcpy(d, s, n);
}

enum {
  kRowShow = 3,   // menu.xml: the checkbox's raAction (its local action number)
  kRowFlash = 4,  // menu.xml: the button's raAction
  kSize = 32      // the square, pixels
};
static uint32_t g_px[kSize * kSize];
static const struct cpa_host *H;
static chs_t *C;
static int g_display = -1, g_shown;

static void square(void) {  // white with an orange edge, ARGB
  for (int y = 0; y < kSize; y++)
    for (int x = 0; x < kSize; x++)
      g_px[y * kSize + x] = (x < 3 || y < 3 || x >= kSize - 3 || y >= kSize - 3) ? 0xFFFF8000u : 0xFFFFFFFFu;
}
static void show(int on) {
  if (g_display < 0)
    return;
  struct chs_bitmap b;
  b.x = 8, b.y = 8, b.w = kSize, b.h = kSize;
  b.format = CHS_PIX_ARGB8888, b.flags = 0, b.slot = 0, b.colours = 0, b.stride = 0;
  b.pixels = on ? g_px : 0;  // no pixels: the picture removed
  int r = H->chs->bitmap(C, (uint8_t)g_display, CHS_AREA_MAP, &b);
  if (r == CHS_OK)
    g_shown = on;
}
// the HUD's map area if the car has one that takes pictures, else the cluster's; -1 none (yet)
static int pickDisplay(void) {
  static struct chs_caps caps;
  if (H->chs->caps(C, &caps) != CHS_OK)
    return -1;
  const uint8_t order[2] = { CHS_DISPLAY_HUD, CHS_DISPLAY_CLUSTER };
  for (int i = 0; i < 2; i++) {
    const struct chs_area_caps *a = &caps.display[order[i]].area[CHS_AREA_MAP];
    if (caps.display[order[i]].installed && (a->installed & CHS_KIND_BITMAP) && (a->allowed & CHS_KIND_BITMAP))
      return order[i];
  }
  return -1;
}
static void claim(void) {
  int d = pickDisplay();
  if (d < 0)
    return;
  int r = H->chs->claim(C, (uint8_t)d, CHS_AREA_MAP, CHS_KIND_BITMAP, 0);
  if (r == CHS_OK || r == CHS_E_PENDING) {
    g_display = d;
    H->log(d == CHS_DISPLAY_HUD ? "example: claimed the HUD's map area" : "example: claimed the cluster's map area");
  }
}
static void release(void) {
  if (g_display < 0)
    return;
  show(0);
  H->chs->release(C, (uint8_t)g_display, CHS_AREA_MAP);
  g_display = -1;
  g_shown = 0;
  H->log("example: map area released");
}

static int addonMain(const struct cpa_host *host) {
  H = host;
  square();
  C = H->chs->open("example", CHS_ABI);  // the clusterhud app id: at most 15 characters
  if (!C) {
    H->log("example: no clusterhud session");
    return 1;  // a failure: the runner may start it again
  }
  int want = H->setting(kRowShow, 0), flashes = 0;
  uint64_t nextFlash = 0, nextClaim = 0;
  while (H->running()) {
    struct cpa_menu_event ev;
    while (H->menu_poll(&ev)) {
      if (ev.action == kRowShow)
        want = ev.value;
      else if (ev.action == kRowFlash)
        flashes = 6, nextFlash = 0;  // 3 times off and on
    }
    struct chs_event ce;
    while (H->chs->poll(C, &ce) == 1)
      if ((ce.type == CHS_EV_OWNED || ce.type == CHS_EV_RESUMED) && want && !flashes)
        show(1);  // the area is ours (again): the square
    uint64_t now = H->now_ms();
    if (want && g_display < 0 && now >= nextClaim)
      nextClaim = now + 1000, claim();
    if (!want && g_display >= 0)
      release();
    if (g_display >= 0 && flashes && now >= nextFlash) {
      show(!g_shown);
      flashes--;
      nextFlash = now + 300;
    } else if (g_display >= 0 && want && !flashes && !g_shown)
      show(1);
    H->sleep_ms(100);
  }
  release();
  H->chs->close(C);
  return 0;  // asked to stop: done
}

static const struct cpa_addon kAddon = { CPA_ADDON_ABI, "example", "1.0.0", addonMain, 0 };
__attribute__((visibility("default"))) const struct cpa_addon *cpa_addon_entry(void) {
  return &kAddon;
}
