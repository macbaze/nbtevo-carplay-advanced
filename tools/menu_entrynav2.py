#!/usr/bin/env python3
"""The Entry Evo settings menu, generated from the NBT Evo one.

    python3 tools/menu_entrynav2.py             writes the generated files under src/entrynav2/menu/
    python3 tools/menu_entrynav2.py --check     exit 1 when a generated file is not what would be written now

The NBT Evo menu is the one source of the labels: plugin/CarPlayMenu.xml and src/texts.py, read with tools/menu_json.py, and
plugin/settings.json for the file a switch writes (menu_json.py's `settings` command makes it of the menu and cpm.cpp).
src/entrynav2/menu/entrynav2_menu.json says what the Entry Evo menu takes from it: which NBT Evo rows, in which pages, in
which order - and the rows of its own (the car's position to the phone, the test, the family the clusterhud service takes
for the car's terminals). A row that names NBT Evo rows takes their English labels and their switch files, nothing else:
how a row looks and what it does on Entry Evo is this file's business (the RHMI description the HMI of the Entry Evo reads,
and src/entrynav2/cpmentry.cpp).

Generated (do not edit them: edit entrynav2_menu.json or the NBT Evo menu and run this again):
    CarPlayMenu.xml    the RHMI description: the page and its sub-pages, checkboxes, radio buttons, buttons
    texts.json         id -> text, English in ASCII (the HMI of the Entry Evo is given ASCII only: make_db.py)
    rhmi_ids.hpp       the ids cpmentry.cpp needs: the page, the events, the commands, the pages with rows
    rows_gen.h         the tables cpmentry.cpp works by: every switch (its file, what it holds when on), every group of radio
                       buttons (its file, the value of every button), as C

The Entry Evo HMI: a row is cut at the list's edge, never wrapped, so a text must fit one row (MAX_TEXT); radio buttons are
raAction + raBoolModel as on NBT Evo (the plugin un-checks the others); a page is opened by a button whose action is an
hmiAction to the page's state, the page a child of the main one (parentId), as the Android Auto app's is on this HU.
"""
import argparse
import importlib.util
import json
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MENU = ROOT / 'src' / 'entrynav2' / 'menu'
SELECT = MENU / 'entrynav2_menu.json'
OUT = {'CarPlayMenu.xml': MENU / 'CarPlayMenu.xml', 'texts.json': MENU / 'texts.json',
       'rhmi_ids.hpp': MENU / 'rhmi_ids.hpp', 'rows_gen.h': MENU / 'rows_gen.h'}
MAX_TEXT = 44  # characters: one row of the wide list

# the fixed ids of the description (the parts that were on the unit first): the entry button and its models, the preview
STATE_MENU, STATE_PREVIEW = 10, 11
ACT_ENTRY, MODEL_TITLE, MODEL_ICON, MODEL_PREVIEW_IMAGE, MODEL_PREVIEW, MODEL_PREVIEW_TITLE = 2, 3, 4, 12, 13, 30
MODEL_OPEN_MENU, EV_OPEN_MENU = 40, 51  # the entry row opens the page through this event
COMPONENT_ENTRY, COMPONENT_PREVIEW = 1, 70
IMAGE_PREVIEW, IMAGE_PREVIEW_ID, ICON_ID = 70, 55002, 55001
TEXT_PREVIEW_TITLE = 2001  # " ": the preview's (empty) title
HANDLER_FOCUS = 1  # as bmw::PluginApp::addHandler(state, kind, ...) takes it

# where a switch file lives, as entrynav2_menu.json names it: the hook's own folder (RGCINEMO_HOME of the drop-in), its cfg
# folder (RGHOOK_CFG: the hook's switches), the clusterhud service's folder (its prefs and state)
PLACES = {'home': ('CP_HOME', ''), 'cfg': ('CP_HOME', '/cfg'), 'chs': ('CHS_HOME', '')}
# the same as plugin/settings.json names them on NBT Evo: the menu's own folder is the hook's cfg folder here
NBT_PLACES = {'carplaymenu': 'cfg', 'clusterhud': 'chs'}
# what NBT Evo writes for "Automatic" / "Wait for answer": no file
NBT_NO_FILE = ('auto', 'ack')


def die(msg):
    raise SystemExit('menu_entrynav2.py: ' + msg)


def c_str(s):
    return '0' if s is None else json.dumps(s)  # a C string literal


def sym(name):
    return ''.join(ch if ch.isalnum() else '_' for ch in str(name)).upper()


def load_menu_json():
    spec = importlib.util.spec_from_file_location('menu_json', ROOT / 'tools' / 'menu_json.py')
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.to_json()


class Generator:
    def __init__(self, sel):
        self.sel = sel
        self.nbt = load_menu_json()
        self.pages = {p['id']: p for p in self.nbt['pages']}
        self.rows = {r['id']: r for p in self.nbt['pages'] for r in p['rows'] if 'id' in r}
        self.settings = [s for p in json.loads((ROOT / 'plugin' / 'settings.json').read_text())['pages'] for s in p['rows']]
        self.texts = {}
        self.next_id = iter(range(100, 10000))
        self.actions, self.models = [], []  # the <raAction> / <hmiAction> and the models of the description
        self.switches, self.choices, self.picks, self.commands, self.page_states = [], [], [], [], []
        self.states = []  # {id, parent, title, components}
        for page in sel['pages'].values():
            page['_state'] = next(self.next_id)

    # ---- texts -----------------------------------------------------------------------------------------------------------------------------------------
    def take_text(self, tid, s, where):
        if not isinstance(s, str) or not s.isascii():
            die('%s: the text with id %d is not ASCII (%r): the Entry Evo HMI is given ASCII only' % (where, tid, s))
        if len(s) > MAX_TEXT:
            die('%s: the text with id %d is %d characters, more than one row of the wide list (%d): %r'
                % (where, tid, len(s), MAX_TEXT, s))
        if tid in self.texts and self.texts[tid] != s:
            die('%s: the text with id %d is %r already, not %r' % (where, tid, self.texts[tid], s))
        self.texts[tid] = s
        return tid

    def nbt_text(self, row, where):
        return self.take_text(row['textId'], row['label'], where)

    def local_text(self, tid, where):
        s = self.sel['texts'].get(str(tid))
        if s is None:
            die('%s: there is no text %d in "texts"' % (where, tid))
        return self.take_text(tid, s, where)

    # ---- the NBT Evo menu and its settings --------------------------------------------------------------------------------------------------------------
    def nbt_row(self, rid, kinds, where):
        row = self.rows.get(rid)
        if row is None:
            die('%s: the NBT Evo menu has no row %d' % (where, rid))
        if row['type'] not in kinds:
            die('%s: NBT Evo row %d is a %s, not one of %s' % (where, rid, row['type'], '/'.join(kinds)))
        return row

    def setting_of_row(self, rid, where):
        hits = [s for s in self.settings if s.get('id') == rid]
        if len(hits) != 1:
            die('%s: %d rows with id %d in plugin/settings.json' % (where, len(hits), rid))
        return hits[0]

    def setting_of_label(self, label, where):
        hits = [s for s in self.settings if s['label'] == label and s['type'] == 'choice']
        if len(hits) != 1:
            die('%s: %d choices called %r in plugin/settings.json' % (where, len(hits), label))
        return hits[0]

    @staticmethod
    def nbt_place(nbt_file, where):
        area, name = nbt_file.split('/', 1)
        if area not in NBT_PLACES:
            die('%s: %r in plugin/settings.json lies in a folder this file does not know' % (where, nbt_file))
        return NBT_PLACES[area], name

    @staticmethod
    def local_place(p, where):
        place, name = p.split(':', 1)
        if place not in PLACES:
            die('%s: %r is not one of %s' % (where, p, '/'.join(PLACES)))
        return place, name

    @staticmethod
    def file_expr(place, name):
        macro, prefix = PLACES[place]
        return '%s %s' % (macro, c_str(prefix + '/' + name))

    # ---- the description's pieces ------------------------------------------------------------------------------------------------------------------------
    def nid(self):
        return next(self.next_id)

    def bool_model(self):
        m = self.nid()
        self.models.append(ET.Element('raBoolModel', id=str(m)))
        return m

    def text_model(self, tid):
        m = self.nid()
        t = ET.Element('textIdModel', id=str(m), textId=str(tid))
        ET.SubElement(t, 'synonyms')
        self.models.append(t)
        return m

    def ra_action(self):
        a = self.nid()
        self.actions.append(ET.Element('raAction', id=str(a)))
        return a

    def labelled(self, tag, tid, action, model, text_model, image_model=None):
        """a component with its text from the texts database, its attributes as the descriptions of both head units write
        them: `model` is the model the row works by (a bool model for a box, a radio button), `textModel` the text model of
        its label, `text` the same text for a reader of the file"""
        attrib = {'action': str(action), 'id': str(self.nid()), 'model': str(model), 'text': self.texts[tid], 'textModel': str(text_model)}
        if image_model is not None:
            attrib['imageModel'] = str(image_model)
        return ET.Element(tag, attrib)

    def add_switch(self, tid, place, name, on, invert, row_name):
        a, m = self.ra_action(), self.bool_model()
        c = self.labelled('checkbox', tid, a, m, self.text_model(tid))
        self.switches.append({'file': self.file_expr(place, name), 'on': str(on), 'action': a, 'model': m,
                              'invert': 1 if invert else 0, 'name': str(row_name)})
        return c

    def add_choice(self, radio_rows, place, name, row_name, family):
        """a group of radio buttons: radio_rows = [(text id, value)], one action a button; the file holds the value of the
        button that is on, or is removed (value None)"""
        comps = []
        first, values = len(self.picks), []
        for tid, value in radio_rows:
            a, m = self.ra_action(), self.bool_model()
            comps.append(self.labelled('radiobutton', tid, a, m, self.text_model(tid)))
            self.picks.append((a, m, value))
            values.append(value)
        n = len(radio_rows)
        if not n:
            die('the group %r has no button' % row_name)
        self.choices.append({'file': self.file_expr(place, name), 'first': first, 'n': n, 'family': 1 if family else 0,
                             'name': str(row_name), 'values': values})
        return comps

    def add_page_button(self, tid, target):
        """a button that opens a page: its action is the hmiAction (as the Android Auto app's "Aide" button is on this HU);
        `model` and `textModel` are one text model, as the button that was on the unit first has them"""
        a = self.nid()
        self.actions.append(ET.Element('hmiAction', id=str(a), target=str(target)))
        return self.button(tid, a)

    def button(self, tid, action, image_model=MODEL_ICON):
        tm = self.text_model(tid)
        return self.labelled('button', tid, action, tm, tm, image_model)

    def add_command(self, tid, name):
        a = self.ra_action()
        self.commands.append({'name': str(name), 'action': a})
        return self.button(tid, a)

    # ---- the pages -------------------------------------------------------------------------------------------------------------------------------------
    def build_page(self, pid, state, parent, title_tid, rows):
        comps = []
        for k, r in enumerate(rows):
            where = 'page %r, row %d' % (pid, k + 1)
            if r.get('sep'):
                comps.append(ET.Element('separator', id=str(self.nid())))
            elif 'text' in r:  # a line of its own: a note under a row
                comps.append(ET.Element('label', id=str(self.nid()), model=str(self.text_model(self.local_text(r['text'], where)))))
            elif 'label_nbt' in r:  # the title line of a group, as the NBT Evo page has it ("Effect colour")
                comps.append(ET.Element('label', id=str(self.nid()), model=str(self.text_model(
                    self.nbt_text(self.nbt_row(r['label_nbt'], ('label',), where), where)))))
            elif 'page' in r:  # a button that opens a sub-page: the page becomes this page's child (back from it comes here)
                page = self.sel['pages'][r['page']]
                if page.get('_parent') not in (None, state):
                    die('%s: the page %r is opened from two pages (%d and %d)' % (where, r['page'], page['_parent'], state))
                page['_parent'] = state
                if 'button_nbt' in r:
                    tid = self.nbt_text(self.nbt_row(r['button_nbt'], ('button',), where), where)
                else:
                    tid = self.local_text(r['button_text'], where)
                comps.append(self.add_page_button(tid, page['_state']))
            elif 'switch_nbt' in r:  # a checkbox of the NBT Evo menu: its label, and the file it writes
                row = self.nbt_row(r['switch_nbt'], ('checkbox',), where)
                setting = self.setting_of_row(row['id'], where)
                on = setting.get('on')
                if setting['type'] != 'switch' or str(on) not in ('0', '1', '2'):
                    die('%s: NBT Evo row %d is no switch with a value in plugin/settings.json' % (where, row['id']))
                place, name = self.nbt_place(setting['file'], where)
                comps.append(self.add_switch(self.nbt_text(row, where), place, name, on, False, setting.get('switch') or name))
            elif 'switch_local' in r:
                s = self.sel['local_switches'][r['switch_local']]
                place, name = self.local_place(s['file'], where)
                comps.append(self.add_switch(self.local_text(s['text'], where), place, name, s.get('on', '1'),
                                             s.get('invert', False), r['switch_local']))
            elif 'choice_nbt' in r:  # a group of the NBT Evo menu's radio buttons: their labels, values and file
                g = r['choice_nbt']
                place, name = self.nbt_place(self.setting_of_label(g['label'], where)['file'], where)
                radio_rows = []
                for j, rid in enumerate(g['rows']):
                    row = self.nbt_row(rid, ('radiobutton',), '%s, button %d' % (where, j + 1))
                    if 'value' not in row:
                        die('%s: NBT Evo row %d has no value (menu_json.py reads them from cpm.cpp)' % (where, rid))
                    radio_rows.append((self.nbt_text(row, where), None if row['value'] in NBT_NO_FILE else str(row['value'])))
                comps += self.add_choice(radio_rows, place, name, g['label'], False)
            elif 'choice_local' in r:
                c = self.sel['local_choices'][r['choice_local']]
                if len(c['values']) != len(c['texts']):
                    die('%s: %d values and %d texts in the choice %r' % (where, len(c['values']), len(c['texts']), r['choice_local']))
                place, name = self.local_place(c['file'], where)
                radio_rows = [(self.local_text(tid, '%s, button %d' % (where, j + 1)), value)
                              for j, (tid, value) in enumerate(zip(c['texts'], c['values']))]
                comps += self.add_choice(radio_rows, place, name, r['choice_local'], c.get('family', False))
            elif 'command_nbt' in r:  # a command row of the NBT Evo menu: its label only
                row = self.nbt_row(r['command_nbt'], ('button',), where)
                if not row.get('command'):
                    die('%s: NBT Evo row %d opens a page, it is no command' % (where, row['id']))
                comps.append(self.add_command(self.nbt_text(row, where), r.get('as', row['id'])))
            elif 'command_local' in r:
                comps.append(self.add_command(self.local_text(self.sel['local_commands'][r['command_local']]['text'], where),
                                              r['command_local']))
            else:
                die('%s: a row I do not understand: %s' % (where, json.dumps(r)))
        self.states.append({'id': state, 'parent': parent, 'title': title_tid, 'components': comps})
        self.page_states.append(state)

    def page_title(self, pid, page):
        where = 'page %r' % pid
        if 'title_nbt_page' in page:
            nbt_page = self.pages.get(page['title_nbt_page'])
            if nbt_page is None:
                die('%s: the NBT Evo menu has no page %d' % (where, page['title_nbt_page']))
            return self.take_text(nbt_page['textId'], nbt_page['title'], where)
        if 'title_nbt_row' in page:
            return self.nbt_text(self.nbt_row(page['title_nbt_row'], ('button', 'label'), where), where)
        if 'title_text' in page:
            return self.local_text(page['title_text'], where)
        die('%s: no title' % where)

    def run(self):
        root_page = self.pages[self.nbt['root']]
        title = self.take_text(root_page['textId'], root_page['title'], 'the main page')
        self.sel['root']['_parent'] = None
        self.build_page('root', STATE_MENU, None, title, self.sel['root']['rows'])
        for pid, page in self.sel['pages'].items():
            if '_parent' not in page:  # opened from nowhere: it could not be reached
                die('page %r: no button opens it (it must be named after the page whose row opens it)' % pid)
            self.build_page(pid, page['_state'], page['_parent'], self.page_title(pid, page), page['rows'])
        names = [c['name'] for c in self.commands]
        for need in ('test', 'restart'):
            if need not in names:
                die('the menu needs the command row %r (%s): the commands are %s' % (
                    need, 'the hook\'s self test' if need == 'test' else 'NBT Evo row 25, "Restart to apply", as "restart"', names))
        # the preview's (empty) title: the Entry Evo app's own text (take_text says so if its id is another text's)
        self.take_text(TEXT_PREVIEW_TITLE, self.sel['texts'].get(str(TEXT_PREVIEW_TITLE), ' '), 'the preview')
        return self.files()

    # ---- the files -------------------------------------------------------------------------------------------------------------------------------------
    def files(self):
        T = self.texts
        root = ET.Element('pluginApps')
        app = ET.SubElement(root, 'pluginApp', {'applicationType': 'Custom', 'applicationWeight': '200', 'entryButtonFocusID': '32762',
                                               'insertAfterFocusID': '2270', 'insertStateID': '20', 'text': T[self.states[0]['title']]})
        ET.SubElement(app, 'comment')
        entry = ET.SubElement(app, 'entryButton', action=str(ACT_ENTRY), id=str(COMPONENT_ENTRY), model=str(MODEL_TITLE),
                              imageModel=str(MODEL_ICON), previewModel=str(MODEL_PREVIEW))
        ET.SubElement(entry, 'properties')
        acts = ET.SubElement(app, 'actions')
        acts.append(ET.Element('raAction', id=str(ACT_ENTRY)))
        for a in self.actions:
            acts.append(a)
        # the pages first: their titles' models are made here and go into the models with the rest
        state_elements = []
        for st in self.states:
            title_model = MODEL_TITLE if st['id'] == STATE_MENU else self.text_model(st['title'])  # the main page: the app's own title
            h = ET.Element('hmiState', {'id': str(st['id']), 'widgetName': 'LT_State_Wide', 'text': T[st['title']],
                                        'textModel': str(title_model)})
            if st['parent'] is not None:
                h.set('parentId', str(st['parent']))
            comps = ET.SubElement(h, 'components')
            for c in st['components']:
                comps.append(c)
            state_elements.append(h)
        models = ET.SubElement(app, 'models')

        def text_id_model(mid, tid):
            t = ET.Element('textIdModel', id=str(mid), textId=str(tid))
            ET.SubElement(t, 'synonyms')
            models.append(t)
        text_id_model(MODEL_TITLE, self.states[0]['title'])
        models.append(ET.Element('imageIdModel', id=str(MODEL_ICON), imageId=str(ICON_ID)))
        models.append(ET.Element('imageIdModel', id=str(MODEL_PREVIEW_IMAGE), imageId=str(IMAGE_PREVIEW_ID)))
        models.append(ET.Element('raPreviewModel', id=str(MODEL_PREVIEW), modelType='StatePreview', previewState=str(STATE_PREVIEW)))
        text_id_model(MODEL_PREVIEW_TITLE, TEXT_PREVIEW_TITLE)
        for m in self.models:
            models.append(m)
        events = ET.SubElement(app, 'events')
        ET.SubElement(events, 'focusEvent', id='50', targetModel=str(MODEL_OPEN_MENU))
        ET.SubElement(events, 'focusEvent', id=str(EV_OPEN_MENU), target=str(STATE_MENU))
        states = ET.SubElement(app, 'hmiStates')
        for h in state_elements:
            states.append(h)
        # the preview the entry row shows: a transparent picture
        h = ET.SubElement(states, 'hmiState', id=str(STATE_PREVIEW), text=T[self.states[0]['title']], textModel=str(MODEL_TITLE))
        img = ET.SubElement(ET.SubElement(h, 'components'), 'image', id=str(COMPONENT_PREVIEW), model=str(MODEL_PREVIEW_IMAGE))
        props = ET.SubElement(img, 'properties')
        for k, v in (('3', 'true'), ('9', '549'), ('10', '484'), ('20', '0'), ('21', '0')):
            ET.SubElement(props, 'property', id=k, value=v)
        # every id of the description is its own (components, models, actions, events and states share one range, as in the
        # description that was on the unit first): two elements with one id would be two things to the HMI
        ids = [el.get('id') for el in app.iter() if el.get('id') is not None and el.tag != 'property']
        if len(ids) != len(set(ids)):
            die('an id twice in the description: %s' % sorted(i for i in set(ids) if ids.count(i) > 1))
        ET.indent(root, space='  ')
        xml = ('<?xml version="1.0" encoding="utf-8"?>\n'
               '<!-- GENERATED by tools/menu_entrynav2.py from plugin/CarPlayMenu.xml (the NBT Evo menu) and\n'
               '     src/entrynav2/menu/entrynav2_menu.json: do not edit. What the HMI of the Entry Evo makes of it is\n'
               '     libCarPlayMenu.so (src/entrynav2/cpmentry.cpp); the texts are in CarPlayMenu_ALL_Texts.zip (make_db.py, texts.json). -->\n'
               + ET.tostring(root, encoding='unicode') + '\n')

        L = ['// GENERATED by tools/menu_entrynav2.py (src/entrynav2/menu/entrynav2_menu.json and the NBT Evo menu): do not edit.',
             '// The ids of src/entrynav2/menu/CarPlayMenu.xml that src/entrynav2/cpmentry.cpp uses: states, actions.',
             '#ifndef CARPLAY_ADVANCED_ENTRYNAV2_MENU_RHMI_IDS_HPP', '#define CARPLAY_ADVANCED_ENTRYNAV2_MENU_RHMI_IDS_HPP', '',
             '#define CP_MENU_STATE %d          // the app\'s page (hmiState)' % STATE_MENU,
             '#define CP_HANDLER_FOCUS %d       // as bmw::PluginApp::addHandler(state, kind, ...) takes it' % HANDLER_FOCUS, '',
             '// focusEvents: the entry row\'s action opens the menu page through this event (the HMI does not open it by itself)',
             '#define CP_EV_OPEN_MENU %d      // -> CP_MENU_STATE' % EV_OPEN_MENU, '',
             '// raActions: the entry row\'s, then one a command row (CP_CMD_<the row>)',
             '#define CP_ACT_ENTRY %d' % ACT_ENTRY]
        for c in self.commands:
            L.append('#define CP_CMD_%s %d' % (sym(c['name']), c['action']))
        L += ['', '// the hmiStates with rows: the menu page and its sub-pages, each with the focus handler that shows the switches',
              '#define CP_PAGE_STATES {%s}' % ', '.join(str(s) for s in self.page_states),
              '// one handler a page (a handler learns nothing of the page it was called for): the numbers, in the order of CP_PAGE_STATES',
              '#define CP_PAGE_STUBS %s' % ', '.join('&onPageFocus<%d>' % i for i in range(len(self.page_states))),
              '', '#endif', '']

        R = ['// GENERATED by tools/menu_entrynav2.py (src/entrynav2/menu/entrynav2_menu.json and the NBT Evo menu): do not edit.',
             '// The rows of the menu as src/entrynav2/cpmentry.cpp works by them. CP_HOME is the hook\'s folder, CHS_HOME the clusterhud',
             '// service\'s. Plain C: the plugin is built without any system header.',
             '#ifndef CARPLAY_ADVANCED_ENTRYNAV2_MENU_ROWS_GEN_HPP', '#define CARPLAY_ADVANCED_ENTRYNAV2_MENU_ROWS_GEN_HPP', '',
             '/* a checkbox: the file is there when the box is on, and holds `on` (off: the file is removed); invert: the box is on',
             ' * while the file is ABSENT (an off switch of the hook) */',
             'struct CpSwitch { const char *file; const char *on; unsigned action, model, invert; const char *name; };',
             '#define CP_SWITCH_N %d' % len(self.switches)]
        R += ['#define CP_SWITCH_%s %d' % (sym(s['name']), i) for i, s in enumerate(self.switches)]
        R.append('static const CpSwitch kSwitches[CP_SWITCH_N] = {')
        R += ['    {%s, %s, %d, %d, %d, %s},' % (s['file'], c_str(s['on']), s['action'], s['model'], s['invert'], c_str(s['name']))
              for s in self.switches]
        # the handlers: one function a row (a handler learns nothing of the row it was called for): cpmentry.cpp has the
        # templates, these lists hand each row its number
        R += ['};', '',
              '// the handlers: one function a row (a handler learns nothing of the row it was called for): cpmentry.cpp has the',
              '// templates, these lists hand each row its number',
              '#define CP_SWITCH_STUBS %s' % ', '.join('&onSwitch<%d>' % i for i in range(len(self.switches))), '',
              '/* a group of radio buttons: the file holds the value of the button that is on, or is removed (value 0); family: every',
              ' * pick also removes the kept state file CP_FAMILY_STATE (the service would keep the family it measured) */',
              'struct CpChoice { const char *file; unsigned first, n, family; const char *name; };',
              '#define CP_CHOICE_N %d' % len(self.choices)]
        R += ['#define CP_CHOICE_%s %d' % (sym(c['name']), i) for i, c in enumerate(self.choices)]
        R.append('static const CpChoice kChoices[CP_CHOICE_N] = {')
        R += ['    {%s, %d, %d, %d, %s},' % (c['file'], c['first'], c['n'], c['family'], c_str(c['name'])) for c in self.choices]
        R += ['};',
              '/* the buttons, in the order of kChoices (button k of the group: first + k): its action, its model, the value */',
              '#define CP_PICK_N %d' % len(self.picks),
              'static const unsigned kPickActions[CP_PICK_N] = {%s};' % ', '.join(str(a) for a, _, _ in self.picks),
              'static const unsigned kPickModels[CP_PICK_N] = {%s};' % ', '.join(str(m) for _, m, _ in self.picks),
              'static const char *const kPickValues[CP_PICK_N] = {%s};' % ', '.join(c_str(v) for _, _, v in self.picks),
              '#define CP_PICK_STUBS %s' % ', '.join('&onPick<%d,%d>' % (i, k) for i, c in enumerate(self.choices) for k in range(c['n'])),
              '#define CP_FAMILY_STATE %s' % self.file_expr('chs', 'state/most_family'),
              '#endif', '']
        return {'CarPlayMenu.xml': xml,
                'texts.json': json.dumps({str(k): T[k] for k in sorted(T)}, indent=1, ensure_ascii=True) + '\n',
                'rhmi_ids.hpp': '\n'.join(L), 'rows_gen.h': '\n'.join(R)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true', help='say which generated file is out of date, exit 1')
    args = ap.parse_args()
    sel = json.loads(SELECT.read_text())
    if sel.get('format') != 1:
        die('entrynav2_menu.json: format 1 expected')
    files = Generator(sel).run()
    stale = []
    for name, text in files.items():
        p = OUT[name]
        data = text.encode('utf-8')
        if p.exists() and p.read_bytes() == data:
            continue
        if args.check:
            print('out of date:', p.relative_to(ROOT).as_posix())
            stale.append(name)
        else:
            p.write_bytes(data)
            print('wrote', p.relative_to(ROOT).as_posix())
    if stale:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
