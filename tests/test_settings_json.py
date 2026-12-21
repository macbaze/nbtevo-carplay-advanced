"""plugin/settings.json (tools/menu_json.py settings): the menu's settings an installer app may change by writing their file.
It must be what the generator makes from the menu and cpm.cpp now, and every file and value in it must be one the plugin writes."""
import json
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import menu_json  # noqa: E402

FILE = ROOT / 'plugin' / 'settings.json'


class SettingsJson(unittest.TestCase):
    def setUp(self):
        self.s = json.loads(FILE.read_text())
        self.cpp = (ROOT / 'src' / 'cpm.cpp').read_text()

    def test_up_to_date(self):
        self.assertEqual(self.s, menu_json.settings(), 'plugin/settings.json is old: python3 tools/menu_json.py settings')

    def test_files_are_the_plugins(self):
        rows = [r for p in self.s['pages'] for r in p['rows']]
        self.assertTrue(rows)
        for r in rows:
            f = r['file']
            self.assertRegex(f, r'^(carplaymenu|clusterhud/prefs)/[a-z0-9_]+$')
            name = f.split('/')[-1]
            self.assertIn(name, self.cpp, f'{f} is not a file cpm.cpp knows')
            if r['type'] == 'choice':
                vals = [o['value'] for o in r['options']]
                self.assertEqual(len(vals), len(set(vals)))
                self.assertIn(r['default'], vals)
                self.assertTrue(r['none'] is None or r['none'] in vals)

    def test_no_shared_or_derived_files(self):
        files = [r['file'] for p in self.s['pages'] for r in p['rows']]
        self.assertEqual(len(files), len(set(files)), 'a file twice: its rows depend on each other')
        for bad in ('carplaymenu/hud_video', 'carplaymenu/alt_screen', 'carplaymenu/hud_map_mode', 'carplaymenu/cc_filter_on'):
            self.assertNotIn(bad, files)

    def test_ids_are_menu_rows(self):
        xml = (ROOT / 'plugin' / 'CarPlayMenu.xml').read_text()
        ids = set(int(i) for i in re.findall(r'\bid="(\d+)"', xml))
        for p in self.s['pages']:
            for r in p['rows']:
                for i in [r.get('id')] + [o['id'] for o in r.get('options', [])]:
                    if i is not None:
                        self.assertIn(i, ids)


if __name__ == '__main__':
    unittest.main()
