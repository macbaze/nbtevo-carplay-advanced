"""src/cptest.h, the Full HUD picture (CPM_TEST=full, started by the installer app over SSH): built for the host against a fake
clusterhud client (the real clusterhud.h from CLUSTERHUD_SRC, default ../clusterhud) on a virtual clock, so the 20 s hold runs at
once. Covers: the claim with CHS_CLAIM_EXTENDED on the HUD, the measured extended box preferred over the profile's, one picture of
the extended size (width rounded down to a multiple of 4) sent with CHS_BMP_EXTENDED at the extended origin and again every 2 s,
stripes only outside the nominal box, the frames, the FULLHUD lines on standard output; the profile's box when nothing is measured
in 8 s; no extended box, no service, a refused claim, a picture refused at once (with its limit) or later by event. And CPM_TEST=caps
(the cluster family without drawing): measured, the profile's only, no service; it claims nothing."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHS = Path(os.environ.get('CLUSTERHUD_SRC') or ROOT.parent / 'clusterhud').resolve()
HAVE = (CHS / 'include/clusterhud.h').exists()

MAIN = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include "clusterhud.h"
#include "src/hudvideo.h"
static void logLine(const char *s) { fprintf(stderr, "LOG %s\n", s); }
static void chsLog(const char *pre, int code, const char *post) { fprintf(stderr, "LOG %s%d%s\n", pre, code, post); }
static void versionsLog(const char *pre) { fprintf(stderr, "LOG %sversions\n", pre); }
struct FakeApi {
  unsigned long long t = 5000000;
  unsigned long long now_us() { return t; }
  void sleep_ms(unsigned ms) { t += ms * 1000ull; }
};
static FakeApi A;
static std::string mode;
static int probes = 0, bitmaps = 0, removes = 0, releases = 0, closes = 0, claimDisplay = -1, urgentLevel = -1, polls = 0;
static unsigned claimFlags = 0, urgentMs = 0;
static bool refuseEvent = false, refuseSent = false;
static struct chs_bitmap first;
static unsigned char firstPx[800 * 480 * 4];
static unsigned long long sentAt[64];
static chs_t *const kC = (chs_t *)&A;
extern "C" {
chs_t *chs_open(const char *, uint32_t) { return mode == "nosession" ? 0 : kC; }
void chs_close(chs_t *) { closes++; }
int chs_poll(chs_t *, struct chs_event *ev) {
  polls++;
  if (refuseEvent && !refuseSent && bitmaps > 0) {
    memset(ev, 0, sizeof *ev);
    ev->type = CHS_EV_REFUSED, ev->display = CHS_DISPLAY_HUD, ev->area = CHS_AREA_MAP, ev->detail = 7;
    strcpy(ev->app, "bitmap");
    refuseSent = true;
    return 1;
  }
  return 0;
}
static const unsigned long long kT0 = 5000000;  // the virtual clock at chs_open
static bool nosvc() { return mode == "nosvc" || mode == "capsnosvc"; }
int chs_caps(chs_t *, struct chs_caps *out) {
  memset(out, 0, sizeof *out);
  if (nosvc()) return CHS_E_NOSVC;
  if (A.t < kT0 + 1000000) return CHS_E_PENDING;  // the service starting
  strcpy(out->family, "mini-f5x-hud");
  const bool measured = mode != "capsprofile" && A.t >= kT0 + 3000000;
  for (int d = 0; d < CHS_DISPLAYS; d++) {
    out->display[d].installed = 1;
    out->display[d].source = measured ? CHS_SRC_MEASURED : CHS_SRC_PROFILE;
    out->display[d].area[CHS_AREA_MAP].installed = CHS_KIND_BITMAP;
  }
  out->display[CHS_DISPLAY_HUD].area[CHS_AREA_MAP].available = CHS_KIND_BITMAP;
  return CHS_OK;
}
int chs_claim(chs_t *, uint8_t d, uint8_t a, uint8_t kinds, uint32_t flags) {
  claimDisplay = d, claimFlags = flags;
  if (a != CHS_AREA_MAP || kinds != CHS_KIND_BITMAP) return CHS_E_ARG;
  if (nosvc()) return CHS_E_NOSVC;
  return mode == "noclaim" ? CHS_E_UNSUPPORTED : CHS_OK;
}
int chs_release(chs_t *, uint8_t, uint8_t) { releases++; return CHS_OK; }
int chs_urgent(chs_t *, uint8_t, uint8_t, uint8_t level, uint32_t ms) { urgentLevel = level, urgentMs = ms; return CHS_OK; }
int chs_bitmap_probe(chs_t *, uint8_t d, uint8_t a, struct chs_bitmap_info *bi) {
  if (d != CHS_DISPLAY_HUD || a != CHS_AREA_MAP) return CHS_E_ARG;
  probes++;
  if (probes <= 2) return CHS_E_PENDING;
  memset(bi, 0, sizeof *bi);
  bi->supported = 1;
  bi->nominal = { 0, 0, 248, 116 };
  if (mode == "same") { bi->source = CHS_SRC_MEASURED; bi->extended = bi->nominal; return CHS_OK; }
  if (mode == "noext") { bi->source = CHS_SRC_MEASURED; return CHS_OK; }
  if (mode == "profileonly" || A.t < kT0 + 5000000) {  // the profile's first; measured 5 s after the start (the service started)
    bi->source = CHS_SRC_PROFILE;
    bi->extended = { -100, 0, 300, 116 };
    return CHS_OK;
  }
  bi->source = CHS_SRC_MEASURED;
  bi->extended = { -158, 0, 410, 119 };
  bi->extended_covers = 1 << CHS_AREA_GUIDANCE;
  return CHS_OK;
}
int chs_bitmap(chs_t *, uint8_t d, uint8_t a, const struct chs_bitmap *b) {
  if (d != CHS_DISPLAY_HUD || a != CHS_AREA_MAP) return CHS_E_ARG;
  if (!b->pixels) { removes++; return CHS_OK; }
  if (mode == "toobig") return CHS_E_TOO_BIG;
  if (bitmaps < 64) sentAt[bitmaps] = A.t;
  if (!bitmaps++) {
    first = *b;
    memcpy(firstPx, b->pixels, (size_t)b->w * b->h * 4);
  }
  return CHS_OK;
}
int chs_last_limit(chs_t *, struct chs_limit *l) {
  memset(l, 0, sizeof *l);
  l->what = CHS_LIM_WIDTH, l->limit = 248, l->asked = 408;
  return CHS_OK;
}
}
#include "src/cptest.h"
int main(int argc, char **argv) {
  mode = argv[1];
  refuseEvent = mode == "event";
  setvbuf(stdout, 0, _IONBF, 0);
  if (mode.compare(0, 4, "caps") == 0)
    cpt::caps(&A);
  else {
    cpt::Test<FakeApi> t;
    t.api = &A;
    t.full();
  }
  fprintf(stderr, "STAT claimDisplay %d claimFlags %u urgent %d %u bitmaps %d removes %d releases %d closes %d\n", claimDisplay,
          claimFlags, urgentLevel, urgentMs, bitmaps, removes, releases, closes);
  if (bitmaps) {
    fprintf(stderr, "PIC %d %d %u %u %u\n", first.x, first.y, first.w, first.h, first.flags);
    fprintf(stderr, "AT");
    for (int i = 0; i < bitmaps && i < 64; i++) fprintf(stderr, " %llu", (sentAt[i] - sentAt[0]) / 1000);
    fprintf(stderr, "\n");
    if (argc > 2) { FILE *f = fopen(argv[2], "wb"); fwrite(firstPx, 1, (size_t)first.w * first.h * 4, f); fclose(f); }
  }
  return 0;
}
'''


@unittest.skipUnless(HAVE, 'no clusterhud checkout (CLUSTERHUD_SRC)')
class FullHud(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / 'main.cpp'
        src.write_text(MAIN)
        cls.exe = str(Path(cls.tmp.name) / 'full')
        subprocess.run(['c++', '-std=c++14', '-O1', '-w', '-DPIP_HOST', '-I', str(ROOT), '-I', str(ROOT / 'src'),
                        '-I', str(CHS / 'include'), '-o', cls.exe, str(src)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_mode(self, mode):
        pic = Path(self.tmp.name) / f'{mode}.bgra'
        p = subprocess.run([self.exe, mode, str(pic)], capture_output=True, text=True, check=True, timeout=60)
        stat = {}
        for line in p.stderr.splitlines():
            if line.startswith(('STAT', 'PIC', 'AT')):
                stat[line.split()[0]] = line.split()[1:]
        return p.stdout.splitlines(), p.stderr, stat, pic

    def test_extended_picture(self):
        out, log, stat, pic = self.run_mode('ext')
        self.assertEqual(out, ['FULLHUD shown 410 119 -158 0 nominal 248 116', 'FULLHUD done taken 10 refused 0'])
        s = stat['STAT']
        self.assertEqual(s[1], '1')                          # the HUD
        self.assertEqual(s[3], '1')                          # CHS_CLAIM_EXTENDED
        self.assertEqual(s[5:7], ['1', '15000'])             # chs_urgent HIGH, 15 s
        self.assertEqual(s[s.index('removes') + 1], '1')     # the picture removed at the end
        self.assertEqual(s[s.index('releases') + 1], '1')
        # the measured box (not the profile's 300 wide), width a multiple of 4, CHS_BMP_EXTENDED at the extended origin
        self.assertEqual(stat['PIC'], ['-158', '0', '408', '119', '1'])
        self.assertEqual(stat['AT'], [str(2000 * i) for i in range(10)])  # again every 2 s for 20 s
        self.assertNotIn('no extended box', log)
        self.assertIn('(measured)', log)
        w, h = 408, 119
        px = pic.read_bytes()
        self.assertEqual(len(px), w * h * 4)

        def at(x, y):
            b, g, r, a = px[(y * w + x) * 4:(y * w + x) * 4 + 4]
            self.assertEqual(a, 255)
            return (r, g, b)
        white, black, yellow = (255, 255, 255), (0, 0, 0), (255, 255, 0)
        nx0, nx1, ny1 = 158, 158 + 248, 116                   # the nominal box in the picture
        inside = [at(x, y) for y in range(3, ny1 - 3) for x in range(nx0 + 3, nx1 - 3)]
        self.assertNotIn(yellow, inside)                     # no stripes inside the nominal box
        self.assertIn(white, inside)                         # its "1"
        self.assertGreater(inside.count(black), len(inside) // 2)
        for y in range(0, ny1):                              # its 3-pixel white frame (left and right edges)
            for x in (nx0, nx0 + 2, nx1 - 1, nx1 - 3):
                self.assertEqual(at(x, y), white, (x, y))
        for x in range(w):                                   # the extended box's 2-pixel frame
            self.assertEqual(at(x, 0), white)
            self.assertEqual(at(x, h - 1), white)
        for y in range(h):
            self.assertEqual(at(0, y), white)
            self.assertEqual(at(w - 1, y), white)
        outside = [at(x, y) for y in range(2, h - 2) for x in range(2, nx0)]
        self.assertGreater(outside.count(yellow), len(outside) // 5)   # the stripes
        self.assertGreater(outside.count(black), len(outside) // 5)
        below = [at(x, y) for y in range(ny1, h - 2) for x in range(nx0 + 3, nx1 - 3)]
        self.assertIn(yellow, below)                         # the 3 rows below the nominal box are striped too

    def test_profile_box_when_nothing_measured(self):
        out, log, stat, _ = self.run_mode('profileonly')
        self.assertEqual(out, ['FULLHUD shown 300 116 -100 0 nominal 248 116', 'FULLHUD done taken 10 refused 0'])
        self.assertIn("the boxes used are the profile's (no measured answer within 8 s)", log)
        self.assertEqual(stat['PIC'], ['-100', '0', '300', '116', '1'])

    def test_no_service(self):
        out, log, stat, _ = self.run_mode('nosvc')
        self.assertEqual(out, ['FULLHUD none no clusterhud service (-3, not installed or could not start)'])
        s = stat['STAT']
        self.assertEqual(s[s.index('bitmaps') + 1], '0')
        self.assertEqual(s[s.index('closes') + 1], '1')

    def test_caps_measured(self):
        out, log, stat, _ = self.run_mode('caps')
        self.assertEqual(out, ['CAPS family=mini-f5x-hud source=measured waited_ms=3000'])
        s = stat['STAT']
        self.assertEqual(s[1], '-1')                         # claims nothing
        self.assertEqual(s[s.index('bitmaps') + 1], '0')
        self.assertEqual(s[s.index('closes') + 1], '1')

    def test_caps_profile_and_no_service(self):
        out, _, _, _ = self.run_mode('capsprofile')
        self.assertEqual(out, ['CAPS family=mini-f5x-hud source=profile waited_ms=10000'])
        out, _, _, _ = self.run_mode('capsnosvc')
        self.assertEqual(out, ['CAPS family=none source=none waited_ms=10000'])

    def test_extended_is_nominal(self):
        out, log, stat, _ = self.run_mode('same')
        self.assertEqual(out, ['FULLHUD none the extended box is the nominal box 248 x 116'])
        self.assertIn('LOG test: full HUD: no extended box (the extended box is the nominal box 248 x 116)', log)
        s = stat['STAT']
        self.assertEqual(s[3], '1')
        self.assertEqual(s[s.index('bitmaps') + 1], '0')
        self.assertEqual(s[s.index('releases') + 1], '1')
        self.assertEqual(s[s.index('closes') + 1], '1')

    def test_no_extended_box(self):
        out, log, stat, _ = self.run_mode('noext')
        self.assertEqual(out, ['FULLHUD none the extended box is empty'])
        self.assertIn('test: full HUD: no extended box (the extended box is empty)', log)
        self.assertEqual(stat['STAT'][stat['STAT'].index('bitmaps') + 1], '0')

    def test_no_session_no_claim(self):
        out, _, _, _ = self.run_mode('nosession')
        self.assertEqual(out, ['FULLHUD none no clusterhud session (chs_open failed)'])
        out, _, stat, _ = self.run_mode('noclaim')
        self.assertEqual(out, ['FULLHUD none claim refused -4'])
        self.assertEqual(stat['STAT'][stat['STAT'].index('closes') + 1], '1')

    def test_refused_at_once_with_limit(self):
        out, _, stat, _ = self.run_mode('toobig')
        self.assertEqual(out, ['FULLHUD refused -7 limit 1 248 asked 408'])
        s = stat['STAT']
        self.assertEqual(s[s.index('removes') + 1], '1')
        self.assertEqual(s[s.index('releases') + 1], '1')

    def test_refused_by_event(self):
        out, log, stat, _ = self.run_mode('event')
        self.assertEqual(out, ['FULLHUD refused -7 limit 1 248 asked 408'])
        self.assertIn('LOG test: clusterhud refused, detail 7', log)
        self.assertEqual(stat['STAT'][stat['STAT'].index('bitmaps') + 1], '1')


if __name__ == '__main__':
    unittest.main()
