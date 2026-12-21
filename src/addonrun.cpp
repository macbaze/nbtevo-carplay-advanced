// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// libcpaddon.so — the runner of a process addon (docs/ADDONS.md, src/cpa_addon.h). The menu plugin starts it (addontab.h):
//   CPA_ADDON=<name> LD_PRELOAD=/fs/sda1/.../CarPlayMenu/libcpaddon.so /bin/cat
// The constructor does everything and ends with _exit; cat never runs. Without CPA_ADDON (preloaded for anything else) it does
// nothing.
//
// Two processes. The first is the supervisor: it makes sure only one runner of the addon lives (/dev/shmem/cpa-<name>.pid, checked
// with kill(pid, 0)), lowers its priority to 10 (inherited), reads addon.ini, and forks the second, which loads the addon and runs
// its main. When that child ends:
//   * exit 0 (main returned 0: the addon asked to stop) or a stop condition (below): the supervisor ends too;
//   * anything else (main returned nonzero, a crash, the addon refused: no entry, another interface version, another name) counts
//     against max_restarts (addon.ini, 0..5, default 2, counted per runner: a later HMI start finds this one alive and leaves it); the
//     child is started again at least kGapMs after the last start, each restart logged.
// Stop conditions (host->running() turns 0 on them, checked at most every 500 ms): addons/<name>/addon.so gone (the addon removed),
// /dev/shmem/cpa-<name>.stop there (the supervisor removes it when it ends for it, and at its start: a new start supersedes an old
// request), and with start=flag the row's file carplaymenu/addon/<name>/a<flag> gone.
// The addon gets the whole host (src/cpa_addon.h) and the runner's clusterhud client as it is (struct cpa_chs).
// Log: /dev/shmem/cpa-<name>.log (the runner's lines start with "runner:"; started over past 64 KB). Host tests (tests/test_addons.py):
// CPA_HOST, every path under $CPA_ROOT, the clusterhud client a stand-in.
#ifdef CPA_HOST
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define CPR_HOST 1
extern char cpa_proc_dir[];
#define CPR_PROC cpa_proc_dir
#else
extern "C" {
char *getenv(const char *);
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
long lseek(int, long, int);
int close(int);
int unlink(const char *);
int mkdir(const char *, unsigned);
int getpid(void);
int fork(void);
int waitpid(int, int *, int);
void _exit(int);
void *memset(void *, int, __SIZE_TYPE__);
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
char *dlerror(void);
int clock_gettime(int, void *);
}
namespace hud {  // CLOCK_MONOTONIC (cprestart.h's clock; hud.h's in the plugin)
inline unsigned nowMs() {
  struct {
    long sec, nsec;
  } t = { 0, 0 };
  clock_gettime(2 /* CLOCK_MONOTONIC */, &t);
  return (unsigned)t.sec * 1000u + (unsigned)((unsigned long)t.nsec / 1000000u);
}
}  // namespace hud
#endif
#include "cpa_addon.h"
#include "cprestart.h"

#ifndef CPA_RESTART_GAP_MS
#define CPA_RESTART_GAP_MS 10000
#endif
#ifdef CPA_HOST
char cpa_proc_dir[256];
#endif

namespace {

#ifdef CPA_HOST
const int kRd = O_RDONLY, kWrTr = O_WRONLY | O_CREAT | O_TRUNC, kWrAp = O_WRONLY | O_CREAT | O_APPEND;
#else
const int kRd = 0, kWrTr = 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, kWrAp = 0x109 /* O_WRONLY | O_CREAT | O_APPEND */;
#endif
const unsigned kGapMs = CPA_RESTART_GAP_MS, kLogMax = 64 * 1024, kCmdRead = 8192;
const char *const kPlugins[2] = { "/var/opt/hmi/data/rw/Plugins/CarPlayMenu", "/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu" };
const char *const kCfgs[2] = { "/var/opt/hmi/data/rw/carplaymenu", "/fs/sda1/opt/hmi/data/ID5/carplaymenu" };

char g_root[160];  // CPA_HOST: $CPA_ROOT; on the unit ""
char g_name[32], g_so[256], g_ini[256], g_data[256], g_flagFile[256], g_cmd[256], g_log[256], g_stop[256], g_pid[256], g_route[256],
    g_speed[256];
struct Conf {
  bool flagStart;
  unsigned flag;
  int maxRestarts;
} g_conf;

unsigned long long nowMs64() {
#ifdef CPA_HOST
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)(t.tv_nsec / 1000000);
#else
  struct {
    long sec, nsec;
  } t = { 0, 0 };
  clock_gettime(2 /* CLOCK_MONOTONIC */, &t);
  return (unsigned long long)(unsigned long)t.sec * 1000ull + (unsigned)((unsigned long)t.nsec / 1000000u);
#endif
}
void sleepMs(unsigned ms) {
  while (ms) {  // usleep takes less than a second at a time
    unsigned s = ms > 500 ? 500 : ms;
    usleep(s * 1000u);
    ms -= s;
  }
}
bool exists(const char *p) {
  int fd = open(p, kRd);
  if (fd < 0)
    return false;
  close(fd);
  return true;
}
long readFile(const char *p, char *b, unsigned long cap) {
  int fd = open(p, kRd);
  if (fd < 0)
    return -1;
  long k = 0;
  for (;;) {
    long n = read(fd, b + k, cap - 1 - (unsigned long)k);
    if (n <= 0)
      break;
    k += n;
    if ((unsigned long)k >= cap - 1)
      break;
  }
  close(fd);
  b[k] = 0;
  return k;
}
void at(char *out, const char *abs) {
  snprintf(out, 256, "%s%s", g_root, abs);
}

// ---- log
void logRaw(const char *pre, const char *line) {
  char b[400];
  int k = snprintf(b, sizeof b - 1, "%s%s", pre, line);
  if (k < 0)
    return;
  if (k > (int)sizeof b - 2)
    k = sizeof b - 2;
  b[k++] = '\n';
  int fd = open(g_log, kWrAp, 0666);
  if (fd < 0)
    return;
  if (lseek(fd, 0, 2) > (long)kLogMax) {  // RAM: started over
    close(fd);
    fd = open(g_log, kWrTr, 0666);
    if (fd < 0)
      return;
  }
  write(fd, b, (unsigned long)k);
  close(fd);
}
void say(const char *line) {
  logRaw("runner: ", line);
}

// ---- addon.ini
bool iniGet(const char *ini, const char *key, char *v, unsigned cap) {
  for (const char *l = ini; *l;) {
    unsigned k = 0;
    while (key[k] && l[k] == key[k])
      k++;
    if (!key[k] && l[k] == '=') {
      const char *s = l + k + 1;
      unsigned n = 0;
      while (s[n] && s[n] != '\n' && s[n] != '\r' && n + 1 < cap)
        v[n] = s[n], n++;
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
bool same(const char *a, const char *b) {
  while (*a && *a == *b)
    a++, b++;
  return *a == *b;
}
int num(const char *s, int dflt) {
  int v = 0, k = 0;
  while (*s >= '0' && *s <= '9' && k < 9)
    v = v * 10 + (*s++ - '0'), k++;
  return k && !*s ? v : dflt;
}
void readConf(const char *ini) {
  char v[256], m[320];
  memset(&g_conf, 0, sizeof g_conf);
  g_conf.maxRestarts = 2;
  if (iniGet(ini, "max_restarts", v, sizeof v)) {
    int n = num(v, -1);
    g_conf.maxRestarts = n < 0 ? 2 : n > 5 ? 5 : n;
  }
  if (iniGet(ini, "start", v, sizeof v) && same(v, "flag")) {
    iniGet(ini, "flag", v, sizeof v);
    int f = num(v, 0);
    g_conf.flagStart = true;
    g_conf.flag = f >= 1 && f <= 999 ? (unsigned)f : 0;
  }
  snprintf(m, sizeof m, "addon.ini: start=%s flag=%u max_restarts=%d", g_conf.flagStart ? "flag" : "boot", g_conf.flag,
           g_conf.maxRestarts);
  say(m);
}

// a stop condition (see the top), or 0
const char *stopWhy() {
  if (exists(g_stop))
    return "the stop file is there";
  if (!exists(g_so))
    return "addon.so is gone";
  if (g_conf.flagStart && (!g_conf.flag || !exists(g_flagFile)))
    return "its row is off (start=flag)";
  return 0;
}

// ---- what the addon is handed
void hLog(const char *line) {
  logRaw("", line ? line : "");
}
uint64_t hNow() {
  return nowMs64();
}
void hSleep(uint32_t ms) {
  sleepMs(ms);
}
int hRunning() {
  static int stopped;
  static unsigned long long next;
  if (stopped)
    return 0;
  unsigned long long now = nowMs64();
  if (now < next)
    return 1;
  next = now + 500;
  const char *why = stopWhy();
  if (why) {
    char m[120];
    snprintf(m, sizeof m, "running() turns 0: %s", why);
    say(m);
    stopped = 1;
    return 0;
  }
  return 1;
}
unsigned g_seenSeq;
// the first complete line of the command file with a sequence past g_seenSeq (or, with init, only the last sequence noted)
int scanCmd(struct cpa_menu_event *ev, bool init) {
  static char b[kCmdRead];
  long n = readFile(g_cmd, b, sizeof b);
  unsigned best = 0;
  for (long i = 0; i < n;) {
    long e = i;
    while (e < n && b[e] != '\n')
      e++;
    if (e >= n)
      break;  // a line still being written
    unsigned seq = 0, act = 0;
    int val = 0, f = 0, neg = 0;
    long j = i;
    for (; f < 3 && j < e; f++) {
      while (j < e && b[j] == ' ')
        j++;
      if (f == 2 && j < e && b[j] == '-')
        neg = 1, j++;
      unsigned x = 0, d = 0;
      while (j < e && b[j] >= '0' && b[j] <= '9' && d < 9)
        x = x * 10 + (unsigned)(b[j++] - '0'), d++;
      if (!d)
        break;
      if (f == 0)
        seq = x;
      else if (f == 1)
        act = x;
      else
        val = neg ? -(int)x : (int)x;
    }
    if (f == 3) {
      if (init) {
        if (seq > best)
          best = seq;
      } else if (seq > g_seenSeq) {
        g_seenSeq = seq;
        ev->action = act;
        ev->value = val;
        return 1;
      }
    }
    i = e + 1;
  }
  if (init)
    g_seenSeq = best;
  return 0;
}
int hMenuPoll(struct cpa_menu_event *ev) {
  if (!ev)
    return 0;
  return scanCmd(ev, false);
}
int32_t hSetting(uint32_t local, int32_t ifUnset) {
  char p[300], b[16];
  snprintf(p, sizeof p, "%s/a%u", g_data, (unsigned)local);
  long n = readFile(p, b, sizeof b);
  if (n < 0)
    return ifUnset;
  if (n == 0)
    return 1;  // present = on
  int v = 0, k = 0;
  bool neg = b[0] == '-';
  for (const char *s = b + (neg ? 1 : 0); *s >= '0' && *s <= '9' && k < 9; s++, k++)
    v = v * 10 + (*s - '0');
  return k ? (neg ? -v : v) : 1;
}

// librghook's route record: "key:n:value" / "key::value" lines (rghook.c publish, hud.h readGuide)
bool keyIs(const char *l, const char *k) {
  unsigned i = 0;
  while (k[i] && l[i] == k[i])
    i++;
  return !k[i] && l[i] == ':';
}
const char *valOf(const char *l) {
  const char *c = l;
  while (*c && *c != ':')
    c++;
  if (*c)
    c++;
  while (*c && *c != ':')
    c++;
  return *c ? c + 1 : c;
}
const char *sNum(const char *s, int *v) {
  bool neg = *s == '-';
  if (neg)
    s++;
  int x = 0, k = 0;
  while (*s >= '0' && *s <= '9' && k < 10)
    x = x * 10 + (*s++ - '0'), k++;
  *v = neg ? -x : x;
  return s;
}
void copyS(char *d, unsigned cap, const char *s) {
  unsigned i = 0;
  while (s[i] && s[i] != '\n' && i + 1 < cap)
    d[i] = s[i], i++;
  d[i] = 0;
}
int hRoute(struct cpa_route *out) {
  if (!out)
    return 0;
  memset(out, 0, sizeof *out);
  out->maneuver_type = -1;
  out->distance_m = 0xFFFFFFFFu;
  static char b[2048];
  int fd = open(g_route, kRd);
  if (fd < 0)
    return 1;  // no route guidance from the iPhone (no session, or the switch off): valid 0
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  if (n <= 0)
    return 0;
  b[n] = 0;
  char road[128] = "", cur[128] = "", ds[24] = "";
  int units = -1, v;
  bool any = false;
  for (char *l = b; *l;) {
    char *e = l;
    while (*e && *e != '\n')
      e++;
    char sv = *e;
    *e = 0;
    const char *x = valOf(l);
    if (keyIs(l, "route_state"))
      sNum(x, &v), out->route_state = v, any = true;
    else if (keyIs(l, "dist_to_maneuver"))
      sNum(x, &v), out->distance_m = (uint32_t)(v < 0 ? 0 : v);
    else if (keyIs(l, "dist_to_maneuver_string"))
      copyS(ds, sizeof ds, x);
    else if (keyIs(l, "dist_to_maneuver_units"))
      sNum(x, &units);
    else if (keyIs(l, "maneuver_index"))
      sNum(x, &v), out->maneuver_index = (uint32_t)v;
    else if (keyIs(l, "maneuver_type"))
      sNum(x, &v), out->maneuver_type = v;
    else if (keyIs(l, "maneuver_exit_angle"))
      sNum(x, &v), out->exit_angle = v;
    else if (keyIs(l, "maneuver_driving_side"))
      sNum(x, &v), out->driving_side = v;
    else if (keyIs(l, "maneuver_junction_type"))
      sNum(x, &v), out->junction_type = v;
    else if (keyIs(l, "maneuver_step_length"))
      sNum(x, &v), out->step_length_m = (uint32_t)(v < 0 ? 0 : v);
    else if (keyIs(l, "maneuver_road"))
      copyS(road, sizeof road, x);
    else if (keyIs(l, "current_road"))
      copyS(cur, sizeof cur, x);
    else if (keyIs(l, "lanes")) {  // "status/highlight/angle,angle;..." left to right; highlight 1000 = none
      const char *q = x;
      while (*q && out->lanes < 8) {
        int st = 0, hl = 1000, first = 0;
        q = sNum(q, &st);
        if (*q == '/')
          q = sNum(q + 1, &hl);
        if (*q == '/') {
          q++;
          if ((*q >= '0' && *q <= '9') || *q == '-')
            q = sNum(q, &first);
          while (*q && *q != ';')
            q++;
        }
        out->lane_status[out->lanes] = (uint8_t)(st < 0 ? 0 : st > 2 ? 2 : st);
        out->lane_angle[out->lanes] = (int16_t)(hl != 1000 ? hl : first);
        out->lanes++;
        if (*q != ';')
          break;
        q++;
      }
    }
    *e = sv;
    l = *e ? e + 1 : e;
  }
  out->valid = any;
  copyS(out->road, sizeof out->road, road[0] ? road : cur);
  if (ds[0]) {
    static const char *const kU[5] = { "km", "mi", "m", "yd", "ft" };  // iAP2 units (hud.h splitDist)
    if (units >= 0 && units < 5)
      snprintf(out->distance_text, sizeof out->distance_text, "%s %s", ds, kU[units]);
    else
      copyS(out->distance_text, sizeof out->distance_text, ds);
  }
  if (!any) {  // not a route record: as none
    memset(out, 0, sizeof *out);
    out->maneuver_type = -1, out->distance_m = 0xFFFFFFFFu;
  }
  return 1;
}
int hCarplay() {
  static int pid;
  static unsigned long long nextScan;
  if (pid > 0 && cpr::pidIsMmIpod(pid))
    return 1;
  pid = 0;
  unsigned long long now = nowMs64();
  if (now < nextScan)
    return 0;
  nextScan = now + 3000;  // a /proc scan at most every 3 s
  int pids[4];
  pid = cpr::findMmIpod(pids, 4) > 0 ? pids[0] : 0;
  return pid > 0;
}
int32_t hSpeed() {
  char b[48];
  long k = readFile(g_speed, b, sizeof b);
  if (k <= 5 || b[0] != 'C' || b[1] != 'P' || b[2] != 'S' || b[3] != '1' || b[4] != ' ')
    return -1;
  unsigned ms = 0;  // CLOCK_MONOTONIC in ms as librghook writes it: unsigned 32 bits, it wraps after 49 days
  const char *q = b + 5;
  while (*q >= '0' && *q <= '9')
    ms = ms * 10 + (unsigned)(*q++ - '0');
  while (*q == ' ')
    q++;
  int kmh = -1;
  if (*q >= '0' && *q <= '9')
    sNum(q, &kmh);
  if (kmh < 0 || (unsigned)nowMs64() - ms >= 5000u)
    return -1;
  return kmh;
}

struct cpa_chs g_chs;
struct cpa_host g_host;

// ---- the child: the addon itself
void child() {
  char m[400];
  void *h = dlopen(g_so, 2 /* RTLD_NOW */);
  if (!h) {
    const char *e = dlerror();
    snprintf(m, sizeof m, "dlopen %s failed: %.200s", g_so, e ? e : "?");
    say(m);
    _exit(2);
  }
  cpa_addon_entry_fn entry = (cpa_addon_entry_fn)dlsym(h, CPA_ADDON_ENTRY);
  const struct cpa_addon *a = entry ? entry() : 0;
  if (!a) {
    say("no cpa_addon_entry (or it returned nothing): not started");
    _exit(2);
  }
  if (a->abi != CPA_ADDON_ABI) {
    snprintf(m, sizeof m, "built for interface %u, the runner has %u: not started", (unsigned)a->abi, (unsigned)CPA_ADDON_ABI);
    say(m);
    _exit(2);
  }
  if (!a->name || !same(a->name, g_name)) {
    snprintf(m, sizeof m, "calls itself '%.40s', its folder is '%s': not started", a->name ? a->name : "", g_name);
    say(m);
    _exit(2);
  }
  if (!a->main) {
    say("no main (a renderer only): nothing to run");
    _exit(0);
  }
  g_chs.abi = CHS_ABI;
  g_chs.open = chs_open, g_chs.close = chs_close, g_chs.poll = chs_poll, g_chs.caps = chs_caps;
  g_chs.claim = chs_claim, g_chs.release = chs_release, g_chs.urgent = chs_urgent, g_chs.bitmap_probe = chs_bitmap_probe;
  g_chs.bitmap = chs_bitmap, g_chs.last_limit = chs_last_limit;
  g_host.abi = CPA_ADDON_ABI;
  g_host.name = g_name, g_host.data_dir = g_data;
  g_host.log = hLog, g_host.now_ms = hNow, g_host.sleep_ms = hSleep, g_host.running = hRunning;
  g_host.menu_poll = hMenuPoll, g_host.setting = hSetting, g_host.route = hRoute, g_host.carplay = hCarplay;
  g_host.speed_kmh = hSpeed, g_host.chs = &g_chs;
  scanCmd(0, true);  // events written before this start are not delivered (the settings files hold the state)
  snprintf(m, sizeof m, "%s %s: main starts (pid %d)", g_name, a->version ? a->version : "", getpid());
  say(m);
  int r = a->main(&g_host);
  snprintf(m, sizeof m, "main returned %d", r);
  say(m);
  _exit(r == 0 ? 0 : 1);
}

bool another() {
  char b[24];
  if (readFile(g_pid, b, sizeof b) > 0) {
    for (int i = 0; b[i]; i++)
      if (b[i] == '\n')
        b[i] = 0;
    int pid = num(b, 0);
    if (pid > 1 && pid != getpid() && kill(pid, 0) == 0)
      return true;
  }
  char o[16];
  int k = snprintf(o, sizeof o, "%d\n", getpid());
  int fd = open(g_pid, kWrTr, 0666);
  if (fd >= 0)
    write(fd, o, (unsigned long)k), close(fd);
  return false;
}

void run(const char *name) {
  unsigned n = 0;
  while (name[n] && n <= 24)
    n++;
  if (n < 1 || n > 24)
    return;
  for (unsigned i = 0; i < n; i++)
    if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '-'))
      return;  // not a name: no file is made from it
  for (unsigned i = 0; i <= n; i++)
    g_name[i] = name[i];
#ifdef CPA_HOST
  const char *r = getenv("CPA_ROOT");
  snprintf(g_root, sizeof g_root, "%s", r ? r : "");
  at(cpa_proc_dir, "/proc");
#endif
  char p[256], m[400];
  snprintf(p, sizeof p, "/dev/shmem/cpa-%s.log", g_name), at(g_log, p);
  snprintf(p, sizeof p, "/dev/shmem/cpa-%s.cmd", g_name), at(g_cmd, p);
  snprintf(p, sizeof p, "/dev/shmem/cpa-%s.stop", g_name), at(g_stop, p);
  snprintf(p, sizeof p, "/dev/shmem/cpa-%s.pid", g_name), at(g_pid, p);
  at(g_route, "/var/iap/pps/routeguidance");  // librghook's session alias (hud.h HUD_PPS)
  at(g_speed, "/dev/shmem/carplaymenu-speed");
  // the plugin folder: the first that has the addon (/var is a link the launcher makes; the disk path always works)
  g_so[0] = 0;
  for (int i = 0; i < 2; i++) {
    char so[256];
    snprintf(p, sizeof p, "%s/addons/%s/addon.so", kPlugins[i], g_name), at(so, p);
    if (exists(so)) {
      snprintf(g_so, sizeof g_so, "%s", so);
      snprintf(p, sizeof p, "%s/addons/%s/addon.ini", kPlugins[i], g_name), at(g_ini, p);
      break;
    }
  }
  if (!g_so[0]) {
    snprintf(m, sizeof m, "no addons/%s/addon.so in the plugin folder: nothing to run", g_name);
    say(m);
    return;
  }
  if (another()) {
    say("another runner of this addon is alive: this one ends");
    return;
  }
  {  // below the HMI and CarPlay: priority 10 at most (getprio / setprio looked up at run time, as rghook does); inherited
    void *lc = dlopen("libc.so.3", 2);
    int (*gp)(int) = lc ? (int (*)(int))dlsym(lc, "getprio") : 0;
    int (*sp)(int, int) = lc ? (int (*)(int, int))dlsym(lc, "setprio") : 0;
    if (gp && sp && gp(0) > 10)
      sp(0, 10);
  }
  unlink(g_stop);  // a new start supersedes an old stop request
  // the settings folder: the first that is there; the addon's own folder made
  int c = 0;
  for (; c < 2; c++) {
    char d[256];
    at(d, kCfgs[c]);
    cpr::Dir *dd = opendir(d);
    if (dd) {
      closedir(dd);
      break;
    }
  }
  if (c == 2)
    c = 0;
  snprintf(p, sizeof p, "%s/addon", kCfgs[c]), at(g_data, p);
  mkdir(g_data, 0777);
  snprintf(p, sizeof p, "%s/addon/%s", kCfgs[c], g_name), at(g_data, p);
  mkdir(g_data, 0777);
  static char ini[1024];
  if (readFile(g_ini, ini, sizeof ini) < 0)
    ini[0] = 0;
  readConf(ini);
  snprintf(g_flagFile, sizeof g_flagFile, "%s/a%u", g_data, g_conf.flag);
  int restarts = 0;
  unsigned long long last = 0;
  for (;;) {
    const char *why = stopWhy();
    if (why) {
      snprintf(m, sizeof m, "not started again: %s", why);
      say(m);
      break;
    }
    unsigned long long now = nowMs64();
    if (last && now - last < kGapMs)
      sleepMs((unsigned)(kGapMs - (now - last)));
    last = nowMs64();
    int pid = fork();
    if (pid == 0) {
      child();
      _exit(1);
    }
    if (pid < 0) {
      say("fork failed: the addon is not started");
      break;
    }
    int st = -1, w = -1;
    for (int i = 0; i < 100 && (w = waitpid(pid, &st, 0)) != pid; i++)
      usleep(10000);  // interrupted: wait again
    if (w != pid) {
      say("waitpid failed: the supervisor ends");
      break;
    }
    if (st == 0) {
      say("the addon ended (main returned 0)");
      break;
    }
    why = stopWhy();
    if (why) {
      snprintf(m, sizeof m, "the addon ended (status 0x%x): %s", (unsigned)st, why);
      say(m);
      break;
    }
    if (restarts >= g_conf.maxRestarts) {
      snprintf(m, sizeof m, "the addon ended on a failure (status 0x%x): no restart left (max_restarts %d)", (unsigned)st,
               g_conf.maxRestarts);
      say(m);
      break;
    }
    restarts++;
    snprintf(m, sizeof m, "the addon ended on a failure (status 0x%x): restart %d of %d, %u s after the last start", (unsigned)st,
             restarts, g_conf.maxRestarts, kGapMs / 1000);
    say(m);
  }
  if (exists(g_stop))
    unlink(g_stop);
  unlink(g_pid);
  say("ended");
}

}  // namespace

__attribute__((constructor)) void cpaAddonRunner() {
  const char *name = getenv("CPA_ADDON");
  if (!name)
    return;  // preloaded for anything else: nothing
  run(name);
  _exit(0);
}
