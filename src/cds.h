// SPDX-License-Identifier: LicenseRef-PolyForm-Noncommercial-1.0.0
// The car's values from the HMI's car data service (CDS), for an app's gauges: read only.
//
// A menu plugin can subscribe to CDS properties: bmw::PluginApp::cdsAddPropertyChangedEventHandler(name, 0, delegate) calls the
// delegate on the HMI's thread with the property's value as JSON text in a BasicString<unsigned short> (UTF-16, its data pointer
// first, NUL-terminated); cdsIsPropertyAvailable(name) says whether the HMI has the property at all. Both are in libAppFramework
// (HMI 1703 and later; checked in 1703's). They are looked up with dlsym, never imported: on an HMI without them the plugin loads
// as before and this does nothing. The subscription is made on the plugin's own thread 1.5 s after onInit, through
// PluginApp::post(Runnable*, ms) (NBT-AAD and iDrive Plus subscribe that late as well; a Runnable is a vtable pointer whose slot 2
// after the two header words is run()). The property names are IDriveConnectKit's (MIT), the same as the HMI's remoting table.
//
// The delegate only copies the text into its slot (a sequence counter around the copy, no lock, nothing that waits: it runs on
// the HMI's thread). A thread of ours writes the slots every 500 ms, when one changed, to /dev/shmem/carplaymenu-cds as one record
// of kRecord bytes in a single write without O_TRUNC (QNX's /dev/shmem has no rename, and O_TRUNC leaves a moment of an empty
// file): "CDS1 <ms>" and then "<property> <ms since its last change> <JSON>" per property that has a value, padded with newlines.
// An installer app reads it. The first two values of each property also go to the log, to see the
// formats. The switch file no_cds turns it off; safe mode leaves it off.
namespace cds {

#ifndef CDS_FILE  // tests/test_cds.py: a file of its own
#define CDS_FILE "/dev/shmem/carplaymenu-cds"
#define CDS_OFF "/var/opt/hmi/data/rw/carplaymenu/no_cds"
#endif
const char *const kFile = CDS_FILE;
const char *const kOff = CDS_OFF;
const unsigned kRecord = 8192;
const unsigned kValue = 300;  // the longest value seen elsewhere is a window's state, ~70 characters

const char *const kProps[] = {
  "engine.RPMSpeed",        "driving.speedActual",   "engine.temperature",          "sensors.fuel",
  "engine.rangeCalc",       "sensors.battery",       "driving.odometer",            "driving.averageConsumption",
  "engine.consumption",     "sensors.temperatureExterior", "sensors.temperatureInterior", "driving.gear",
  "driving.acceleratorPedal", "engine.torque",       "driving.acceleration",
};
const unsigned kN = sizeof(kProps) / sizeof(kProps[0]);

struct Slot {
  volatile u32 seq;  // odd while the HMI's thread copies
  volatile u32 at;   // nowMs() of the last change
  unsigned short len;
  char text[kValue];
};
Slot g_slots[kN];
volatile u32 g_changes;
u32 g_logged[kN];

// Delegate<bool, const BasicString<unsigned short>&, void, void, void>: the object, then the stub
struct Delegate {
  void *object;
  bool (*stub)(void *, const bmw::BasicString<unsigned short> &);
};
typedef void (*AddFn)(bmw::PluginApp *, bmw::BasicString<char> &, unsigned, const Delegate &);
typedef bool (*AvailFn)(bmw::PluginApp *, bmw::BasicString<char> &);
typedef void (*PostFn)(bmw::PluginApp *, void *, unsigned);
AddFn g_add;
AvailFn g_avail;
PostFn g_post;

// on the HMI's thread: the text into its slot, ASCII (anything else as '?'); nothing that waits
bool changed(void *object, const bmw::BasicString<unsigned short> &v) {
  u32 i = (u32)(unsigned long)object;  // the property's index travels as the delegate's object
  if (i >= kN)
    return true;
  Slot &s = g_slots[i];
  const unsigned short *p = v.m_data;
  __atomic_add_fetch(&s.seq, 1, __ATOMIC_ACQ_REL);
  unsigned n = 0;
  while (p && p[n] && n < kValue - 1) {
    unsigned short c = p[n];
    s.text[n] = c >= 0x20 && c < 0x7f ? (char)c : '?';  // a newline in the value would split the record's line
    n++;
  }
  s.text[n] = 0;
  s.len = (unsigned short)n;
  s.at = hud::nowMs();
  __atomic_add_fetch(&s.seq, 1, __ATOMIC_ACQ_REL);
  __atomic_add_fetch(&g_changes, 1, __ATOMIC_ACQ_REL);
  return true;
}

// a stable copy of a slot (the HMI's thread may write it meanwhile): false when it has no value yet
bool copySlot(u32 i, char *out, u32 *at) {
  Slot &s = g_slots[i];
  for (int tries = 0; tries < 8; tries++) {
    u32 a = __atomic_load_n(&s.seq, __ATOMIC_ACQUIRE);
    if (a & 1) {
      usleep(1000);
      continue;
    }
    unsigned n = s.len < kValue ? s.len : kValue - 1;
    memcpy(out, s.text, n);
    out[n] = 0;
    *at = s.at;
    if (__atomic_load_n(&s.seq, __ATOMIC_ACQUIRE) == a)
      return a != 0 && n > 0;
  }
  return false;
}

char g_rec[kRecord];
void writeRecord() {
  u32 now = hud::nowMs();
  int k = snprintf(g_rec, kRecord, "CDS1 %u\n", now);
  char v[kValue];
  for (u32 i = 0; i < kN && k < (int)kRecord; i++) {
    u32 at = 0;
    if (!copySlot(i, v, &at))
      continue;
    int w = snprintf(g_rec + k, kRecord - k, "%s %u %s\n", kProps[i], now - at, v);
    if (w < 0 || k + w >= (int)kRecord)
      break;
    k += w;
  }
  memset(g_rec + k, '\n', kRecord - k);
  int fd = open(kFile, O_WRONLY | O_CREAT, 0644);
  if (fd < 0)
    return;
  write(fd, g_rec, kRecord);
  close(fd);
}

void *writer(void *) {
  u32 seen = 0;
  for (;;) {
    usleep(500000);
    u32 c = __atomic_load_n(&g_changes, __ATOMIC_ACQUIRE);
    if (c == seen)
      continue;
    seen = c;
    writeRecord();
    for (u32 i = 0; i < kN; i++) {  // the first two values of each property, for their format
      if (g_logged[i] >= 2 || !__atomic_load_n(&g_slots[i].seq, __ATOMIC_ACQUIRE))
        continue;
      char v[kValue], b[kValue + 64];
      u32 at;
      if (!copySlot(i, v, &at))
        continue;
      g_logged[i]++;
      snprintf(b, sizeof b, "CarPlayMenu: CDS %s = %s", kProps[i], v);
      logLine(b);
    }
  }
  return 0;
}

// the plugin's thread, 1.5 s after onInit: subscribe to every property the HMI has
struct Runnable {
  void **vptr;
  u32 pad[7];  // the framework sees a bmw::Runnable; nothing of it but the vtable is known
};
Runnable g_run;
void *g_runVtbl[5];
void runNoop(void *) {}
void subscribe(void *) {
  if (!g_app)
    return;
  unsigned n = 0, missing = 0;
  for (u32 i = 0; i < kN; i++) {
    bmw::BasicString<char> name(kProps[i]);
    if (g_avail && !g_avail(g_app, name)) {
      missing++;
      continue;
    }
    Delegate d;
    d.object = (void *)(unsigned long)i;
    d.stub = changed;
    g_add(g_app, name, 0, d);
    n++;
  }
  int t;
  bool th = pthread_create(&t, 0, writer, 0) == 0;
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: CDS: %u properties subscribed (%u not in this HMI)%s", n, missing,
           th ? "" : "; the writer thread failed, nothing is written");
  logLine(b);
}

// from appOnInit, after the base onInit
void start(bmw::PluginApp *app) {
  if (g_safe || flagGet(kOff)) {
    logLine(g_safe ? "CarPlayMenu: CDS: off in safe mode" : "CarPlayMenu: CDS: off (no_cds)");
    return;
  }
  void *fw = dlopen("libAppFramework.A.so", 2);
  void **rv = 0;
  if (fw) {
    g_add = (AddFn)dlsym(fw, "_ZN3bmw9PluginApp33cdsAddPropertyChangedEventHandlerERNS_11BasicStringIcEEjRKNS_8DelegateIbRKNS1_ItEEvvvEE");
    g_avail = (AvailFn)dlsym(fw, "_ZN3bmw9PluginApp22cdsIsPropertyAvailableERNS_11BasicStringIcEE");
    g_post = (PostFn)dlsym(fw, "_ZN3bmw9PluginApp4postEPNS_8RunnableEj");
    rv = (void **)dlsym(fw, "_ZTVN3bmw8RunnableE");
  }
  if (!g_add || !g_post || !rv) {
    logLine("CarPlayMenu: CDS: this HMI's framework has no CDS subscription or no post: not read");
    return;
  }
  memcpy(g_runVtbl, rv, sizeof g_runVtbl);  // offset-to-top, typeinfo, the two destructors, run
  g_runVtbl[2] = (void *)&runNoop;          // the framework never owns it: no destructor work
  g_runVtbl[3] = (void *)&runNoop;
  g_runVtbl[4] = (void *)&subscribe;
  g_run.vptr = g_runVtbl + 2;
  g_post(app, &g_run, 1500);
}

}  // namespace cds
