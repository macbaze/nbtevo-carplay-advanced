"""The Entry Evo settings menu is generated from the NBT Evo one (tools/menu_entrynav2.py): the files under src/entrynav2/menu/
are what the generator writes now; the description is consistent (every action, model and target of a row is there, no id
twice); the texts are ASCII and fit one row; the switches write the files the NBT Evo menu writes (plugin/settings.json); and
the file logic of src/entrynav2/cpmentry.cpp, compiled on the host against a temporary folder, does what a tick and a pick
should do."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MENU = ROOT / 'src' / 'entrynav2' / 'menu'
MAX_TEXT = 44


def description():
    app = ET.parse(MENU / 'CarPlayMenu.xml').getroot().find('pluginApp')
    actions = {a.get('id'): a for a in app.find('actions')}
    models = {m.get('id'): m for m in app.find('models')}
    states = {s.get('id'): s for s in app.find('hmiStates')}
    rows = [(s.get('id'), c) for s in app.find('hmiStates') for c in s.findall('components/*') if c.tag != 'image']
    return app, actions, models, states, rows


def c_table(name):
    """the rows of a C initializer of rows_gen.h: {.., .., ..} -> the fields, strings unquoted"""
    text = (MENU / 'rows_gen.h').read_text()
    m = re.search(r'\b%s\[[^\]]*\] = \{(.*?)\n\};' % re.escape(name), text, re.S)
    if not m:
        raise AssertionError('no table %s in rows_gen.h' % name)
    out = []
    for row in re.findall(r'\{([^{}]*)\},', m.group(1)):
        fields = [f.strip() for f in row.split(',')]
        out.append([f[1:-1] if f.startswith('"') else f for f in fields])
    return out


def c_list(name):
    text = (MENU / 'rows_gen.h').read_text()
    m = re.search(r'\b%s\[[^\]]*\] = \{(.*?)\};' % re.escape(name), text, re.S)
    if not m:
        raise AssertionError('no list %s in rows_gen.h' % name)
    return [f.strip()[1:-1] if f.strip().startswith('"') else f.strip() for f in m.group(1).split(',')]


class GeneratedMenu(unittest.TestCase):
    def test_generated_files_are_current(self):
        r = subprocess.run([sys.executable, str(ROOT / 'tools' / 'menu_entrynav2.py'), '--check'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_description_is_consistent(self):
        app, actions, models, states, rows = description()
        ids = [e.get('id') for e in app.iter() if e.get('id') is not None and e.tag != 'property']
        self.assertEqual(len(ids), len(set(ids)), 'an id twice')
        text_models = {k for k, m in models.items() if m.tag == 'textIdModel'}
        bool_models = {k for k, m in models.items() if m.tag == 'raBoolModel'}
        used_actions = set()
        for sid, c in rows:
            if c.tag == 'separator':  # a line between the rows
                continue
            if c.tag == 'label':  # a line of its own: its text model
                self.assertIn(c.get('model'), text_models, sid)
                continue
            a = actions.get(c.get('action'))
            self.assertIsNotNone(a, '%s %s: its action is not in <actions>' % (c.tag, c.get('id')))
            used_actions.add(c.get('action'))
            self.assertIn(c.get('textModel'), text_models, '%s %s: its text model' % (c.tag, c.get('id')))
            if c.tag in ('checkbox', 'radiobutton'):
                self.assertEqual(a.tag, 'raAction', c.tag)
                self.assertIn(c.get('model'), bool_models, '%s %s: its bool model' % (c.tag, c.get('id')))
            else:
                self.assertEqual(c.tag, 'button')
                self.assertEqual(c.get('model'), c.get('textModel'), 'a button: one model for its text')
                self.assertEqual(models[c.get('imageModel')].get('imageId'), '55001', 'a button carries the app\'s icon')
                if a.tag == 'hmiAction':
                    self.assertIn(a.get('target'), states, 'a button opens a page that is not there')
                    page = states[a.get('target')]
                    self.assertEqual(page.get('parentId'), sid, 'the page opened is a child of the page the button is on')
            if c.get('text') is not None:
                self.assertEqual(c.get('text'), json.loads((MENU / 'texts.json').read_text())[models[c.get('textModel')].get('textId')])
        for aid, a in actions.items():  # every action is one row's (the entry's excepted)
            if a.tag == 'raAction' and aid != '2':
                self.assertIn(aid, used_actions, 'action %s belongs to no row' % aid)
            if a.tag == 'hmiAction':
                self.assertEqual([x.get('action') for x in app.iter('button')].count(aid), 1, 'hmiAction %s' % aid)
        for sid in dict.fromkeys(sid for sid, _ in rows):  # every page with rows is a wide one (its list follows the screen)
            self.assertEqual(states[sid].get('widgetName'), 'LT_State_Wide', sid)
        page_states = list(dict.fromkeys(sid for sid, _ in rows))  # the pages with rows, in the file's order
        rhmi = (MENU / 'rhmi_ids.hpp').read_text()
        self.assertEqual(re.search(r'#define CP_PAGE_STATES \{([^}]*)\}', rhmi).group(1), ', '.join(page_states))
        commands = dict(re.findall(r'#define (CP_CMD_\w+) (\d+)', rhmi))
        self.assertEqual(sorted(commands), ['CP_CMD_RESTART', 'CP_CMD_TEST'])
        for name, aid in commands.items():
            self.assertEqual(actions[aid].tag, 'raAction', name)
        # the tables the plugin works by are the description's rows
        switches = c_table('kSwitches')
        boxes = [(c.get('action'), c.get('model')) for _, c in rows if c.tag == 'checkbox']
        self.assertEqual([(s[2], s[3]) for s in switches], boxes)
        picks = [(c.get('action'), c.get('model')) for _, c in rows if c.tag == 'radiobutton']
        self.assertEqual(list(zip(c_list('kPickActions'), c_list('kPickModels'))), picks)
        at = 0  # the groups one after another, the radio buttons in the order of the pages
        for ch in c_table('kChoices'):
            self.assertEqual(int(ch[1]), at)
            at += int(ch[2])
        self.assertEqual(at, len(picks))
        stubs = re.search(r'#define CP_SWITCH_STUBS (.*)', (MENU / 'rows_gen.h').read_text()).group(1)
        self.assertEqual(len(stubs.split(',')), len(switches))
        # one handler a radio button: &onPick<group, button> (the numbers are the build's, the count is what matters here)
        self.assertEqual(len(re.findall(r'onPick<\d+,\d+>', (MENU / 'rows_gen.h').read_text())), len(picks))

    def test_texts_fit_a_row_and_are_ascii(self):
        _, _, models, _, _ = description()
        texts = json.loads((MENU / 'texts.json').read_text())
        for tid, s in texts.items():
            self.assertTrue(s.isascii(), tid)
            self.assertLessEqual(len(s), MAX_TEXT, '%s: %r' % (tid, s))
            self.assertNotIn('\n', s)
        for m in models.values():
            if m.tag == 'textIdModel':
                self.assertIn(m.get('textId'), texts, 'text model %s: text %s is in no database' % (m.get('id'), m.get('textId')))

    def test_databases_are_what_make_db_writes(self):
        with tempfile.TemporaryDirectory() as d:
            r = subprocess.run([sys.executable, str(MENU / 'make_db.py'), d, str(ROOT / 'src' / 'menu_icon.png')],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            for name in ('CarPlayMenu_ALL_Texts.zip', 'CarPlayMenu_ALL_Images.zip'):
                self.assertEqual((Path(d) / name).read_bytes(), (ROOT / 'plugin' / 'entrynav2' / name).read_bytes(),
                                 '%s in plugin/entrynav2 is not what make_db.py writes' % name)
            texts = json.loads((MENU / 'texts.json').read_text())
            body = zipfile.ZipFile(Path(d) / 'CarPlayMenu_ALL_Texts.zip').read('en-UK.txt').decode('ascii')
            lines = dict(l.split('=', 1) for l in body.split('\n') if '=' in l)
            self.assertEqual(lines.pop('100000'), 'English (UK)')
            self.assertEqual(lines, texts)

    def test_switches_write_what_the_nbt_evo_menu_writes(self):
        """a checkbox taken from the NBT Evo menu: the same file (the hook's cfg folder for its carplaymenu one), the same
        content when on (the NBT Evo menu's "All calls on MOST High" and "6WB HUD: base + layer" hold 0: they turn a service
        default off)"""
        settings = {s['id']: s for p in json.loads((ROOT / 'plugin' / 'settings.json').read_text())['pages'] for s in p['rows']
                    if s.get('id') is not None}
        places = {'carplaymenu': 'cfg', 'clusterhud': 'chs'}
        switches = {s[5]: s for s in c_table('kSwitches')}
        for row in (MENU / 'entrynav2_menu.json').read_text().split('"switch_nbt": ')[1:]:
            rid = int(re.match(r'(\d+)', row).group(1))
            s = settings[rid]
            self.assertEqual(s['type'], 'switch')
            area, name = s['file'].split('/', 1)
            want = {'cfg': 'CP_HOME "/cfg/', 'chs': 'CHS_HOME "/'}[places[area]] + name + '"'
            got = switches[s.get('switch') or name]  # the NBT Evo menu's own name of the switch, else the file's
            self.assertEqual(got[0], want, 'NBT Evo row %d' % rid)
            self.assertEqual(got[1], s['on'], 'NBT Evo row %d: what the file holds when on' % rid)


HARNESS_HEAD = r'''
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include "rows_gen.h"
std::string g_log;
void logName(const char *name, long a) { g_log += std::string(name) + "=" + std::to_string(a) + "\n"; }
'''
HARNESS_MAIN = r'''
int main() {
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string cmd, path, text;
    long i = 0, k = 0;
    char w[64];
    in >> cmd;
    if (cmd == "set") { in >> i >> k; std::cout << (switchSet((unsigned)i, k != 0) ? "ok" : "fail") << "\n"; }
    else if (cmd == "on") { in >> i; std::cout << (switchOn((unsigned)i) ? 1 : 0) << "\n"; }
    else if (cmd == "cur") { in >> i; std::cout << choiceCurrent((unsigned)i) << "\n"; }
    else if (cmd == "pick") { in >> i >> k; std::cout << (choiceSet((unsigned)i, (unsigned)k) ? "ok" : "fail") << "\n"; }
    else if (cmd == "word") { in >> path; fileWord(path.c_str(), w, sizeof w); std::cout << w << "\n"; }
    else if (cmd == "touch") { in >> path >> text; int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (fd >= 0) { if (write(fd, text.c_str(), text.size()) < 0) return 2; close(fd); } std::cout << (fd >= 0 ? "ok" : "fail") << "\n"; }
    else if (cmd == "rm") { in >> path; std::cout << (unlink(path.c_str()) == 0 ? "ok" : "fail") << "\n"; }
    else if (cmd == "names") { for (unsigned x = 0; x < CP_SWITCH_N; x++) std::cout << "s " << kSwitches[x].name << "\n";
      for (unsigned x = 0; x < CP_CHOICE_N; x++) std::cout << "c " << kChoices[x].name << "\n"; }
    else if (cmd != "") { return 3; }
  }
  return 0;
}
'''


@unittest.skipIf(os.name != 'posix' or not shutil.which('c++'), 'the file logic is compiled with the host\'s c++ (POSIX)')
class FileLogicOnTheHost(unittest.TestCase):
    """src/entrynav2/cpmentry.cpp's block "the file logic of the rows", compiled against a temporary folder with the two
    folders of the unit's paths, driven line by line"""

    @classmethod
    def setUpClass(cls):
        src = (ROOT / 'src' / 'entrynav2' / 'cpmentry.cpp').read_text()
        a = src.index('// ---- the file logic of the rows')
        b = src.index('// ---- end of the file logic of the rows')
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        cls.home, cls.chs = d / 'cp', d / 'chs'
        (cls.home / 'cfg').mkdir(parents=True)
        (cls.chs / 'prefs').mkdir(parents=True)
        (cls.chs / 'state').mkdir(parents=True)
        cpp = d / 'harness.cpp'
        cpp.write_text(HARNESS_HEAD.replace('#include "rows_gen.h"', '#define CP_HOME "%s"\n#define CHS_HOME "%s"\n#include "rows_gen.h"'
                                            % (cls.home.as_posix(), cls.chs.as_posix())) + src[a:b] + HARNESS_MAIN)
        cls.exe = str(d / 'harness')
        r = subprocess.run(['c++', '-std=c++11', '-Wall', '-Wextra', '-Wno-unused-function', '-I', str(MENU), '-o', cls.exe, str(cpp)],
                           capture_output=True, text=True)
        if r.returncode:
            raise AssertionError('the harness does not compile:\n' + r.stderr)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_h(self, *lines):
        r = subprocess.run([self.exe], input='\n'.join(lines) + '\n', capture_output=True, text=True)
        if r.returncode:
            raise AssertionError('the harness ended with %d: %s' % (r.returncode, r.stderr))
        return r.stdout.split('\n')[:-1]

    def test_switches_and_buttons(self):
        H, C = self.home.as_posix(), self.chs.as_posix()
        names = self.run_h('names')
        sw = [l[2:] for l in names if l.startswith('s ')]
        ch = [l[2:] for l in names if l.startswith('c ')]
        self.assertEqual((len(sw), len(ch)), (8, 4))
        files = {  # the file of every switch and group, as the tables have them
            'directions': H + '/disabled', 'gps': H + '/cfg/gps', 'hud_fill': H + '/cfg/hud_fill', 'hud_blink': H + '/cfg/hud_blink',
            'prefs/most_mix': C + '/prefs/most_mix', 'prefs/log': C + '/prefs/log', 'prefs/bmp_noclear': C + '/prefs/bmp_noclear',
            'prefs/bmp_swap': C + '/prefs/bmp_swap', 'Effect colour': H + '/cfg/hud_colour', 'family': C + '/prefs/family',
            'MOST type': C + '/prefs/most_tx', 'Wait time': C + '/prefs/call_wait'}
        on = {'directions': 0, 'prefs/log': 2, 'prefs/most_mix': 0, 'prefs/bmp_swap': 0}  # what the file holds when the box is on (1 elsewhere)
        # every switch starts off, except the inverted one (on while its file is absent)
        n = len(sw)
        self.assertEqual(self.run_h(*['on %d' % i for i in range(n)]), ['1'] + ['0'] * (n - 1))
        for i, name in enumerate(sw):
            f = files[name]
            if name == 'directions':  # the hook's off switch: on = no file; off = the file is there
                self.assertEqual(self.run_h('set %d 0' % i, 'on %d' % i, 'word ' + f, 'set %d 1' % i, 'on %d' % i, 'word ' + f),
                                 ['ok', '0', '1', 'ok', '1', ''], name)
            else:
                self.assertEqual(self.run_h('set %d 1' % i, 'on %d' % i, 'word ' + f, 'set %d 0' % i, 'on %d' % i, 'word ' + f),
                                 ['ok', '1', str(on.get(name, 1)), 'ok', '0', ''], name + ': the file when on, gone when off')
        # a file that is there (written with more in it: the fill's range and colour) is kept when the box is on again
        fill = sw.index('hud_fill')
        self.assertEqual(self.run_h('touch ' + H + '/cfg/hud_fill 300 5', 'on %d' % fill, 'set %d 1' % fill,
                                    'word ' + H + '/cfg/hud_fill', 'set %d 0' % fill, 'word ' + H + '/cfg/hud_fill'),
                         ['ok', '1', 'ok', '300', 'ok', ''])
        # the groups: no file = the first button (the one without a value, as Automatic); a pick writes the value
        colour, family, mosttx, wait = (ch.index(n) for n in ('Effect colour', 'family', 'MOST type', 'Wait time'))
        self.assertEqual(self.run_h('cur %d' % colour, 'pick %d 1' % colour, 'cur %d' % colour, 'word ' + files['Effect colour'],
                                    'pick %d 0' % colour, 'word ' + files['Effect colour']),
                         ['0', 'ok', '1', '3', 'ok', '5'], 'the NBT Evo menu writes 5 for Automatic, 3 grey, 9 black')
        self.assertEqual(self.run_h('cur %d' % mosttx, 'pick %d 3' % mosttx, 'word ' + files['MOST type'], 'pick %d 0' % mosttx,
                                    'word ' + files['MOST type'], 'cur %d' % mosttx), ['0', 'ok', '4', 'ok', '', '0'])
        self.assertEqual(self.run_h('pick %d 4' % wait, 'word ' + files['Wait time'], 'pick %d 0' % wait, 'word ' + files['Wait time']),
                         ['ok', '75', 'ok', ''])
        self.assertEqual(self.run_h('pick %d 1' % colour, 'pick %d 2' % colour, 'cur %d' % colour), ['ok', 'ok', '2'])
        # a value that is no button's (written by hand): no button is on
        self.assertEqual(self.run_h('touch ' + files['MOST type'] + ' zzz', 'cur %d' % mosttx, 'rm ' + files['MOST type']), ['ok', '-1', 'ok'])
        # the family: with every pick the state file of the measured family goes, else Automatic would keep it
        state = C + '/state/most_family'
        self.assertEqual(self.run_h('touch ' + state + ' bmw-6wb', 'pick %d 2' % family, 'word ' + files['family'], 'word ' + state,
                                    'touch ' + state + ' mini-digital', 'pick %d 0' % family, 'word ' + files['family'], 'word ' + state),
                         ['ok', 'ok', 'mini-digital', '', 'ok', 'ok', '', ''])


if __name__ == '__main__':
    unittest.main()
