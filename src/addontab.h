// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// addontab.h — the menu plugin's side of addons (docs/ADDONS.md). The plugin runs no addon code: it reads <plugin>/addons.tab (the
// rows the installer app merged into the menu), keeps each row's value in a file, forwards every use of a row to the addon's command
// file, and starts one runner process per process addon. cpm.cpp holds the HMI glue (addHandler, updateModel, spawnle); everything
// here is plain file work, so tests/test_addons.py builds it for the computer (ADDONTAB_HOST, the paths given as variables).
//
//   addons.tab    one row a line: <name> <action> <local action> <type> <model> [<group>]; type check, radio or button. At most
//                 kMaxRows rows and kMaxAddons addons, a file of at most kTabMax bytes (a larger one is not read at all). A line
//                 that does not fit (a name outside a-z 0-9 -, an action outside 10000..19999 or not 10000 + 1000 k + local, a
//                 check or radio whose model is outside 10000..19999, an action twice) is logged and skipped; the rest is used.
//   a<local>      <settings>/addon/<name>/a<local action>: "1" while a checkbox is on or a radio button is the one chosen,
//                 absent otherwise (present = on, as the plugin's own switches). Buttons keep no file.
//   cpa-<name>.cmd  <shmem>/cpa-<name>.cmd: "<sequence> <local action> <value>\n" per use of a row (checkbox 0 / 1, radio and
//                 button 1). The sequence goes on from the file's last one (an HMI restart does not start it over). Kept small:
//                 when the file is over kCmdMax bytes it is written anew with only its last lines (at most kCmdKeep bytes) and the
//                 new one; a runner that fell more than that far behind loses the oldest events (their settings files still say
//                 the state). Written in one write() each; the runner reads complete lines only.
#pragma once

#ifdef ADDONTAB_HOST
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#else
extern "C" {
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
long lseek(int, long, int);
int close(int);
int unlink(const char *);
int mkdir(const char *, unsigned);
int snprintf(char *, unsigned long, const char *, ...);
void *opendir(const char *);
void *readdir(void *);
int closedir(void *);
}
#endif

#ifndef ADDON_PLUGIN  // the plugin folder (addons.tab, addons/)
#define ADDON_PLUGIN "/var/opt/hmi/data/rw/Plugins/CarPlayMenu"
#endif
#ifndef ADDON_CFG  // the switches' folder; the rows' files go to <ADDON_CFG>/addon/<name>/
#define ADDON_CFG "/var/opt/hmi/data/rw/carplaymenu"
#endif
#ifndef ADDON_SHMEM
#define ADDON_SHMEM "/dev/shmem"
#endif

namespace addons {
#ifdef ADDONTAB_HOST
typedef DIR Dir;
#else
typedef void Dir;
#endif

enum {
  kCheck = 1,
  kRadio = 2,
  kButton = 3
};
const int kMaxRows = 256, kMaxAddons = 10, kNameMax = 24;
const unsigned kBase = 10000, kTop = 19999;  // 10000 + 1000 * slot (0..9) + local (1..999)
const unsigned kTabMax = 16384, kCmdMax = 4096, kCmdKeep = 1024;
#ifdef ADDONTAB_HOST
const int kRd = O_RDONLY, kWrTr = O_WRONLY | O_CREAT | O_TRUNC, kWrAp = O_WRONLY | O_CREAT | O_APPEND;
#else
const int kRd = 0, kWrTr = 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, kWrAp = 0x109 /* O_WRONLY | O_CREAT | O_APPEND */;
#endif

struct Row {
  unsigned action, local, model, group;
  unsigned char type, addon;  // kCheck..; index in g_addons
};
struct Addon {
  char name[kNameMax + 1];
  unsigned seq;  // the last sequence number written to its command file
};
// zero-initialised PODs only (no static constructors in the plugin)
Row g_rows[kMaxRows];
int g_nRows;
Addon g_addons[kMaxAddons];
int g_nAddons;
void (*g_log)(const char *);
// the process addons (addon.ini kind=process|both), from startProcesses: flag 0 = start=boot, else start=flag with that row
struct Proc {
  char name[kNameMax + 1];
  unsigned flag;
};
Proc g_procs[kMaxAddons];
int g_nProcs;
void (*g_start)(const char *name);  // starts a runner; 0 = none is started (safe mode)

inline void say(const char *m) {
  if (g_log)
    g_log(m);
}
inline bool nameOk(const char *s, unsigned n) {
  if (n < 1 || n > (unsigned)kNameMax)
    return false;
  for (unsigned i = 0; i < n; i++)
    if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-'))
      return false;
  return true;
}
// a decimal number of 1..9 digits; false for anything else
inline bool numOf(const char *s, unsigned n, unsigned *v) {
  if (n < 1 || n > 9)
    return false;
  unsigned x = 0;
  for (unsigned i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9')
      return false;
    x = x * 10 + (unsigned)(s[i] - '0');
  }
  *v = x;
  return true;
}
// the whole file into b (at most cap - 1 bytes, NUL-terminated): its length, -1 = none, -2 = larger than cap - 1
inline long readAll(const char *path, char *b, unsigned long cap) {
  int fd = open(path, kRd);
  if (fd < 0)
    return -1;
  unsigned long k = 0;
  for (;;) {
    long n = read(fd, b + k, cap - 1 - k);
    if (n <= 0)
      break;
    k += (unsigned long)n;
    if (k == cap - 1) {
      char x;
      if (read(fd, &x, 1) > 0) {
        close(fd);
        b[0] = 0;
        return -2;
      }
      break;
    }
  }
  close(fd);
  b[k] = 0;
  return (long)k;
}
inline int addonIndex(const char *name, unsigned n);

// one line of addons.tab into g_rows (the line's text is not changed); false = skipped (logged)
inline bool parseLine(const char *l, unsigned len, int lineNo) {
  const char *tok[7];
  unsigned tl[7], nt = 0;
  for (unsigned i = 0; i < len && nt < 7;) {
    while (i < len && (l[i] == ' ' || l[i] == '\t' || l[i] == '\r'))
      i++;
    if (i >= len)
      break;
    tok[nt] = l + i;
    unsigned s = i;
    while (i < len && l[i] != ' ' && l[i] != '\t' && l[i] != '\r')
      i++;
    tl[nt++] = i - s;
  }
  if (nt == 0 || tok[0][0] == '#')
    return true;  // a blank line or a comment
  const char *why = 0;
  unsigned action = 0, local = 0, model = 0, group = 0, type = 0;
  if (nt < 5 || nt > 6)
    why = "not 5 or 6 fields";
  else if (!nameOk(tok[0], tl[0]))
    why = "name not 1 to 24 of a-z 0-9 -";
  else if (!numOf(tok[1], tl[1], &action) || action < kBase || action > kTop)
    why = "action not 10000..19999";
  else if (!numOf(tok[2], tl[2], &local) || local < 1 || local > 999 || (action - kBase) % 1000 != local)
    why = "local action not 1..999 or not the action's own";
  else if (tl[3] == 5 && tok[3][0] == 'c' && tok[3][1] == 'h' && tok[3][2] == 'e' && tok[3][3] == 'c' && tok[3][4] == 'k')
    type = kCheck;
  else if (tl[3] == 5 && tok[3][0] == 'r' && tok[3][1] == 'a' && tok[3][2] == 'd' && tok[3][3] == 'i' && tok[3][4] == 'o')
    type = kRadio;
  else if (tl[3] == 6 && tok[3][0] == 'b' && tok[3][1] == 'u' && tok[3][2] == 't' && tok[3][3] == 't' && tok[3][4] == 'o' &&
           tok[3][5] == 'n')
    type = kButton;
  else
    why = "type not check, radio or button";
  if (!why && !numOf(tok[4], tl[4], &model))
    why = "model not a number";
  if (!why && type != kButton && (model < kBase || model > kTop))
    why = "model not 10000..19999";
  if (!why && nt == 6 && (!numOf(tok[5], tl[5], &group) || (group && (group < kBase || group > kTop))))
    why = "group not 10000..19999";
  for (int i = 0; !why && i < g_nRows; i++)
    if (g_rows[i].action == action)
      why = "action given twice";
  for (int i = 0; !why && i < g_nRows; i++) {  // one slot an addon: its rows' actions are 10000 + 1000 * slot + local
    const char *n = g_addons[g_rows[i].addon].name;
    unsigned k = 0;
    while (k < tl[0] && n[k] == tok[0][k])
      k++;
    if (k == tl[0] && !n[k] && (g_rows[i].action - kBase) / 1000 != (action - kBase) / 1000)
      why = "another slot than the addon's other rows";
  }
  if (!why && g_nRows >= kMaxRows)
    why = "more than 256 rows";
  int a = -1;
  if (!why && (a = addonIndex(tok[0], tl[0])) < 0)
    why = "more than 10 addons";
  if (why) {
    char m[200];
    snprintf(m, sizeof m, "CarPlayMenu: addons.tab line %d skipped: %s", lineNo, why);
    say(m);
    return false;
  }
  Row &r = g_rows[g_nRows++];
  r.action = action, r.local = local, r.model = type == kButton ? 0 : model, r.group = type == kRadio ? group : 0;
  r.type = (unsigned char)type, r.addon = (unsigned char)a;
  return true;
}

// the last sequence number of an addon's command file (0: none)
inline unsigned lastSeq(const char *name) {
  static char b[kCmdMax * 2];
  char p[256];
  snprintf(p, sizeof p, "%s/cpa-%s.cmd", ADDON_SHMEM, name);
  long n = readAll(p, b, sizeof b);
  unsigned best = 0;
  for (long i = 0; i < n;) {
    unsigned v = 0, k = 0;
    while (i < n && b[i] >= '0' && b[i] <= '9' && k < 9)
      v = v * 10 + (unsigned)(b[i++] - '0'), k++;
    if (k && v > best)
      best = v;
    while (i < n && b[i] != '\n')
      i++;
    i++;
  }
  return best;
}
inline int addonIndex(const char *name, unsigned n) {
  for (int i = 0; i < g_nAddons; i++) {
    unsigned k = 0;
    while (k < n && g_addons[i].name[k] == name[k])
      k++;
    if (k == n && !g_addons[i].name[n])
      return i;
  }
  if (g_nAddons >= kMaxAddons)
    return -1;
  Addon &a = g_addons[g_nAddons];
  for (unsigned k = 0; k < n; k++)
    a.name[k] = name[k];
  a.name[n] = 0;
  a.seq = lastSeq(a.name);
  return g_nAddons++;
}

// addons.tab -> g_rows; the number of rows (0: no file, an empty or a refused one)
inline int load() {
  g_nRows = g_nAddons = 0;
  static char b[kTabMax + 1];
  char p[256], m[160];
  snprintf(p, sizeof p, "%s/addons.tab", ADDON_PLUGIN);
  long n = readAll(p, b, sizeof b);
  if (n == -1)
    return 0;  // no addon with menu rows installed
  if (n == -2) {
    snprintf(m, sizeof m, "CarPlayMenu: addons: %s is larger than %u bytes: not read, no addon row works", p, kTabMax);
    say(m);
    return 0;
  }
  int line = 0;
  for (long i = 0; i < n;) {
    long e = i;
    while (e < n && b[e] != '\n')
      e++;
    line++;
    if (e - i > 200) {
      snprintf(m, sizeof m, "CarPlayMenu: addons.tab line %d skipped: longer than 200 characters", line);
      say(m);
    } else
      parseLine(b + i, (unsigned)(e - i), line);
    i = e + 1;
  }
  snprintf(m, sizeof m, "CarPlayMenu: addons: %d rows of %d addons from addons.tab", g_nRows, g_nAddons);
  say(m);
  return g_nRows;
}

inline void rowPath(const Row &r, char *p, unsigned long cap) {
  snprintf(p, cap, "%s/addon/%s/a%u", ADDON_CFG, g_addons[r.addon].name, r.local);
}
// a row's stored value: -1 absent (off); an empty file counts as 1 (present = on)
inline int value(const Row &r) {
  char p[256], b[16];
  rowPath(r, p, sizeof p);
  long n = readAll(p, b, sizeof b);
  if (n < 0)
    return -1;
  if (n == 0)
    return 1;
  int v = 0;
  for (long i = 0; i < n && b[i] >= '0' && b[i] <= '9'; i++)
    v = v * 10 + (b[i] - '0');
  return v;
}
inline bool on(const Row &r) {
  return r.type != kButton && value(r) > 0;
}
inline void store(const Row &r, int v) {
  char p[256];
  if (!v) {
    rowPath(r, p, sizeof p);
    unlink(p);
    return;
  }
  snprintf(p, sizeof p, "%s/addon", ADDON_CFG);
  mkdir(ADDON_CFG, 0777);
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/addon/%s", ADDON_CFG, g_addons[r.addon].name);
  mkdir(p, 0777);
  rowPath(r, p, sizeof p);
  int fd = open(p, kWrTr, 0666);
  if (fd < 0) {
    char m[200];
    snprintf(m, sizeof m, "CarPlayMenu: addons: %s cannot be written", p);
    say(m);
    return;
  }
  write(fd, "1\n", 2);
  close(fd);
}
// one event to the addon's command file (see the top of this file for its size)
inline void forward(int addon, unsigned local, int v) {
  Addon &a = g_addons[addon];
  char p[256], l[48];
  snprintf(p, sizeof p, "%s/cpa-%s.cmd", ADDON_SHMEM, a.name);
  int ln = snprintf(l, sizeof l, "%u %u %d\n", ++a.seq, local, v);
  int fd = open(p, kWrAp, 0666);
  if (fd < 0)
    return;
  long size = lseek(fd, 0, 2);
  if (size > (long)kCmdMax) {  // written anew: the last lines that fit kCmdKeep, then this one
    close(fd);
    static char b[kCmdMax * 2];
    long n = readAll(p, b, sizeof b);
    long from = n > (long)kCmdKeep ? n - (long)kCmdKeep : 0;
    while (from > 0 && from < n && b[from - 1] != '\n')
      from++;
    if (n < 0)
      from = n = 0;
    fd = open(p, kWrTr, 0666);
    if (fd < 0)
      return;
    static char o[kCmdMax * 2 + 64];
    long k = 0;
    for (long i = from; i < n; i++)
      o[k++] = b[i];
    for (int i = 0; i < ln; i++)
      o[k++] = l[i];
    write(fd, o, (unsigned long)k);
    close(fd);
    return;
  }
  write(fd, l, (unsigned long)ln);
  close(fd);
}

// a row was used: its files and models (update(model, on) sets one raBoolModel) and the event; false = not a row of ours
inline bool act(const Row *r, void (*update)(unsigned model, bool on)) {
  if (r < g_rows || r >= g_rows + g_nRows)
    return false;
  char m[160];
  const char *name = g_addons[r->addon].name;
  if (r->type == kCheck) {
    bool now = !on(*r);
    store(*r, now);
    if (update)
      update(r->model, now);
    forward(r->addon, r->local, now);
    snprintf(m, sizeof m, "CarPlayMenu: addon %s: row %u -> %s", name, r->local, now ? "ON" : "OFF");
    say(m);
    for (int i = 0; now && i < g_nProcs; i++) {  // start=flag: the runner starts with its row (and ends by itself without it)
      const Proc &p = g_procs[i];
      unsigned k = 0;
      while (p.name[k] && p.name[k] == name[k])
        k++;
      if (p.flag == r->local && !p.name[k] && !name[k]) {
        if (g_start)
          g_start(p.name);
        else
          say("CarPlayMenu: addons: safe mode: the runner is not started");
      }
    }
    return true;
  } else if (r->type == kRadio) {
    for (int i = 0; i < g_nRows; i++) {
      const Row &o = g_rows[i];
      if (o.type != kRadio || o.addon != r->addon || o.group != r->group)
        continue;
      store(o, &o == r);
      if (update)
        update(o.model, &o == r);
    }
    forward(r->addon, r->local, 1);
    snprintf(m, sizeof m, "CarPlayMenu: addon %s: row %u chosen", name, r->local);
  } else {
    forward(r->addon, r->local, 1);
    snprintf(m, sizeof m, "CarPlayMenu: addon %s: button %u", name, r->local);
  }
  say(m);
  return true;
}

// The process addons: every folder of <plugin>/addons/ with a valid name, an addon.so and an addon.ini that says kind=process or
// kind=both (at most kMaxAddons, recorded in g_procs). start=boot (or no start line): started now; start=flag with flag=<local
// action>: started now only while that row's file is there, else when the row is switched on (act). g_start(name) starts one
// (0 in safe mode: recorded, none started). The number started now.
inline const char *entryName(void *e) {
#ifdef ADDONTAB_HOST
  return ((struct dirent *)e)->d_name;
#else
  return (const char *)e + 20;  // QNX's struct dirent: d_name at 20 (cprestart.h entryName)
#endif
}
inline bool same(const char *a, const char *b) {
  while (*a && *a == *b)
    a++, b++;
  return *a == *b;
}
// the value of key= in addon.ini's text into v (cap bytes, up to the line's end or a blank); false without the key
inline bool iniGet(const char *ini, const char *key, char *v, unsigned cap) {
  for (const char *l = ini; *l;) {
    unsigned k = 0;
    while (key[k] && l[k] == key[k])
      k++;
    if (!key[k] && l[k] == '=') {
      const char *s = l + k + 1;
      unsigned n = 0;
      while (s[n] && s[n] != '\n' && s[n] != '\r' && n + 1 < cap)
        v[n] = s[n], n++;
      while (n && v[n - 1] == ' ')
        n--;
      v[n] = 0;
      return true;
    }
    while (*l && *l != '\n')
      l++;
    if (*l)
      l++;
  }
  v[0] = 0;
  return false;
}
inline int startProcesses() {
  char p[320], b[1024], m[200], v[24];
  g_nProcs = 0;
  snprintf(p, sizeof p, "%s/addons", ADDON_PLUGIN);
  Dir *d = opendir(p);
  if (!d)
    return 0;
  int n = 0;
  for (void *e; g_nProcs < kMaxAddons && (e = readdir(d)) != 0;) {
    const char *name = entryName(e);
    unsigned k = 0;
    while (name[k] && k <= (unsigned)kNameMax)
      k++;
    if (name[0] == '.')
      continue;
    if (!nameOk(name, k)) {
      snprintf(m, sizeof m, "CarPlayMenu: addons: folder %.40s skipped: not 1 to 24 of a-z 0-9 -", name);
      say(m);
      continue;
    }
    snprintf(p, sizeof p, "%s/addons/%s/addon.so", ADDON_PLUGIN, name);
    long so = readAll(p, b, 2);
    snprintf(p, sizeof p, "%s/addons/%s/addon.ini", ADDON_PLUGIN, name);
    long ini = readAll(p, b, sizeof b);
    if (so == -1 || ini < 0) {
      snprintf(m, sizeof m, "CarPlayMenu: addon %s: no addon.so or addon.ini: not started", name);
      say(m);
      continue;
    }
    iniGet(b, "kind", v, sizeof v);
    if (!same(v, "process") && !same(v, "both"))
      continue;  // a renderer (librghook-chs.so loads it in mm-ipod)
    Proc &pr = g_procs[g_nProcs++];
    for (unsigned j = 0; j <= k; j++)
      pr.name[j] = name[j];
    pr.flag = 0;
    if (iniGet(b, "start", v, sizeof v) && same(v, "flag")) {
      unsigned f = 0, fl = 0;
      iniGet(b, "flag", v, sizeof v);
      while (v[fl])
        fl++;
      if (!numOf(v, fl, &f) || f < 1 || f > 999) {
        snprintf(m, sizeof m, "CarPlayMenu: addon %s: start=flag without a flag=1..999: not started", name);
        say(m);
        g_nProcs--;
        continue;
      }
      pr.flag = f;
      snprintf(p, sizeof p, "%s/addon/%s/a%u", ADDON_CFG, name, f);
      if (readAll(p, v, 2) == -1) {
        snprintf(m, sizeof m, "CarPlayMenu: addon %s: starts with its row %u (off now)", name, f);
        say(m);
        continue;
      }
    }
    if (g_start) {
      g_start(pr.name);
      n++;
    } else {
      snprintf(m, sizeof m, "CarPlayMenu: addon %s: safe mode: not started", name);
      say(m);
    }
  }
  closedir(d);
  return n;
}

}  // namespace addons
