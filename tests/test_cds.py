"""2.0: the car's values from the HMI's car data service for gauges (src/cds.h). Built for this computer with a made-up
framework in place of libAppFramework: the subscription is posted and made on "the plugin's thread" (the test runs the Runnable),
properties the HMI lacks are skipped, values arrive as UTF-16 JSON and are written to the record ("CDS1 <ms>", then
"<property> <ms> <JSON>", newline padding, one size), the first two values of each property are logged, and the switch no_cds or a
framework without the calls leaves everything off."""
import subprocess, tempfile, time, unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAIN = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
typedef unsigned int u32;
namespace bmw {
template <typename T> class BasicString { public: BasicString(const T *s) : m_data((T *)s) {} ~BasicString() {} T *m_data; };
class PluginApp { public: int dummy; };
}
namespace hud { u32 nowMs() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); } }
static void logLine(const char *s) { printf("LOG %s\n", s); fflush(stdout); }
static bool flagGet(const char *p) { return access(p, F_OK) == 0; }
static bool g_safe;
static bmw::PluginApp g_appObj, *g_app = &g_appObj;
static int g_noFw;
static void *fake_dlopen(const char *, int) { return g_noFw ? 0 : (void *)1; }
static void *fake_dlsym(void *, const char *name);
static int fake_pthread_create(int *, const void *, void *(*f)(void *), void *a) { pthread_t t; return pthread_create(&t, 0, f, a); }
#define dlopen fake_dlopen
#define dlsym fake_dlsym
#define pthread_create fake_pthread_create
#include "cds.h"
#undef pthread_create
static void *g_posted; static unsigned g_postMs;
static cds::Delegate g_d[cds::kN]; static int g_subs;
static void fakeAdd(bmw::PluginApp *, bmw::BasicString<char> &n, unsigned id, const cds::Delegate &d) {
  printf("SUB %s %u\n", n.m_data, id); g_d[g_subs++] = d;
}
static bool fakeAvail(bmw::PluginApp *, bmw::BasicString<char> &n) { return strcmp(n.m_data, "engine.torque") != 0; }
static void fakePost(bmw::PluginApp *, void *r, unsigned ms) { g_posted = r; g_postMs = ms; }
static void *g_vt[5] = { 0, 0, 0, 0, 0 };
static void *fake_dlsym(void *, const char *name) {
  if (strstr(name, "cdsAddPropertyChangedEventHandler")) return (void *)fakeAdd;
  if (strstr(name, "cdsIsPropertyAvailable")) return (void *)fakeAvail;
  if (strstr(name, "4postEPNS_8RunnableEj")) return (void *)fakePost;
  if (!strcmp(name, "_ZTVN3bmw8RunnableE")) return g_vt;
  return 0;
}
static void send(int sub, const char *ascii) {
  unsigned short w[400]; int i = 0;
  for (; ascii[i]; i++) w[i] = (unsigned char)ascii[i];
  w[i] = 0;
  bmw::BasicString<unsigned short> v(w);
  g_d[sub].stub(g_d[sub].object, v);
}
int main(int argc, char **argv) {
  g_noFw = argc > 1 && !strcmp(argv[1], "nofw");
  cds::start(g_app);
  if (!g_posted) { printf("NOT POSTED\n"); return 0; }
  printf("POSTED %u\n", g_postMs);
  void **vp = *(void ***)g_posted;
  ((void (*)(void *))vp[2])(g_posted);  /* run() */
  /* the first subscribed (engine.RPMSpeed) gets three values, the fourth (sensors.fuel) one, with a non-ASCII character and a newline */
  send(0, "{\"RPMSpeed\":800}"); send(0, "{\"RPMSpeed\":900}"); send(0, "{\"RPMSpeed\":1000}");
  unsigned short w[] = { '{', '"', 'f', 0xe9, '"', ':', '\n', '1', '}', 0 };
  bmw::BasicString<unsigned short> v(w);
  g_d[3].stub(g_d[3].object, v);
  usleep(1300000);
  printf("DONE\n");
  return 0;
}
'''


class CdsReader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        cls.file, cls.off = d / 'cds', d / 'no_cds'
        (d / 'main.cpp').write_text(MAIN)
        cls.exe = d / 'cds_test'
        subprocess.run(['c++', '-std=c++11', '-Wno-writable-strings', '-DCDS_FILE="%s"' % cls.file, '-DCDS_OFF="%s"' % cls.off,
                        '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(d / 'main.cpp'), '-lpthread'], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_it(self, *args):
        if self.file.exists():
            self.file.unlink()
        return subprocess.run([str(self.exe), *args], capture_output=True, text=True, timeout=20).stdout

    def test_subscribed_late_on_the_plugin_thread_and_written(self):
        out = self.run_it()
        self.assertIn('POSTED 1500', out)
        subs = [l.split()[1] for l in out.splitlines() if l.startswith('SUB ')]
        self.assertEqual(subs[0], 'engine.RPMSpeed')
        self.assertNotIn('engine.torque', subs, 'a property the HMI does not have is not subscribed')
        self.assertEqual(len(subs), 14)
        self.assertIn('14 properties subscribed (1 not in this HMI)', out)
        rec = self.file.read_bytes()
        self.assertEqual(len(rec), 8192, 'one record of one size')
        lines = [l for l in rec.decode('ascii').split('\n') if l]
        self.assertRegex(lines[0], r'^CDS1 \d+$')
        rpm = [l for l in lines if l.startswith('engine.RPMSpeed ')]
        self.assertEqual(len(rpm), 1)
        self.assertRegex(rpm[0], r'^engine\.RPMSpeed \d+ \{"RPMSpeed":1000\}$', 'the latest value')
        fuel = [l for l in lines if l.startswith('sensors.fuel ')]
        self.assertRegex(fuel[0], r'^sensors\.fuel \d+ \{"f\?":\?1\}$', 'non-ASCII and the newline as ?')
        self.assertEqual(len(lines), 3, 'only properties that have a value')
        logged = [l for l in out.splitlines() if 'CDS engine.RPMSpeed =' in l]
        self.assertLessEqual(len(logged), 2, 'at most the first two values of a property logged')
        self.assertGreaterEqual(len(logged), 1)

    def test_off_by_switch(self):
        self.off.write_text('1')
        try:
            out = self.run_it()
        finally:
            self.off.unlink()
        self.assertIn('NOT POSTED', out)
        self.assertIn('CDS: off (no_cds)', out)
        self.assertFalse(self.file.exists())

    def test_framework_without_the_calls(self):
        out = self.run_it('nofw')
        self.assertIn('NOT POSTED', out)
        self.assertIn('no CDS subscription', out)


if __name__ == '__main__':
    unittest.main()
