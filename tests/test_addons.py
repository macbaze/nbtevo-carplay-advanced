"""Addons (docs/ADDONS.md), built for the host:
- the runner (src/addonrun.cpp, CPA_HOST, every path under a temporary root, a fake clusterhud client): the example addon claims the
  map area and shows its square while its row is on, flashes it on the button, ends when the row goes; an addon built for another
  interface is refused (and counts against max_restarts); menu events are delivered once, those from before its start not at all;
  settings, the route record and the speed file are read; running() turns 0 on the stop file; a failure is restarted up to
  max_restarts, a main that returns 0 is not; a second runner of the same addon ends at once.
- the plugin's side (src/addontab.h, ADDONTAB_HOST): addons.tab parsed (bad lines skipped), a checkbox / radio / button dispatched
  (models, setting files, the command file and its bound), the process addons started by start=boot / start=flag.
- the renderer loader (src/rgaddon.c, RGA_HOST): the first renderer addon's junction, version 3 only, looked for once."""
import os
import shutil
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHS = Path(os.environ.get('CLUSTERHUD_SRC') or ROOT.parent / 'clusterhud').resolve()
HAVE = (CHS / 'include/clusterhud.h').exists() and shutil.which('clang')
PLUGIN = '/var/opt/hmi/data/rw/Plugins/CarPlayMenu'
CFG = '/var/opt/hmi/data/rw/carplaymenu'
SO = '.dylib' if os.uname().sysname == 'Darwin' else '.so'

# A clusterhud client that writes every call to $FAKE_CHS_LOG: a HUD and a cluster with a map area that takes pictures.
FAKE_CHS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "clusterhud.h"
static int owned = -1;
static void note(const char *f, int a, int b, int c) {
  const char *p = getenv("FAKE_CHS_LOG");
  FILE *o = p ? fopen(p, "a") : 0;
  if (o) fprintf(o, "%s %d %d %d\n", f, a, b, c), fclose(o);
}
static int dummy;
chs_t *chs_open(const char *app, uint32_t abi) { note("open", (int)strlen(app), 0, 0); return (chs_t *)&dummy; }
void chs_close(chs_t *c) { note("close", 0, 0, 0); }
int chs_poll(chs_t *c, struct chs_event *ev) {
  if (owned < 0) return 0;
  memset(ev, 0, sizeof *ev);
  ev->type = CHS_EV_OWNED, ev->display = (uint8_t)owned, ev->area = CHS_AREA_MAP;
  owned = -1;
  return 1;
}
int chs_caps(chs_t *c, struct chs_caps *out) {
  memset(out, 0, sizeof *out);
  for (int d = 0; d < 2; d++) {
    out->display[d].installed = 1;
    out->display[d].area[CHS_AREA_MAP].installed = CHS_KIND_BITMAP;
    out->display[d].area[CHS_AREA_MAP].allowed = CHS_KIND_BITMAP;
  }
  return CHS_OK;
}
int chs_claim(chs_t *c, uint8_t d, uint8_t a, uint8_t k, uint32_t f) { note("claim", d, a, k); owned = d; return CHS_E_PENDING; }
int chs_release(chs_t *c, uint8_t d, uint8_t a) { note("release", d, a, 0); return CHS_OK; }
int chs_urgent(chs_t *c, uint8_t d, uint8_t a, uint8_t l, uint32_t ms) { note("urgent", d, a, l); return CHS_OK; }
int chs_bitmap_probe(chs_t *c, uint8_t d, uint8_t a, struct chs_bitmap_info *o) { memset(o, 0, sizeof *o); return CHS_OK; }
int chs_bitmap(chs_t *c, uint8_t d, uint8_t a, const struct chs_bitmap *b) { note("bitmap", d, a, b->pixels ? b->w : 0); return CHS_OK; }
int chs_last_limit(chs_t *c, struct chs_limit *o) { memset(o, 0, sizeof *o); return CHS_OK; }
'''

# An addon for the tests: setting 900 picks what it does (0 report and wait, 1 return 1 at once, 2 return 0 at once); setting 901
# is its interface version (0 = CPA_ADDON_ABI).
PROBE = r'''
#include <stdio.h>
#include "cpa_addon.h"
static int run(const struct cpa_host *h) {
  char b[300];
  int mode = h->setting(900, 0);
  snprintf(b, sizeof b, "PROBE start mode %d s5 %d s6 %d s7 %d data %s", mode, h->setting(5, -7), h->setting(6, -7),
           h->setting(7, -7), h->data_dir);
  h->log(b);
  if (mode == 1) return 1;
  if (mode == 2) return 0;
  struct cpa_route r;
  int ok = h->route(&r);
  snprintf(b, sizeof b, "PROBE route %d valid %d state %d type %d angle %d side %d jt %d dist %u step %u idx %u lanes %u "
           "%u/%d %u/%d %u/%d text '%s' road '%s'", ok, r.valid, r.route_state, r.maneuver_type, r.exit_angle, r.driving_side,
           r.junction_type, r.distance_m, r.step_length_m, r.maneuver_index, r.lanes, r.lane_status[0], r.lane_angle[0],
           r.lane_status[1], r.lane_angle[1], r.lane_status[2], r.lane_angle[2], r.distance_text, r.road);
  h->log(b);
  snprintf(b, sizeof b, "PROBE speed %d carplay %d chs %d", h->speed_kmh(), h->carplay(), h->chs && h->chs->abi == CHS_ABI);
  h->log(b);
  h->log("PROBE ready");
  while (h->running()) {
    struct cpa_menu_event ev;
    while (h->menu_poll(&ev)) {
      snprintf(b, sizeof b, "PROBE event %u %d", ev.action, ev.value);
      h->log(b);
    }
    h->sleep_ms(30);
  }
  h->log("PROBE stopping");
  return 0;
}
static struct cpa_addon a = { CPA_ADDON_ABI, "probe", "0.1", run, 0 };
const struct cpa_addon *cpa_addon_entry(void) {
  extern int probe_abi;
  a.abi = probe_abi ? (uint32_t)probe_abi : CPA_ADDON_ABI;
  return &a;
}
'''

RECORD = ('@routeguidance\nroute_state:n:1\nmaneuver_state:n:0\ndist_to_maneuver:n:450\ndist_to_maneuver_units:n:2\n'
          'dist_to_maneuver_string::450\ncurrent_road::Main Street\nmaneuver_index:n:3\nmaneuver_type:n:2\n'
          'maneuver_exit_angle:n:-90\nmaneuver_driving_side:n:0\nmaneuver_road::High Road\nmaneuver_step_length:n:600\n'
          'maneuver_junction_type:n:0\nlanes::0/1000/0;2/-45/-45,0;1/1000/30\n')


def build(out, args):
    r = subprocess.run(['clang'] + args + ['-o', str(out)], capture_output=True, text=True)
    if r.returncode:
        raise AssertionError(r.stderr)


@unittest.skipUnless(HAVE, 'needs clang and clusterhud (CLUSTERHUD_SRC)')
class RunnerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmpb = tempfile.TemporaryDirectory(prefix='cpa-addon-build-')
        b = cls.bin = Path(cls.tmpb.name)
        (b / 'fakechs.c').write_text(FAKE_CHS)
        inc = ['-I', str(CHS / 'include'), '-I', str(ROOT / 'src')]
        build(b / 'fakechs.o', ['-c', str(b / 'fakechs.c')] + inc)
        (b / 'main.c').write_text('int main(void) { return 3; }  /* the constructor ends the process before this */\n')
        build(b / 'main.o', ['-c', str(b / 'main.c')])
        build(b / 'runner', ['-x', 'c++', '-std=c++14', '-DCPA_HOST', '-DCPA_RESTART_GAP_MS=300', '-Wno-unused-result',
                             str(ROOT / 'src/addonrun.cpp'), '-x', 'none', str(b / 'main.o'), str(b / 'fakechs.o')] + inc)
        build(b / ('example' + SO), ['-shared', '-fPIC', str(ROOT / 'addons/example/addon.c')] + inc)
        (b / 'probe.c').write_text(PROBE)
        for abi in (0, 99):
            (b / ('abi%d.c' % abi)).write_text('int probe_abi = %d;\n' % abi)
            build(b / ('probe%d%s' % (abi, SO)), ['-shared', '-fPIC', str(b / 'probe.c'), str(b / ('abi%d.c' % abi))] + inc)

    @classmethod
    def tearDownClass(cls):
        cls.tmpb.cleanup()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='cpa-addon-')
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        for d in (PLUGIN, CFG, '/dev/shmem', '/var/iap/pps', '/proc'):
            self.at(d).mkdir(parents=True)
        self.procs = []
        self.addCleanup(self.kill_all)

    def kill_all(self):
        for p in self.procs:
            if p.poll() is None:
                p.kill()
                p.wait()

    def at(self, path):
        return self.root / path.lstrip('/')

    def install(self, name, lib, ini=''):
        d = self.at(PLUGIN) / 'addons' / name
        d.mkdir(parents=True, exist_ok=True)
        shutil.copy(self.bin / lib, d / 'addon.so')
        (d / 'addon.ini').write_text('name=%s\nversion=1\nabi=1\nkind=process\nslot=1\n%s' % (name, ini))
        return d

    def setting(self, name, local, text='1\n'):
        d = self.at(CFG) / 'addon' / name
        d.mkdir(parents=True, exist_ok=True)
        if text is None:
            (d / ('a%d' % local)).unlink()
        else:
            (d / ('a%d' % local)).write_text(text)

    def start(self, name):
        env = dict(os.environ, CPA_ROOT=str(self.root), CPA_ADDON=name, FAKE_CHS_LOG=str(self.root / 'chs.log'))
        p = subprocess.Popen([str(self.bin / 'runner')], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.procs.append(p)
        return p

    def log(self, name):
        f = self.at('/dev/shmem') / ('cpa-%s.log' % name)
        return f.read_text() if f.exists() else ''

    def chs(self):
        f = self.root / 'chs.log'
        return f.read_text().splitlines() if f.exists() else []

    def wait_for(self, cond, what, timeout=8):
        end = time.time() + timeout
        while time.time() < end:
            if cond():
                return
            time.sleep(0.05)
        self.fail('timed out waiting for ' + what)

    def cmd(self, name, *lines):
        with open(self.at('/dev/shmem') / ('cpa-%s.cmd' % name), 'a') as f:
            f.write(''.join(l + '\n' for l in lines))

    def test_without_cpa_addon_nothing(self):
        env = dict(os.environ, CPA_ROOT=str(self.root))
        env.pop('CPA_ADDON', None)
        r = subprocess.run([str(self.bin / 'runner')], env=env, timeout=10)
        self.assertEqual(r.returncode, 3)                                              # the program itself ran (cat, on the unit)
        self.assertEqual(list(self.at('/dev/shmem').iterdir()), [])

    def test_bad_name_nothing(self):
        for name in ('Bad', '', 'a' * 25, '../x'):
            env = dict(os.environ, CPA_ROOT=str(self.root), CPA_ADDON=name)
            subprocess.run([str(self.bin / 'runner')], env=env, timeout=10)
        self.assertEqual(list(self.at('/dev/shmem').iterdir()), [])

    def test_example_shows_flashes_and_ends_with_its_row(self):
        self.install('example', 'example' + SO, 'start=flag\nflag=3\n')
        self.setting('example', 3)
        p = self.start('example')
        self.wait_for(lambda: 'bitmap 1 2 32' in self.chs(), 'the square on the HUD')
        self.assertIn('claim 1 2 8', self.chs())                                       # the HUD's map area, bitmaps
        self.assertIn('example: claimed the HUD', self.log('example'))
        n = len(self.chs())
        self.cmd('example', '1 4 1')                                                   # "Flash it"
        self.wait_for(lambda: self.chs()[n:].count('bitmap 1 2 0') >= 3, 'three flashes')
        self.setting('example', 3, None)                                               # the row off: the runner ends
        p.wait(timeout=10)
        self.assertEqual(self.chs()[-2:], ['release 1 2 0', 'close 0 0 0'])
        log = self.log('example')
        self.assertIn('running() turns 0: its row is off (start=flag)', log)
        self.assertIn('the addon ended (main returned 0)', log)
        self.assertFalse((self.at('/dev/shmem') / 'cpa-example.pid').exists())
        self.assertTrue((self.at(CFG) / 'addon/example').is_dir())

    def test_flag_start_with_the_row_off_does_not_start(self):
        self.install('example', 'example' + SO, 'start=flag\nflag=3\n')
        self.start('example').wait(timeout=10)
        self.assertIn('not started again: its row is off (start=flag)', self.log('example'))
        self.assertEqual(self.chs(), [])

    def test_abi_mismatch_refused_and_counted(self):
        self.install('probe', 'probe99' + SO, 'max_restarts=1\n')
        self.start('probe').wait(timeout=10)
        log = self.log('probe')
        self.assertEqual(log.count('built for interface 99, the runner has 1: not started'), 2)
        self.assertIn('restart 1 of 1', log)
        self.assertIn('no restart left (max_restarts 1)', log)
        self.assertNotIn('PROBE', log)

    def test_events_once_settings_route_speed_and_stop(self):
        self.install('probe', 'probe0' + SO)
        self.setting('probe', 5)
        self.setting('probe', 7, '42\n')
        self.cmd('probe', '7 1 1', '8 2 0')                                            # before the start: not delivered
        self.at('/var/iap/pps/routeguidance').write_text(RECORD)
        now = int(time.clock_gettime(time.CLOCK_MONOTONIC) * 1000) & 0xffffffff
        self.at('/dev/shmem/carplaymenu-speed').write_text('CPS1 %d 87\n' % now)
        p = self.start('probe')
        self.wait_for(lambda: 'PROBE ready' in self.log('probe'), 'the probe')
        log = self.log('probe')
        self.assertIn('PROBE start mode 0 s5 1 s6 -7 s7 42 data %s/addon/probe' % self.at(CFG), log)
        self.assertIn("PROBE route 1 valid 1 state 1 type 2 angle -90 side 0 jt 0 dist 450 step 600 idx 3 lanes 3 "
                      "0/0 2/-45 1/30 text '450 m' road 'High Road'", log)
        self.assertIn('PROBE speed 87 carplay 0 chs 1', log)
        self.cmd('probe', '9 4 1', '10 5 -3', '11 6')                                  # the last line is incomplete
        self.wait_for(lambda: 'PROBE event 5 -3' in self.log('probe'), 'the events')
        time.sleep(0.3)
        self.cmd('probe', '12 8 1')
        self.wait_for(lambda: 'PROBE event 8 1' in self.log('probe'), 'a later event')
        log = self.log('probe')
        self.assertEqual([l for l in log.splitlines() if l.startswith('PROBE event')],
                         ['PROBE event 4 1', 'PROBE event 5 -3', 'PROBE event 8 1'])
        (self.at('/dev/shmem') / 'cpa-probe.stop').write_text('')
        p.wait(timeout=10)
        log = self.log('probe')
        self.assertIn('running() turns 0: the stop file is there', log)
        self.assertIn('PROBE stopping', log)
        self.assertFalse((self.at('/dev/shmem') / 'cpa-probe.stop').exists())

    def test_route_and_speed_absent_or_stale(self):
        self.install('probe', 'probe0' + SO)
        self.at('/dev/shmem/carplaymenu-speed').write_text('CPS1 %d 50\n' % ((int(time.clock_gettime(time.CLOCK_MONOTONIC) * 1000)
                                                                               - 6000) & 0xffffffff))
        p = self.start('probe')
        self.wait_for(lambda: 'PROBE ready' in self.log('probe'), 'the probe')
        log = self.log('probe')
        self.assertIn("PROBE route 1 valid 0 state 0 type -1 angle 0 side 0 jt 0 dist 4294967295", log)
        self.assertIn('PROBE speed -1 carplay 0', log)
        (self.at('/dev/shmem') / 'cpa-probe.stop').write_text('')
        p.wait(timeout=10)

    def test_carplay_from_mm_ipod(self):
        self.install('probe', 'probe0' + SO)
        sleeper = subprocess.Popen(['sleep', '30'])
        self.addCleanup(lambda: (sleeper.kill(), sleeper.wait()))
        d = self.at('/proc') / str(sleeper.pid)
        d.mkdir()
        (d / 'exefile').write_text('/fs/sda0/opt/conn/bin/carplay/mm-ipod')
        p = self.start('probe')
        self.wait_for(lambda: 'PROBE ready' in self.log('probe'), 'the probe')
        self.assertIn('carplay 1', self.log('probe'))
        (self.at('/dev/shmem') / 'cpa-probe.stop').write_text('')
        p.wait(timeout=10)

    def test_failure_restarted_up_to_max_and_return_0_ends(self):
        self.install('probe', 'probe0' + SO, 'max_restarts=2\n')
        self.setting('probe', 900, '1\n')
        t = time.time()
        self.start('probe').wait(timeout=10)
        log = self.log('probe')
        self.assertEqual(log.count('PROBE start mode 1'), 3)
        self.assertIn('restart 1 of 2', log)
        self.assertIn('restart 2 of 2', log)
        self.assertIn('no restart left (max_restarts 2)', log)
        self.assertGreaterEqual(time.time() - t, 0.6)                                  # the gap between two starts
        self.setting('probe', 900, '2\n')
        self.start('probe').wait(timeout=10)
        log = self.log('probe')
        self.assertEqual(log.count('PROBE start mode 2'), 1)
        self.assertTrue(log.rstrip().endswith('runner: ended'))

    def test_max_restarts_clamped_and_zero(self):
        self.install('probe', 'probe0' + SO, 'max_restarts=0\n')
        self.setting('probe', 900, '1\n')
        self.start('probe').wait(timeout=10)
        self.assertEqual(self.log('probe').count('PROBE start mode 1'), 1)
        self.install('probe', 'probe0' + SO, 'max_restarts=9\n')
        self.start('probe').wait(timeout=20)
        self.assertIn('max_restarts=5', self.log('probe'))

    def test_only_one_runner(self):
        self.install('probe', 'probe0' + SO)
        p = self.start('probe')
        self.wait_for(lambda: 'PROBE ready' in self.log('probe'), 'the probe')
        self.start('probe').wait(timeout=10)
        self.assertIn('another runner of this addon is alive: this one ends', self.log('probe'))
        self.assertIsNone(p.poll())
        (self.at('/dev/shmem') / 'cpa-probe.stop').write_text('')
        p.wait(timeout=10)

    def test_addon_so_removed_ends_it(self):
        d = self.install('probe', 'probe0' + SO)
        p = self.start('probe')
        self.wait_for(lambda: 'PROBE ready' in self.log('probe'), 'the probe')
        (d / 'addon.so').unlink()
        p.wait(timeout=10)
        self.assertIn('running() turns 0: addon.so is gone', self.log('probe'))


TAB_MAIN = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char g_plugin[512], g_cfg[512], g_shm[512];
#define ADDONTAB_HOST 1
#define ADDON_PLUGIN g_plugin
#define ADDON_CFG g_cfg
#define ADDON_SHMEM g_shm
#include "addontab.h"
static void logLine(const char *s) { printf("LOG %s\n", s); }
static void update(unsigned model, bool on) { printf("MODEL %u %d\n", model, on ? 1 : 0); }
static void start(const char *name) { printf("START %s\n", name); }
int main(int argc, char **argv) {
  snprintf(g_plugin, sizeof g_plugin, "%s", getenv("T_PLUGIN"));
  snprintf(g_cfg, sizeof g_cfg, "%s", getenv("T_CFG"));
  snprintf(g_shm, sizeof g_shm, "%s", getenv("T_SHM"));
  addons::g_log = logLine;
  addons::load();
  for (int i = 0; i < addons::g_nRows; i++) {
    const addons::Row &r = addons::g_rows[i];
    printf("ROW %s %u %u %u %u %u on %d\n", addons::g_addons[r.addon].name, r.action, r.local, r.type, r.model, r.group,
           addons::on(r) ? 1 : 0);
  }
  addons::g_start = getenv("T_SAFE") ? 0 : start;
  printf("STARTED %d\n", addons::startProcesses());
  for (int i = 1; i < argc; i++) {  // the actions to use, by number
    unsigned a = (unsigned)atoi(argv[i]);
    for (int k = 0; k < addons::g_nRows; k++)
      if (addons::g_rows[k].action == a)
        printf("ACT %u %d\n", a, addons::act(&addons::g_rows[k], update) ? 1 : 0);
  }
  addons::Row bogus = {};
  printf("BOGUS %d\n", addons::act(&bogus, update) ? 1 : 0);
  return 0;
}
'''


@unittest.skipUnless(shutil.which('clang'), 'needs clang')
class AddonTabTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmpb = tempfile.TemporaryDirectory(prefix='cpa-addontab-build-')
        b = Path(cls.tmpb.name)
        (b / 'main.cpp').write_text(TAB_MAIN)
        cls.exe = b / 'addontab'
        build(cls.exe, ['-x', 'c++', '-std=c++14', '-I', str(ROOT / 'src'), str(b / 'main.cpp'), '-lc++'])

    @classmethod
    def tearDownClass(cls):
        cls.tmpb.cleanup()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='cpa-addontab-')
        self.addCleanup(self.tmp.cleanup)
        r = Path(self.tmp.name)
        self.plugin, self.cfg, self.shm = r / 'plugin', r / 'cfg', r / 'shm'
        for d in (self.plugin, self.cfg, self.shm):
            d.mkdir()

    def run_tab(self, *acts, safe=False):
        env = dict(os.environ, T_PLUGIN=str(self.plugin), T_CFG=str(self.cfg), T_SHM=str(self.shm))
        if safe:
            env['T_SAFE'] = '1'
        r = subprocess.run([str(self.exe)] + [str(a) for a in acts], env=env, capture_output=True, text=True, timeout=10)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.splitlines()

    def addon(self, name, ini='kind=process\n'):
        d = self.plugin / 'addons' / name
        d.mkdir(parents=True)
        (d / 'addon.so').write_bytes(b'\x7fELF')
        (d / 'addon.ini').write_text('name=%s\n%s' % (name, ini))

    def test_parse_and_dispatch(self):
        (self.plugin / 'addons.tab').write_text(
            'example 11003 3 check 11007\n'
            'example 11004 4 button 11008\n'
            'example 11010 10 radio 11012 11002\n'
            'example 11011 11 radio 11013 11002\n'
            'Bad 11005 5 check 11009\n'                      # a name outside a-z 0-9 -
            'example 12003 3 check 12007\n'                  # another slot than its other rows
            'example 11033 3 check 11037\n'                  # not 10000 + 1000 k + local
            'example 11003 3 check 11007\n'                  # the action twice
            'example 11006 6 check 900\n'                    # a model outside 10000..19999
            'example 11020 20 slider 11021\n'                # an unknown type
            'other 15001 1 check 15002\n')
        out = self.run_tab()
        rows = [l for l in out if l.startswith('ROW')]
        self.assertEqual(rows, ['ROW example 11003 3 1 11007 0 on 0', 'ROW example 11004 4 3 0 0 on 0',
                                'ROW example 11010 10 2 11012 11002 on 0', 'ROW example 11011 11 2 11013 11002 on 0',
                                'ROW other 15001 1 1 15002 0 on 0'])
        self.assertEqual(len([l for l in out if 'addons.tab line' in l and 'skipped' in l]), 6)
        out = self.run_tab(11003, 11004, 11011, 11010, 15001)
        self.assertIn('MODEL 11007 1', out)
        self.assertEqual([l for l in out if l.startswith('MODEL 1101')], ['MODEL 11012 0', 'MODEL 11013 1',
                                                                          'MODEL 11012 1', 'MODEL 11013 0'])
        self.assertNotIn('MODEL 0 1', out)                                             # a button updates no model
        self.assertIn('BOGUS 0', out)                                                  # a pointer that is not one of the rows
        a = self.cfg / 'addon/example'
        self.assertEqual(sorted(p.name for p in a.iterdir()), ['a10', 'a3'])
        self.assertEqual((self.shm / 'cpa-example.cmd').read_text(), '1 3 1\n2 4 1\n3 11 1\n4 10 1\n')
        self.assertEqual((self.shm / 'cpa-other.cmd').read_text(), '1 1 1\n')
        out = self.run_tab(11003)                                                      # a new HMI start: the state from the files
        self.assertIn('ROW example 11003 3 1 11007 0 on 1', out)
        self.assertIn('ROW example 11010 10 2 11012 11002 on 1', out)
        self.assertIn('MODEL 11007 0', out)
        self.assertFalse((a / 'a3').exists())
        self.assertTrue((self.shm / 'cpa-example.cmd').read_text().endswith('4 10 1\n5 3 0\n'))  # the sequence goes on

    def test_command_file_bounded(self):
        (self.plugin / 'addons.tab').write_text('example 10004 4 button 10008\n')
        self.run_tab(*([10004] * 400))
        text = (self.shm / 'cpa-example.cmd').read_text()
        self.assertLessEqual(len(text), 4096 + 20)
        self.assertTrue(text.endswith('400 4 1\n'))
        first = text.splitlines()[0].split()
        self.assertEqual(len(first), 3)                                                # complete lines only

    def test_bounds(self):
        (self.plugin / 'addons.tab').write_text('x' * 20000)
        out = self.run_tab()
        self.assertFalse([l for l in out if l.startswith('ROW')])
        lines = ''.join('a%d %d %d check %d\n' % (i % 12, 10000 + (i % 10) * 1000 + i // 10 + 1, i // 10 + 1, 10000 + i)
                        for i in range(300))
        (self.plugin / 'addons.tab').write_text(lines)
        out = self.run_tab()
        self.assertLessEqual(len([l for l in out if l.startswith('ROW')]), 256)
        self.assertLessEqual(len({l.split()[1] for l in out if l.startswith('ROW')}), 10)

    def test_process_addons_started(self):
        self.addon('boot1')
        self.addon('renderer1', 'kind=renderer\n')
        self.addon('both1', 'kind=both\nstart=boot\n')
        self.addon('flagged', 'kind=process\nstart=flag\nflag=3\n')
        self.addon('flagbad', 'kind=process\nstart=flag\n')
        (self.plugin / 'addons' / 'Bad').mkdir()
        (self.plugin / 'addons.tab').write_text('flagged 12003 3 check 12007\n')
        out = self.run_tab()
        self.assertEqual(sorted(l for l in out if l.startswith('START ')), ['START boot1', 'START both1'])
        self.assertIn('LOG CarPlayMenu: addon flagged: starts with its row 3 (off now)', out)
        self.assertIn('LOG CarPlayMenu: addon flagbad: start=flag without a flag=1..999: not started', out)
        self.assertTrue([l for l in out if 'folder Bad skipped' in l])
        out = self.run_tab(12003)                                                      # its row switched on: started
        self.assertEqual(out.count('START flagged'), 1)
        out = self.run_tab()                                                           # on at the next HMI start: started there
        self.assertIn('START flagged', out)
        out = self.run_tab(12003)                                                      # off: not started again
        self.assertEqual(out.count('START flagged'), 1)
        out = self.run_tab(safe=True)
        self.assertFalse([l for l in out if l.startswith('START ')])
        self.assertIn('STARTED 0', out)


RGA_MAIN = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
char rga_test_dir[512];
int rg_file_read(const char *path, char *buf, unsigned cap) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  int n = (int)fread(buf, 1, cap - 1, f);
  fclose(f);
  buf[n] = 0;
  return n;
}
void rg_log_line(const char *s) { printf("LOG %s", s); }
struct cpa_junction;
const struct cpa_junction *rga_junction(void);
int main(void) {
  snprintf(rga_test_dir, sizeof rga_test_dir, "%s", getenv("T_PLUGIN"));
  const void *a = rga_junction(), *b = rga_junction();
  printf("FOUND %d SAME %d\n", a != 0, a == b);
  return 0;
}
'''
RENDERER = r'''
#include "cpa_addon.h"
static int hk(int kind) { return 1; }
static int rd(const struct cpa_junction_req *r) { return 0; }
static uint32_t dm(uint32_t type, int32_t angle, int32_t lht, int32_t next) { return 0; }
static struct cpa_junction j;
static struct cpa_addon a = { CPA_ADDON_ABI, "r", "1", 0, &j };
const struct cpa_addon *cpa_addon_entry(void) {
  j.version = VERSION;
  j.has_kind = hk, j.render = rd, j.drive_ms = dm;
  return &a;
}
'''


@unittest.skipUnless(HAVE, 'needs clang and clusterhud (CLUSTERHUD_SRC)')
class RendererLoaderTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='cpa-rga-')
        self.addCleanup(self.tmp.cleanup)
        r = self.r = Path(self.tmp.name)
        inc = ['-I', str(CHS / 'include'), '-I', str(ROOT / 'src')]
        (r / 'main.c').write_text(RGA_MAIN)
        build(r / 'rga', ['-DRGA_HOST', '-DRGHOOK_CHS', '-DRGA_PLUGIN=rga_test_dir', '-include', 'stddef.h',
                          str(r / 'main.c'), str(ROOT / 'src/rgaddon.c')] + inc)
        (r / 'renderer.c').write_text(RENDERER)
        for v in (3, 2):
            build(r / ('r%d%s' % (v, SO)), ['-shared', '-fPIC', '-DVERSION=%d' % v, str(r / 'renderer.c')] + inc)
        self.plugin = r / 'plugin'

    def addon(self, name, lib, kind):
        d = self.plugin / 'addons' / name
        d.mkdir(parents=True)
        shutil.copy(self.r / lib, d / 'addon.so')
        (d / 'addon.ini').write_text('name=%s\nkind=%s\n' % (name, kind))

    def run_rga(self):
        r = subprocess.run([str(self.r / 'rga')], env=dict(os.environ, T_PLUGIN=str(self.plugin)), capture_output=True, text=True,
                           timeout=10)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def test_none(self):
        self.assertIn('FOUND 0 SAME 1', self.run_rga())

    def test_version_3_only_and_not_process_addons(self):
        self.addon('old', 'r2' + SO, 'renderer')
        self.addon('proc', 'r3' + SO, 'process')
        out = self.run_rga()
        self.assertIn('RG addon old: not used: junction version not 3', out)
        self.assertIn('FOUND 0', out)
        self.addon('new', 'r3' + SO, 'both')
        out = self.run_rga()
        self.assertIn('RG addon new 1: junction renderer loaded', out)
        self.assertIn('FOUND 1 SAME 1', out)
        self.assertEqual(out.count('junction renderer loaded'), 1)                     # looked for once


if __name__ == '__main__':
    unittest.main()
