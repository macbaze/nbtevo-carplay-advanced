// libCarPlayMenu.so - the "CarPlay Advanced Settings" menu plugin for EntryNav2 / Entry Evo (Linux 3.12, EGLIBC 2.15, ARMv7 hard-float):
// the Entry Evo half of src/cpm.cpp (the NBT Evo one, whose plugin folder is plugin/). Built by build.sh entrynav2, output in
// plugin/entrynav2/, installed in /opt/hmi/data/ro/Plugins/CarPlayMenu/ by carplay-advanced-entrynav2.sh (on Windows through
// carplay-advanced-entrynav2.exe).
// A native HMI plugin app again (pluginAppInfo read by ManagedPluginApp::init: create at +0x10, destroy at +0x14), but with the
// Linux framework of this unit: the names of libAppFramework.A.so / libCoreFramework.A.so, as the EntryNav2-Android-Auto project
// (Jiraiya43, hmiapp/bmw_framework.*) maps them for its PluginApp on this HU:
//   bmw::PluginApp(IDispatcher&, BasicString<char>, major, minor, RHMIInterfaceVersion, params, config)
//   addHandler(actionId, Delegate), addHandler(state, kind, Delegate), updateModel(modelId, bool), Parcel(bool) / readBool
// Only the names matter (they are the mangled ones the unit's libraries export; the link checks them against the unit's copies).
// The app's primary vtable is copied with onError / onInit / onFinalize replaced by ours; where they sit is looked up at run time
// (the three functions' addresses in the vtable as BMW's constructor left it), so another build of the framework only makes the app
// decline to start (logged) instead of jumping into the wrong function.
//
// The menu is GENERATED (tools/menu_entrynav2.py) from the NBT Evo menu (plugin/CarPlayMenu.xml: the labels) and
// src/entrynav2/menu/entrynav2_menu.json (what the Entry Evo menu takes of it, and its own rows): the page and its sub-pages are
// src/entrynav2/menu/CarPlayMenu.xml, the texts texts.json (make_db.py writes the database), the ids rhmi_ids.hpp - and the rows
// this code works by are rows_gen.h:
//   a checkbox       a file: there = the box is on (it holds `on`); off = the file is removed. `invert`: on while the file is ABSENT
//   radio buttons    a file that holds the value of the button that is on (0 = removed); the plugin un-checkes the others itself
//   a sub-page       a button whose action is an hmiAction: XML only, nothing here
//   a command        "Test directions in the cluster and HUD" (the hook's own self test, below) and "Restart to apply" (sync; reboot -f
//                    in a child of the HMI's: the one restart that never stops half way on these units)
// What the files are: CarPlay directions in the HUD = the hook's off switch (CP_HOME/disabled, read when CARPLAY starts); Fill toward
// the turn, Blink near the turn, Effect colour = the hook's cfg (read when its worker starts: every CarPlay session); Car and HUD
// type = the family the clusterhud service takes (its prefs/family; with every pick the state file of the family it measured is
// removed, else Automatic would keep it); Tester options = the service's prefs (most_tx, call_wait, most_mix, log, bmp_noclear,
// bmp_swap): read when the service starts, i.e. at the next CarPlay connection or after a restart of the head unit. "Send car
// positioning data to CarPlay" = cfg/gps (the hook sends the car's fix to the phone itself, rgcinemo.c).
// Log: /dev/shm/carplaymenu.log. Crash guard: /var/local/data/carplaymenu/guard (three HMI starts inside four minutes of boot
// in a row = the app stays out until the file is gone).
#ifndef CP_HOME
#define CP_HOME "/opt/app/cisu/carplay-advanced"  // RGCINEMO_HOME of the hook library (the drop-in)
#endif
#ifndef CHS_HOME
#define CHS_HOME "/opt/app/cisu/clusterhud"  // the clusterhud service's folder
#endif
#include "menu/rhmi_ids.hpp"
#include "menu/rows_gen.h"

inline void *operator new(__SIZE_TYPE__, void *p) { return p; }  // placement new (no C++ runtime is linked)

extern "C" {
void *memcpy(void *, const void *, unsigned long);
void *memset(void *, int, unsigned long);
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
int close(int);
int unlink(const char *);
int mkdir(const char *, unsigned);
int snprintf(char *, unsigned long, const char *, ...);
int getpid(void);
int atoi(const char *);
void *dlsym(void *, const char *);
int fork(void);
int execve(const char *, char *const *, char *const *);
int setsid(void);
int dup2(int, int);
int setgid(unsigned);
int setuid(unsigned);
int chown(const char *, unsigned, unsigned);
void _exit(int);
int waitpid(int, int *, int);
void sync(void);
int reboot(int);
extern char **environ;
}
#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT 0x40
#define O_TRUNC 0x200
#define O_APPEND 0x400
#define RB_AUTOBOOT 0x01234567  // linux/reboot.h: restart

namespace bmw {
class IDispatcher;
class Bundle;
class Parcel {
public:
  explicit Parcel(bool value);
  ~Parcel();
  void readBool(bool &value) const;
private:
  unsigned char m_storage[32];
};
// A handle of one word (a ref-counted block, its text at +0, the count at -0xc), but NOT a plain class: with its copy constructor
// and destructor declared, it is passed to a function by a reference to a copy, as the framework's functions expect. Declared
// plain (the pointer member only), the compiler hands the handle itself where the framework looks for the handle's address: the
// first four letters of the text were taken for a pointer (the crash of core.tHMI_App.258, bench 2026-12-18).
template <typename T>
class BasicString {
public:
  BasicString(const T *s);
  BasicString(const BasicString &other);
  ~BasicString();
  T *m_data;
};
enum RHMIInterfaceVersion { RHMI_INTERFACE_VERSION_1 = 1 };
template <typename R, typename A1, typename A2, typename A3, typename A4>
struct Delegate {
  void *object;
  R (*stub)(void *, A1);
};
typedef Delegate<bool, const Parcel &, void, void, void> ActionDelegate;
class PluginApp {
public:
  PluginApp(IDispatcher &dispatcher, BasicString<char> name, unsigned major, unsigned minor, RHMIInterfaceVersion rhmi,
            const Bundle &params, const Bundle &config);
  ~PluginApp();
  void addHandler(unsigned actionId, const ActionDelegate &handler);
  void addHandler(unsigned id, unsigned type, const ActionDelegate &handler);
  void updateModel(unsigned modelId, bool value);
  void triggerEvent(unsigned eventId);
  bool onInit();
  void onError(unsigned code, const BasicString<char> &text);
  void onFinalize();
  unsigned char m_storage[0x200];  // BMW's constructor writes up to +0x174 (EntryEVO)
};
}  // namespace bmw

namespace {

const char *const kLog = "/dev/shm/carplaymenu.log";
const char *const kGuardDir = "/var/local/data/carplaymenu";  // data only: /var/local is noexec
const char *const kGuard = "/var/local/data/carplaymenu/guard";
const unsigned kGuardStarts = 3;   // starts of the HMI ...
const unsigned kGuardWindow = 240;  // ... this soon after boot, in a row
const unsigned kVtblWords = 43;     // _ZTVN3bmw9PluginAppE: 172 bytes on EntryEVO (2 words, 41 slots)

unsigned g_logLines = 0;

void logLine(const char *s) {
  if (g_logLines >= 300)
    return;
  g_logLines++;
  unsigned n = 0;
  while (s[n] && n < 240)
    n++;
  int fd = open(kLog, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd >= 0) {
    long w = write(fd, s, (unsigned long)n);
    (void)w;
    w = write(fd, "\n", 1);
    (void)w;
    close(fd);
  }
}
void logF(const char *fmt, long a) {  // one line: fmt with one number
  char t[240];
  snprintf(t, sizeof t, fmt, a);
  logLine(t);
}
void logName(const char *name, long a) {  // one line: "menu: <name>: on = <a>" (-1: the file could not be written)
  char t[240];
  snprintf(t, sizeof t, "menu: %s: on = %ld", name, a);
  logLine(t);
}

// ---- the file logic of the rows --------------------------------------------------------------------------------------------------------------
// Plain functions over the tables of rows_gen.h; tests/test_entrynav2_menu.py compiles this block on the host against a
// temporary folder (it uses nothing but open / read / write / close / unlink and logName). "on" here is what the box shows:
// for a switch with `invert` the file's absence.
bool flagGet(const char *path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return false;
  close(fd);
  return true;
}

// a file with one line of text, made or rewritten; false when it could not be written
bool fileWrite(const char *path, const char *text) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    return false;
  unsigned n = 0;
  while (text[n])
    n++;
  long w = write(fd, text, (unsigned long)n);
  close(fd);
  return w == (long)n;
}

// the first word of a file (the value a group's file holds); "" without the file
void fileWord(const char *path, char *out, unsigned cap) {
  char b[64];
  long n;
  unsigned k = 0;
  int fd = open(path, O_RDONLY);
  out[0] = 0;
  if (fd < 0)
    return;
  n = read(fd, b, sizeof b - 1);
  close(fd);
  if (n <= 0)
    return;
  b[n] = 0;
  for (long i = 0; b[i] && k + 1 < cap; i++) {
    char c = b[i];
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
      break;
    out[k++] = c;
  }
  out[k] = 0;
}

bool strEq(const char *a, const char *b) {
  while (*a && *a == *b) {
    a++;
    b++;
  }
  return *a == *b;
}

bool switchOn(unsigned i) {
  return flagGet(kSwitches[i].file) != (kSwitches[i].invert != 0);
}

// the box to on: the file is wanted (made with `on` in it when there is none: one there already is kept as it is, it may hold
// more than this code writes); to off: the file is removed. For a switch with `invert` the box is on while the file is absent.
// true when the file is as wanted
bool switchSet(unsigned i, bool on) {
  const CpSwitch &s = kSwitches[i];
  if (on != (s.invert != 0)) {
    if (flagGet(s.file))
      return true;
    return fileWrite(s.file, s.on);
  }
  unlink(s.file);
  return !flagGet(s.file);
}

// which button of a group is on: the one whose value the file holds; without the file the button without a value ("Automatic"),
// else the first one (the NBT Evo menu's "Effect colour": its Automatic is the value 5, the hook's default); -1 = a file with
// another value
int choiceCurrent(unsigned i) {
  const CpChoice &c = kChoices[i];
  char w[64];
  fileWord(c.file, w, sizeof w);
  for (unsigned k = 0; k < c.n; k++) {
    const char *v = kPickValues[c.first + k];
    if (v == 0 ? w[0] == 0 : (w[0] != 0 && strEq(v, w)))
      return (int)k;
  }
  return w[0] == 0 ? 0 : -1;
}

// the button k chosen: the file takes its value, or is removed for the button without one; true when the file is as wanted
bool choiceSet(unsigned i, unsigned k) {
  const CpChoice &c = kChoices[i];
  const char *v = kPickValues[c.first + k];
  bool ok = v != 0 ? fileWrite(c.file, v) : (unlink(c.file), !flagGet(c.file));
  if (c.family)
    unlink(CP_FAMILY_STATE);  // what the service kept of the family it measured: with it, Automatic would stay that family
  return ok;
}
// ---- end of the file logic of the rows -------------------------------------------------------------------------------------------------------

bmw::PluginApp *g_app = 0;

// the boxes and the buttons on screen as the files are: after a change, and whenever a page comes up
void showAll(bmw::PluginApp *app) {
  unsigned i, k;
  for (i = 0; i < CP_SWITCH_N; i++)
    app->updateModel(kSwitches[i].model, switchOn(i));
  for (i = 0; i < CP_CHOICE_N; i++) {
    int cur = choiceCurrent(i);
    const CpChoice &c = kChoices[i];
    for (k = 0; k < c.n; k++)
      app->updateModel(kPickModels[c.first + k], (int)k == cur);
  }
}

// a handler learns nothing of the row that was pressed: one function a row, made of its number
template <unsigned I>
bool onSwitch(void *self, const bmw::Parcel &) {
  bool done = switchSet(I, !switchOn(I));
  logName(kSwitches[I].name, done ? (switchOn(I) ? 1 : 0) : -1);
  showAll((bmw::PluginApp *)self);  // what is true now, changed or not
  return true;
}
template <unsigned I, unsigned J>
bool onPick(void *self, const bmw::Parcel &) {
  bool done = choiceSet(I, J);
  logName(kChoices[I].name, done ? (long)J : -1);
  showAll((bmw::PluginApp *)self);
  return true;
}
bool (*const kSwitchStubs[CP_SWITCH_N])(void *, const bmw::Parcel &) = {CP_SWITCH_STUBS};
bool (*const kPickStubs[CP_PICK_N])(void *, const bmw::Parcel &) = {CP_PICK_STUBS};
const unsigned kPageStates[] = CP_PAGE_STATES;
const unsigned kPageStateN = sizeof kPageStates / sizeof kPageStates[0];

// any page with rows focused: the boxes and the buttons as the files are (the kits write them too). The line in the log
// says which page came up - the only way to see from a computer what was opened
template <unsigned I>
bool onPageFocus(void *self, const bmw::Parcel &) {
  logF("page: focused, state %ld", (long)kPageStates[I]);
  showAll((bmw::PluginApp *)self);
  return true;
}
bool (*const kPageStubs[kPageStateN])(void *, const bmw::Parcel &) = {CP_PAGE_STUBS};

// The row in the Media menu: the HMI does not open the app's page by itself, the app asks for it (as Android Auto's does)
bool onEntry(void *self, const bmw::Parcel &) {
  logLine("entry: the row was selected, opening the menu");
  ((bmw::PluginApp *)self)->triggerEvent(CP_EV_OPEN_MENU);
  return true;
}

// "Restart to apply": sync, then reboot -f, in a child of the HMI's (the calls are syscalls: nothing of the HMI's is needed
// after the fork). A plain reboot stopped half way on this head unit (2026-11-22: black screen until the power was cycled);
// sync; reboot -f is what the kits restart it with.
bool onRestart(void *, const bmw::Parcel &) {
  long p = fork();
  if (p == 0) {
    setsid();
    sync();
    reboot(RB_AUTOBOOT);
    _exit(99);  // the unit did not restart
  }
  logF(p > 0 ? "restart: the head unit restarts now (sync; reboot -f, child %ld)" : "restart: fork failed (%ld): nothing done", p);
  return true;
}

// ---- the test row: pretend directions -----------------------------------------------------------------------------------------------------
// "Test directions in the cluster and HUD": the hook library's own self test - librghook-cinemo.so preloaded into /bin/sleep with
// RGCINEMO_SELFTEST=1, what hu_hudtest.sh's "route" starts from the computer - hands a pretend route to the clusterhud service the way
// CarPlay's goes: hook -> service -> MOST -> cluster / HUD, for 20 s (it ends by itself). Its own short process in the background: the
// HMI is not held up, CARPLAY is not touched, and the hook's crash guard counts CARPLAY only. The process runs as the carplay user, as
// the hook's clients do: a service started by root would be a different one to the hook's. What the hook logs goes to
// /dev/shm/carplaymenu-hudtest.log (what the service answered included).
// Up to 2026-12-19 the row ran the service's test tool with a colour-bars picture for the HUD's map area. That asks for display 1
// (0x82 / 0x02) and the bitmap kind: refused on a unit whose only 0x82 terminal is the 126 x 77 one (the car of 2026-12-18: "display 1
// (HUD): not fitted", while the guidance drawings on display 0 were taken with answer 0). The picture test stays in the computer's kit
// (cpa_entrynav2.ps1 -Action hudtest -HudTest bands).
const char *const kHudTestLog = "/dev/shm/carplaymenu-hudtest.log";
// the process's whole loader environment is these (the HMI's own LD_* are not passed on: its LD_PRELOAD is liboilmod)
const char *const kHudTestEnv[] = {
    "RGCINEMO_SELFTEST=1",
    "RGCINEMO_HOME=" CP_HOME,
    "RGHOOK_LOG=/dev/shm/carplaymenu-hudtest.log",
    "RGHOOK_PPS=/dev/shm/carplaymenu-hudtest-rg",
    "LD_LIBRARY_PATH=/usr/lib:/usr/local/lib:/usr/local/lib/cinemo:/usr/local/lib/cinemo/cinemo",  // as CARPLAY.service has it
    "LD_PRELOAD=" CP_HOME "/librghook-cinemo.so",
};
const unsigned kHudTestEnvN = sizeof kHudTestEnv / sizeof kHudTestEnv[0];
const char kHudTestSeconds[] = "20";
long g_testPid = 0;  // the self test still running, 0 = none

// the carplay user's id and group id from /etc/passwd; 0 = not found
bool userIdOf(const char *name, unsigned *uid, unsigned *gid) {
  char b[4096];
  long n = -1, i = 0;
  int fd = open("/etc/passwd", O_RDONLY);
  if (fd >= 0) {
    n = read(fd, b, sizeof b - 1);
    close(fd);
  }
  if (n <= 0)
    return false;
  b[n] = 0;
  while (i < n) {  // one line: name:x:uid:gid:...
    long e = i;
    const char *q = name;
    while (e < n && b[e] != '\n' && b[e] != ':') {
      if (*q && *q == b[e])
        q++;
      e++;
    }
    if (!*q && e < n && b[e] == ':') {
      long k = e + 1;
      unsigned v = 0, got = 0;
      for (; k < n && b[k] != '\n'; k++) {  // the 3rd and the 4th field
        if (b[k] == ':') {
          if (got == 1)
            *uid = v;
          else if (got == 2) {
            *gid = v;
            return true;
          }
          v = 0;
          got++;
        } else if (b[k] >= '0' && b[k] <= '9')
          v = v * 10 + (unsigned)(b[k] - '0');
      }
      return false;
    }
    while (i < n && b[i] != '\n')
      i++;
    i++;
  }
  return false;
}

// the HMI's environment without its loader variables (the LD_* of the HMI are not this process's: its LD_PRELOAD is liboilmod),
// plus ours (a copy: execve takes an array)
bool hudTestEnv(char *const **env) {
  static char *copy[600];
  unsigned n = 0, i = 0;
  while (environ && environ[i] && n < 512) {
    const char *e = environ[i++];
    if (e[0] == 'L' && e[1] == 'D' && e[2] == '_')
      continue;
    copy[n++] = (char *)e;
  }
  if (environ && environ[i])
    return false;
  for (unsigned k = 0; k < kHudTestEnvN; k++)
    copy[n++] = (char *)kHudTestEnv[k];
  copy[n] = 0;
  *env = copy;
  return true;
}

bool runHudTest() {
  unsigned uid = 0, gid = 0;
  bool asUser = userIdOf("carplay", &uid, &gid) && uid != 0;
  long p = fork();
  if (p < 0) {
    logF("test directions: fork failed (%ld)", p);
    return true;
  }
  if (p == 0) {  // the self test's process: on its own, nothing of the HMI's held but what execve replaces
    char *const *env = 0;
    char *const argv[3] = {(char *)"/bin/sleep", (char *)kHudTestSeconds, 0};
    int fd;
    setsid();
    fd = open(kHudTestLog, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
      dup2(fd, 1);
      dup2(fd, 2);
      if (fd > 2)
        close(fd);
    }
    if (asUser) {
      chown(kHudTestLog, uid, gid);  // the hook opens this file for its own log: as the user it must be the user's
      setgid(gid);
      setuid(uid);
    }
    if (!hudTestEnv(&env))
      _exit(99);
    execve("/bin/sleep", argv, env);
    _exit(98);  // execve failed
  }
  g_testPid = p;
  logF(asUser ? "test directions: the hook's self test started as the carplay user, pid %ld (20 s)"
              : "test directions: the hook's self test started as root, pid %ld (20 s)",
       p);
  return true;
}
bool onHudTest(void *self, const bmw::Parcel &) {
  (void)self;
  int st;
  if (g_testPid > 0 && waitpid(g_testPid, &st, 1) == 0) {  // WNOHANG: 0 = that one is still running
    logLine("test directions: the last one is still running: nothing started");
    return true;
  }
  g_testPid = 0;
  return runHudTest();
}

// ---- crash guard ---------------------------------------------------------------------------------------------------------------------
// Every start of the HMI that loads this app appends "<seconds since boot>" to the guard file. Three in a row inside the window:
// the app is not created (a missing app never crashed the HMI), until the file is gone (uninstall removes it).
bool crashGuardAllows() {
  char b[512];
  long n = -1;
  int fd = open(kGuard, O_RDONLY);
  if (fd >= 0) {
    n = read(fd, b, sizeof b - 2);
    close(fd);
  }
  if (n < 0)
    n = 0;
  b[n] = 0;
  for (long i = 0; i < n; i++)
    if (b[i] != '\n' && (b[i] < '0' || b[i] > '9'))
      return true;  // not our file: left alone
  // the recent starts are the last lines: early ones are counted from the end, a late one ends the row
  unsigned early = 0;
  long e = n;
  while (e > 0 && early < kGuardStarts) {
    long s = e;
    while (s > 0 && b[s - 1] != '\n')
      s--;
    if (s == e || (unsigned)atoi(b + s) >= kGuardWindow)
      break;
    early++;
    e = s - 1;
  }
  if (early >= kGuardStarts) {
    logF("crash guard: the HMI came back inside %ld s after loading this app three times in a row: not created until "
         "/var/local/data/carplaymenu/guard is removed",
         (long)kGuardWindow);
    return false;
  }
  fd = open("/proc/uptime", O_RDONLY);
  n = fd >= 0 ? read(fd, b, 40) : -1;
  if (fd >= 0)
    close(fd);
  if (n <= 0) {
    logLine("crash guard: no /proc/uptime: this start is not recorded");
    return true;
  }
  long d = 0;
  while (d < n && b[d] >= '0' && b[d] <= '9')
    d++;
  b[d] = '\n';
  mkdir("/var/local/data", 0755);
  mkdir(kGuardDir, 0755);
  fd = open(kGuard, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0) {
    logLine("crash guard: the guard file cannot be written");
    return true;
  }
  long w = write(fd, b, (unsigned long)(d + 1));
  (void)w;
  close(fd);
  return true;
}

// ---- the app object -----------------------------------------------------------------------------------------------------------------
void *g_vtbl[2 + kVtblWords];  // our copy of bmw::PluginApp's primary vtable (offset, typeinfo, the slots)

bool appOnInit(bmw::PluginApp *self) {
  {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = &onEntry;
    self->addHandler(CP_ACT_ENTRY, d);
  }
  {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = &onHudTest;
    self->addHandler(CP_CMD_TEST, d);
  }
  {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = &onRestart;
    self->addHandler(CP_CMD_RESTART, d);
  }
  for (unsigned i = 0; i < CP_SWITCH_N; i++) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = kSwitchStubs[i];
    self->addHandler(kSwitches[i].action, d);
  }
  for (unsigned k = 0; k < CP_PICK_N; k++) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = kPickStubs[k];
    self->addHandler(kPickActions[k], d);
  }
  for (unsigned i = 0; i < kPageStateN; i++) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = kPageStubs[i];
    self->addHandler(kPageStates[i], CP_HANDLER_FOCUS, d);
  }
  bool ok = self->onInit();
  logF("onInit: handlers registered, base onInit -> %ld", ok ? 1 : 0);
  showAll(self);
  return ok;
}
void appOnError(bmw::PluginApp *, unsigned code, const bmw::BasicString<char> &) { logF("onError %ld", (long)code); }
void appOnFinalize(bmw::PluginApp *self) {
  logLine("onFinalize");
  self->onFinalize();
}

bmw::PluginApp *createApp(bmw::IDispatcher &dispatcher, const char *name, const bmw::Bundle &params, const bmw::Bundle &config) {
  static unsigned char storage[0x200];
  logF("create: HMI pid %ld", (long)getpid());
  if (g_app) {
    logLine("create: already created");
    return 0;
  }
  if (!crashGuardAllows())
    return 0;
  memset(storage, 0, sizeof storage);
  bmw::PluginApp *app = new (storage) bmw::PluginApp(dispatcher, bmw::BasicString<char>(name ? name : "CarPlayMenu"),
                                                     1, 0, bmw::RHMI_INTERFACE_VERSION_1, params, config);
  void **base = *(void ***)app;
  void *onInit = dlsym((void *)0, "_ZN3bmw9PluginApp6onInitEv");
  void *onError = dlsym((void *)0, "_ZN3bmw9PluginApp7onErrorEjRKNS_11BasicStringIcEE");
  void *onFinalize = dlsym((void *)0, "_ZN3bmw9PluginApp10onFinalizeEv");
  int sInit = -1, sError = -1, sFinal = -1;
  for (int i = 0; i < (int)kVtblWords; i++) {
    if (onInit && base[i] == onInit && sInit < 0)
      sInit = i;
    if (onError && base[i] == onError && sError < 0)
      sError = i;
    if (onFinalize && base[i] == onFinalize && sFinal < 0)
      sFinal = i;
  }
  if (sInit < 0 || sError < 0 || sFinal < 0) {
    logLine("create: bmw::PluginApp's vtable is not as known here (onInit / onError / onFinalize not found in its slots): "
            "the app is not created, nothing of the HMI is changed");
    logF("slots found (-1 = none): %ld", (long)((sInit + 1) * 10000 + (sError + 1) * 100 + (sFinal + 1)));
    app->~PluginApp();
    return 0;
  }
  memcpy(g_vtbl, base - 2, sizeof g_vtbl);
  g_vtbl[2 + sInit] = (void *)&appOnInit;
  g_vtbl[2 + sError] = (void *)&appOnError;
  g_vtbl[2 + sFinal] = (void *)&appOnFinalize;
  *(void ***)app = g_vtbl + 2;
  g_app = app;
  logF("create: app made, slots onInit / onError / onFinalize = %ld", (long)(sInit * 10000 + sError * 100 + sFinal));
  return app;
}

void destroyApp(void *app) {
  logLine("destroy");
  if (!app)
    return;
  ((bmw::PluginApp *)app)->~PluginApp();  // BMW's destructor on our storage (nothing to free)
  if (app == g_app)
    g_app = 0;
}

}  // namespace

// What ManagedPluginApp::init reads with dlsym: create at +0x10, destroy at +0x14. The library's only exported symbol.
extern "C" {
struct EntryPluginAppInfo {
  unsigned short versionMajor, versionMinor;
  const char *name, *vendor;
  unsigned rhmiInterfaceVersion;
  bmw::PluginApp *(*create)(bmw::IDispatcher &, const char *, const bmw::Bundle &, const bmw::Bundle &);
  void (*destroy)(void *);
};
__attribute__((visibility("default"))) EntryPluginAppInfo pluginAppInfo = {
    1, 0, "CarPlay Advanced Settings", "CarPlayMenu", 1, &createApp, &destroyApp};
}
