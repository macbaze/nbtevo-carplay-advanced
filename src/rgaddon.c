/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
   rgaddon.c — renderer addons in mm-ipod (librghook-chs.so; docs/ADDONS.md "Renderer addons"). rga_junction() looks once per process
   at <plugin>/addons/<name>/addon.ini (the first plugin folder that has addons/) for kind=renderer or kind=both, loads that addon.so
   with dlopen, and keeps the first whose cpa_addon_entry() says CPA_ADDON_ABI and whose junction has version 3 and all three
   functions. Every step is logged to rghook.log. 0 = none (the style falls back to its polygons).
   Nothing calls it in this tree yet.
   Host tests (tests/test_addons.py): RGA_HOST, the plugin folder from RGA_PLUGIN, rg_file_read / rg_log_line from the test. */
#include "cpa_addon.h"
#include "rgview.h"
#ifdef RGA_HOST
#include <dirent.h>
#include <dlfcn.h>
#include <stdio.h>
#else
extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);
extern char *dlerror(void);
extern int snprintf(char *, unsigned long, const char *, ...);
extern void *opendir(const char *);
extern void *readdir(void *);
extern int closedir(void *);
#endif

#ifdef RGA_HOST
extern char rga_test_dir[]; /* the test's plugin folder (RGA_PLUGIN=rga_test_dir) */
#endif
#ifndef RGA_PLUGIN
#define RGA_PLUGIN "/var/opt/hmi/data/rw/Plugins/CarPlayMenu", "/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu"
#endif

static const char *rga_name(void *e) {
#ifdef RGA_HOST
  return ((struct dirent *)e)->d_name;
#else
  return (const char *)e + 20; /* QNX's struct dirent: d_name at 20 (cprestart.h entryName) */
#endif
}
static int rga_name_ok(const char *s) {
  int n = 0;
  for (; s[n]; n++)
    if (n >= 24 || !((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '-'))
      return 0;
  return n > 0;
}
/* kind=renderer or kind=both in addon.ini's text */
static int rga_renderer(const char *ini) {
  for (const char *l = ini; *l;) {
    if (l[0] == 'k' && l[1] == 'i' && l[2] == 'n' && l[3] == 'd' && l[4] == '=') {
      const char *v = l + 5;
      int n = 0;
      while (v[n] && v[n] != '\n' && v[n] != '\r' && v[n] != ' ')
        n++;
      if (n == 4 && v[0] == 'b' && v[1] == 'o' && v[2] == 't' && v[3] == 'h')
        return 1;
      return n == 8 && v[0] == 'r' && v[1] == 'e' && v[2] == 'n' && v[3] == 'd' && v[4] == 'e' && v[5] == 'r' && v[6] == 'e' &&
             v[7] == 'r';
    }
    while (*l && *l != '\n')
      l++;
    if (*l)
      l++;
  }
  return 0;
}
static const struct cpa_junction *rga_try(const char *dir, const char *name) {
  char p[256], ini[1024], m[400];
  snprintf(p, sizeof p, "%s/addons/%s/addon.ini", dir, name);
  if (rg_file_read(p, ini, sizeof ini) < 0 || !rga_renderer(ini))
    return 0;
  snprintf(p, sizeof p, "%s/addons/%s/addon.so", dir, name);
  void *h = dlopen(p, 2 /* RTLD_NOW */);
  if (!h) {
    const char *e = dlerror();
    snprintf(m, sizeof m, "RG addon %s: dlopen failed: %.200s\n", name, e ? e : "?");
    rg_log_line(m);
    return 0;
  }
  cpa_addon_entry_fn entry = (cpa_addon_entry_fn)dlsym(h, CPA_ADDON_ENTRY);
  const struct cpa_addon *a = entry ? entry() : 0;
  const struct cpa_junction *j = a ? a->junction : 0;
  const char *why = !a                                           ? "no cpa_addon_entry"
                    : a->abi != CPA_ADDON_ABI                    ? "built for another interface version"
                    : !j                                         ? "no junction renderer"
                    : j->version != 3                            ? "junction version not 3"
                    : !j->has_kind || !j->render || !j->drive_ms ? "a junction function missing"
                                                                 : 0;
  if (why) { /* left loaded: nothing of it is called (dlclose of a library that may have started threads is not safe) */
    snprintf(m, sizeof m, "RG addon %s: not used: %s\n", name, why);
    rg_log_line(m);
    return 0;
  }
  snprintf(m, sizeof m, "RG addon %s %s: junction renderer loaded\n", name, a->version ? a->version : "");
  rg_log_line(m);
  return j;
}
__attribute__((visibility("hidden"))) const struct cpa_junction *rga_junction(void) {
  static const struct cpa_junction *found;
  static int state; /* 0 not looked, 1 looking, 2 done */
  int expect = 0;
  if (__atomic_load_n(&state, __ATOMIC_ACQUIRE) == 2)
    return found;
  if (!__atomic_compare_exchange_n(&state, &expect, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    return 0; /* another thread looks now: none for this picture */
  static const char *const dirs[] = { RGA_PLUGIN };
  const struct cpa_junction *j = 0;
  for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0] && !j; i++) {
    char p[256];
    snprintf(p, sizeof p, "%s/addons", dirs[i]);
    void *d = opendir(p);
    if (!d)
      continue;
    for (void *e; !j && (e = readdir(d)) != 0;) {
      const char *n = rga_name(e);
      if (n[0] != '.' && rga_name_ok(n))
        j = rga_try(dirs[i], n);
    }
    closedir(d);
    break; /* the first plugin folder that has addons/ */
  }
  found = j;
  __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
  return found;
}
