"""src/pipfollow.h, where the map goes on a picture-in-picture cluster (issue #89, a G32 with a HUD): built for the host against the
real clusterhud.h (CLUSTERHUD_SRC, default ../clusterhud). The caps are filled as clusterhud's someip-pip back end fills them (both
displays' map areas installed with video and bitmap, available on the display the car's video sink is on) and as its MOST back end does
(bitmap only, never video). Covers: the map stays while the sink is on its display; it follows the sink when the driver switches the
HUD off (to the cluster) and on (to the HUD); a sink on neither display moves nothing; a MOST car never moves, even when its other
display is available; a MOST HUD area available beside a picture-in-picture sink on the cluster does not keep the map on the HUD."""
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
#include "clusterhud.h"
#include "src/pipfollow.h"
// argv: <cur 0|1> <cluster map: installed available> <HUD map: installed available>, each a kind bit set in decimal
int main(int argc, char **argv) {
  if (argc != 6) return 2;
  struct chs_caps c;
  memset(&c, 0, sizeof c);
  c.display[CHS_DISPLAY_CLUSTER].area[CHS_AREA_MAP].installed = (uint8_t)atoi(argv[2]);
  c.display[CHS_DISPLAY_CLUSTER].area[CHS_AREA_MAP].available = (uint8_t)atoi(argv[3]);
  c.display[CHS_DISPLAY_HUD].area[CHS_AREA_MAP].installed = (uint8_t)atoi(argv[4]);
  c.display[CHS_DISPLAY_HUD].area[CHS_AREA_MAP].available = (uint8_t)atoi(argv[5]);
  printf("%d %d\n", pipf::isPip(c) ? 1 : 0, (int)pipf::target(c, (unsigned char)atoi(argv[1])));
  return 0;
}
'''

KINDS = r'''
#include <cstdio>
#include "clusterhud.h"
int main() { printf("%d %d %d %d\n", CHS_KIND_BITMAP, CHS_KIND_VIDEO, CHS_DISPLAY_CLUSTER, CHS_DISPLAY_HUD); return 0; }
'''


@unittest.skipUnless(HAVE, 'no clusterhud checkout (CLUSTERHUD_SRC)')
class PipFollow(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        exes = {}
        for name, text in (('follow', MAIN), ('kinds', KINDS)):
            src = d / f'{name}.cpp'
            src.write_text(text)
            exes[name] = str(d / name)
            subprocess.run(['c++', '-std=c++14', '-O1', '-Wall', '-Werror', '-I', str(ROOT), '-I', str(ROOT / 'src'),
                            '-I', str(CHS / 'include'), '-o', exes[name], str(src)], check=True)
        cls.exe = exes['follow']
        b, v, cls.CLUSTER, cls.HUD = (int(x) for x in subprocess.run([exes['kinds']], capture_output=True, text=True,
                                                                      check=True).stdout.split())
        cls.PIP = b | v   # what someip-pip reports installed (and available where the sink is)
        cls.MOST = b      # what the MOST back end reports: no video

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def target(self, cur, cl_inst, cl_av, hud_inst, hud_av):
        out = subprocess.run([self.exe, str(cur), str(cl_inst), str(cl_av), str(hud_inst), str(hud_av)], capture_output=True,
                             text=True, check=True).stdout.split()
        return int(out[0]), int(out[1])

    def test_stays_where_the_sink_is(self):
        P = self.PIP
        self.assertEqual(self.target(self.HUD, P, 0, P, P), (1, self.HUD))
        self.assertEqual(self.target(self.CLUSTER, P, P, P, 0), (1, self.CLUSTER))

    def test_hud_switched_off_map_goes_to_the_cluster(self):
        # the G32 log: "pip: sink on cluster, 620x313", then "hud.map now nobody's" with the player on the HUD
        P = self.PIP
        self.assertEqual(self.target(self.HUD, P, P, P, 0), (1, self.CLUSTER))

    def test_hud_switched_on_map_goes_to_the_hud(self):
        # the G32 log: the menu on "cluster", the sink on the HUD the whole session: nothing was shown
        P = self.PIP
        self.assertEqual(self.target(self.CLUSTER, P, 0, P, P), (1, self.HUD))

    def test_sink_on_neither_display_moves_nothing(self):
        P = self.PIP
        self.assertEqual(self.target(self.HUD, P, 0, P, 0), (1, self.HUD))
        self.assertEqual(self.target(self.CLUSTER, P, 0, P, 0), (1, self.CLUSTER))

    def test_most_car_never_moves(self):
        M = self.MOST
        self.assertEqual(self.target(self.HUD, M, M, M, 0), (0, self.HUD))
        self.assertEqual(self.target(self.CLUSTER, M, 0, M, M), (0, self.CLUSTER))

    def test_most_hud_bitmap_does_not_hold_the_map_on_the_hud(self):
        # a MOST HUD area merged in as bitmap-available, the picture-in-picture sink on the cluster: video decides
        P, M = self.PIP, self.MOST
        self.assertEqual(self.target(self.HUD, P, P, P, M), (1, self.CLUSTER))

    def test_display_out_of_range_kept(self):
        P = self.PIP
        self.assertEqual(self.target(7, P, P, P, 0), (1, 7))


if __name__ == '__main__':
    unittest.main()
