"""plugin/menu_rules.json (the installer app's rules for the menu rows a car cannot use) and menu_hide (the list of rows the app
writes, which cpm.cpp's rowsForCar hides and rowsShow never shows again). The rules: every row is a component of the menu, every fact
used is declared, no rule hides a row some car needs to switch something off, and no outcome leaves a page with a separator first,
last or twice in a row. menu_hide: the block of cpm.cpp is compiled on the host and fed files."""
import itertools
import json
import re
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = (ROOT / 'src' / 'cpm.cpp').read_text()
RULES = json.loads((ROOT / 'plugin' / 'menu_rules.json').read_text())


def pages():
    t = (ROOT / 'plugin' / 'CarPlayMenu.xml').read_text()
    app = ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
    return {int(s.get('id')): [(c.tag, int(c.get('id'))) for c in s.find('components')] for s in app.find('hmiStates')}


def table(name):
    return [int(x) for x in re.search(r'%s\[\] = \{([^}]*)\}' % name, CPP).group(1).split(',')]


def facts_in(cond):
    if isinstance(cond, str):
        return {cond}
    (op, items), = cond.items()
    return set().union(*(facts_in(c) for c in items))


def holds(cond, facts):
    """As the app decides: a fact it could not find out counts as true (missing from facts = True)."""
    if isinstance(cond, str):
        return facts.get(cond, True)
    (op, items), = cond.items()
    return (any if op == 'any' else all)(holds(c, facts) for c in items)


def hidden_by(facts):
    return {r for rule in RULES['rules'] if not holds(rule['show_if'], facts) for r in rule['rows']}


class Rules(unittest.TestCase):
    def setUp(self):
        self.p = pages()
        self.components = {i for rows in self.p.values() for t, i in rows}

    def test_format(self):
        self.assertEqual(RULES['format'], 1)
        self.assertEqual(set(RULES), {'format', 'facts', 'rules'})
        for rule in RULES['rules']:
            self.assertEqual(set(rule), {'rows', 'show_if', 'why'}, rule)
            self.assertTrue(rule['rows'] and rule['why'], rule)
            for c in [rule['show_if']]:
                if not isinstance(c, str):
                    self.assertEqual(len(c), 1, rule)
                    self.assertIn(next(iter(c)), ('any', 'all'), rule)

    def test_every_row_is_a_component_and_every_fact_declared(self):
        for rule in RULES['rules']:
            for r in rule['rows']:
                self.assertIn(r, self.components, rule['why'])
            for f in facts_in(rule['show_if']):
                self.assertIn(f, RULES['facts'], rule['why'])

    def test_fits_menu_hide(self):
        every = [r for rule in RULES['rules'] for r in rule['rows']]
        self.assertEqual(len(every), len(set(every)), 'a row in two rules')
        self.assertLessEqual(len(every), int(re.search(r'kHideCap = (\d+);', CPP).group(1)))

    def test_rows_left_alone(self):
        every = {r for rule in RULES['rules'] for r in rule['rows']}
        # the rows the plugin hides by itself (HMI build, install kind) and the separators it handles
        for name in ('kRowsFs', 'kRowsPatch', 'kRowsPad', 'kRowsCtl', 'kRowsSetSep'):
            self.assertFalse(every & set(table(name)), name)
        # rows some car needs to switch something off: the display modes' Off (2.0), HUD debug log, the clusterhud log, Check Control
        # filter, the restarts, and the pages that lead to them (a display page goes only where nothing of CarPlay can show there)
        for keep in (800, 816, 111, 248, 607, 146, 25, 249):
            self.assertNotIn(keep, every)

    def test_every_outcome_leaves_clean_pages(self):
        names = sorted(RULES['facts'])
        for values in itertools.product((False, True), repeat=len(names)):
            facts = dict(zip(names, values))
            hide = hidden_by(facts)
            for ctl in (False, True):  # "iDrive controller >" hidden by the plugin or not
                hidden = set(hide)
                if not ctl:
                    hidden |= set(table('kRowsCtl'))
                if set(table('kRowsDisp')) <= hidden:  # rowsForCar: both display pages hidden (2.0)
                    hidden |= set(table('kRowsSetSep'))
                for sid, rows in self.p.items():
                    v = [t for t, i in rows if i not in hidden and t in ('checkbox', 'radiobutton', 'button', 'separator')]
                    if not v:
                        continue
                    self.assertNotEqual(v[0], 'separator', (sid, facts, ctl))
                    self.assertNotEqual(v[-1], 'separator', (sid, facts, ctl))
                    self.assertFalse(any(a == b == 'separator' for a, b in zip(v, v[1:])), (sid, facts, ctl))

    def test_unknown_facts_hide_nothing(self):
        self.assertEqual(hidden_by({}), set())

    def test_tooling_still_passes(self):
        p = subprocess.run([sys.executable, str(ROOT / '.claude/skills/hmi-menu/check_menu.py')], capture_output=True, text=True)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        with tempfile.TemporaryDirectory() as d:
            p = subprocess.run([sys.executable, str(ROOT / 'tools/menu_json.py'), 'to-json', '-o', str(Path(d) / 'menu.json')],
                               capture_output=True, text=True, cwd=ROOT)
            self.assertEqual(p.returncode, 0, p.stdout + p.stderr)


MAIN = r'''
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
typedef unsigned u32;
namespace bmw { struct Parcel { bool b; }; struct ParcelBox { bool b; }; }
void bmwParcelBool(bmw::ParcelBox *v, bool on) { v->b = on; }
void bmwParcelFree(bmw::ParcelBox *) {}
struct App { void setProperty(unsigned id, unsigned prop, const bmw::Parcel &p) { printf("set %u %u %d\n", id, prop, (int)p.b); } };
App g_obj, *g_app = &g_obj;
static const char *kCfgDir;
NUMS
SHOW
HIDE
int main(int argc, char **argv) {
  kCfgDir = argv[1];
  printf("read %d\n", hideRead());
  for (int j = 0; j < g_hideN; j++)
    printf("id %u\n", g_hide[j]);
  const unsigned ask[] = { 566, 157 };
  rowsShow(ask, 2, true);
  return 0;
}
'''


class MenuHide(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        nums = CPP[CPP.index('// The numbers of a file into v'):CPP.index('void numsWrite(')]
        show = CPP[CPP.index('const int kHideCap'):CPP.index('// The rows this car cannot use')]
        hide = CPP[CPP.index('// menu_hide into g_hide'):CPP.index('void rowsForCar() {')]
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'm.cpp').write_text(MAIN.replace('NUMS', nums).replace('SHOW', show).replace('HIDE', hide))
        cls.exe = str(d / 'm')
        subprocess.run(['c++', '-std=c++11', '-Wall', '-o', cls.exe, str(d / 'm.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_with(self, text):
        with tempfile.TemporaryDirectory() as d:
            if text is not None:
                (Path(d) / 'menu_hide').write_text(text)
            out = subprocess.run([self.exe, d], capture_output=True, text=True, check=True).stdout.splitlines()
        n = int(out[0].split()[1])
        ids = [int(l.split()[1]) for l in out if l.startswith('id ')]
        shown = {int(l.split()[1]): l.split()[3] == '1' for l in out if l.startswith('set ')}
        return n, ids, shown

    def test_no_file(self):
        self.assertEqual(self.run_with(None), (-1, [], {566: True, 157: True}))

    def test_ids_and_rows_kept_hidden(self):
        n, ids, shown = self.run_with('157 265\n743\r\n\t566\n')
        self.assertEqual((n, ids), (4, [157, 265, 743, 566]))
        self.assertEqual(shown, {566: False, 157: False})  # rowsShow(..., true) leaves them hidden

    def test_empty_file(self):
        self.assertEqual(self.run_with(''), (0, [], {566: True, 157: True}))

    def test_anything_else_ends_the_list(self):
        self.assertEqual(self.run_with('12 13 x 14\n')[:2], (2, [12, 13]))
        self.assertEqual(self.run_with('12 0 -5 13')[:2], (2, [12, 13]))  # zero and negatives are not rows (and are not counted)

    def test_at_most_128(self):  # 2.0: 64 up to then; the two display pages hold a mode's rows twice
        n, ids, _ = self.run_with('\n'.join(str(i) for i in range(1, 201)))
        self.assertEqual((n, ids), (128, list(range(1, 129))))

    def test_a_long_file_never_reads_a_number_in_part(self):
        n, ids, _ = self.run_with(' ' * 1276 + '7776 9\n')  # the buffer ends inside 7776
        self.assertEqual((n, ids), (0, []))

    def test_rows_for_car_reads_it_first_and_logs(self):
        body = CPP[CPP.index('void rowsForCar() {'):]
        body = body[:body.index('\n}\n')]
        self.assertLess(body.index('hideRead()'), body.index('rowsShow('))
        self.assertIn('rowsShow(g_hide, (u32)g_hideN, false)', body)
        self.assertIn('"CarPlayMenu: menu_hide: %d rows hidden for this car"', body)


if __name__ == '__main__':
    unittest.main()
