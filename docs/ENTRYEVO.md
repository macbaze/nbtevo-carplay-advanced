# CarPlay directions in the HUD on Entry Evo / EntryNav2

Entry Evo head units (Linux, EGLIBC 2.15, ARMv7 hard-float) run Cinemo's CarPlay (`CARPLAY.service`), not mm-ipod, so the NBT Evo hook
has nothing to hook. The decoding and the drawing are the NBT Evo ones, unchanged:

- `src/rghook.c` decodes the iPhone's iAP2 route guidance (0x5201, 0x5202, 0x5204) and writes the same routeguidance record as 1.5.x;
- `src/rgchs.c` + `src/rgchsdraw.cpp` draw it as 1.5.x did and hand the drawing to the clusterhud service (its Entry Evo build of
  the same tree), which sends it to the HUD over vMOST.

What is this head unit's own is in `src/entrynav2/`: the two hook libraries and the menu plugin. Nothing of it needs a branch of its own:
one tree, `./build.sh` takes the head unit as its target (AGENTS.md "Build and verify").

The branch `entrynav2` (this fork) is upstream's release line with the Entry Evo commits on top of it, carried by rebase -
no merges (2026-12-25): `git fetch upstream && git rebase upstream/release-2.0.0-beta` replays our commits on the new tip
(the same in the clusterhud checkout against its `main`), then `./build.sh entrynav2` and a force push. The commits of the
branch are only ours: `git log --oneline upstream/release-2.0.0-beta..entrynav2` is the list. The Entry Evo files are never
built into the NBT Evo plugin, and the NBT Evo plugin is not rebuilt here (it is the author's signed release).

`src/entrynav2/rgentry.c` (`librghook-entry.so`, `./build.sh entrynav2`) compiles `rghook.c` in, sets its libc pointers to Linux wrappers (QNX
open flags and clock number translated; `clock_gettime` from librt on 2.15) and takes the iAP2 messages from a TCP feed:
`RGHOOK_FEED=<ip>:<port>` (default `10.0.2.2:5299`), bare iAP2 control messages both ways. It sends StartRouteGuidanceUpdates (0x5200,
component 0x0F0E) on connecting, as rghook.c injects it on NBT Evo.

`tools/entryevo_phone.py` is the emulated iPhone on the computer: IDEmu's `tools/iap2/fakephone.py` route (right turn onto Baker Street,
roundabout, arrival, with lanes) sent as an iPhone sends it.

## Build

    ./build.sh entrynav2                                           # in the clusterhud checkout (TARGET=entrynav2 ./build.sh likewise)
    CLUSTERHUD_SRC=<that checkout> ENTRY_ROOTFS=<the unit's root file system> ./build.sh entrynav2   # here

The Entry Evo build needs a copy of the unit's root file system (`ENTRY_ROOTFS`): every name the libraries need is resolved against
the unit's own libraries at the link. `./build.sh` without a target builds NBT Evo from the same tree, `./build.sh all` both.

`plugin/entrynav2/` (committed, as `plugin/` is): `librghook-cinemo.so` (the preload for CARPLAY), `librghook-entry.so` (the same
fed over TCP, for emulation), the clusterhud service for Entry Evo (`libclusterhud-svc.so`, `libchs-tool.so`, `clusterhud.version`,
the optional `clusterhud.service`). The NBT Evo `plugin/` is built by `./build.sh` from the same checkout (`./build.sh` there).

## Run (2026-12-10)

IDEmu's Entry Evo (`entryevo-mini-f54`, branch `claude/entryevo-6wa-chain` with the MOST tap/inject), HMIEmu's MINI 6WA (`mini-f5x-hud`,
old units) with the MOST High switch `INIC_MHP_LIVE=all`, `hmiemu bridge idemu ... --raw-most --most-network --nav-setup --answers`. In the
guest: the clusterhud service (`CHS_KEEP=1 CHS_MOST_HOSTS=101`), then

    RGHOOK_FEED=10.0.2.2:5299 RGHOOK_PPS=/tmp/routeguidance RGHOOK_LOG=/tmp/rghook.log RGHOOK_CFG=/tmp/cpcfg CLUSTERHUD_HOME=/tmp/chs \
      LD_LIBRARY_PATH=/usr/local/lib LD_PRELOAD=librghook-entry.so sleep 900

Result: the HUD showed "Baker Street", the distance and the right-turn arrow with its lanes; at the route's end (Arrived, NoRouteSet) the
picture was taken back.

## Inside Cinemo's CARPLAY: librghook-cinemo.so (src/entrynav2/rgcinemo.c)

Cinemo (002_079) implements iAP2 route guidance completely; CARPLAY never turns it on. The preload (`LD_PRELOAD` into CARPLAY)
interposes `CinemoCreateIAP`, swaps the new ICinemoIAP's `Open` (vtable +0x14, in a copy of the vtable) and in it:
- adds to the identification pool (CinemoIAPConfig +0x04) `IAP_RGD_COMPONENT_NAME` and the five `IAP_RGD_MAX_*` at index 1
  (Cinemo searches from 1; an entry at 0 fails identification) and 0x5200/0x5203 to `SEND_MSGS`, 0x5201/0x5202 to `RECV_MSGS`
  (Cinemo does not add them);
- sets the route guidance listener (CinemoIAPConfig +0x34; without one Cinemo drops the updates);
- after the real `Open` returns 0 (identification accepted), calls `StartRouteGuidanceUpdates({1, &id})` (vtable +0x10c; 13 =
  not open), retried for 10 s.
Cinemo's two callbacks get its decoded structs (0x78 / 0x44 bytes); they are written back as iAP2 0x5201 / 0x5202 and handed to
rghook.c's decoder, so the rest is the NBT Evo path. This Cinemo ignores lane guidance and exit info: arrows, distances, roads.
The layout and the call sequence come from our own disassembly of 3bb8 002_079_004 (addresses in the session notes'
cinemo-rgd.md).

Checked in the emulated unit (2026-12-10), no iPhone:
- `RGCINEMO_SELFTEST=1` (outside CARPLAY, on the real libNmeSDK): CinemoCreateIAP interposed and Open hooked; every
  identification item accepted (the pool holds 1 route guidance component and 2 message ids per list); Start before Open = 13.
  Then a route through the two callbacks in Cinemo's struct layout: the 6WA HUD drew "Station Road" and the left-turn arrow.
- Preloaded into the real CARPLAY: it loads and CARPLAY runs on. CARPLAY reports itself off in the emulator (coding / feature
  activation 0 0 0), so it never opens an iPhone link there.

Not checked: a real `Open` with an iPhone (Bluetooth `iap://dbus://<mac>/3` through the Entry Evo BT stack's D-Bus, or the Wi-Fi
transport inside the CarPlay session), the phone's acceptance of the component, the updates arriving. Emulating that needs
CarPlay switched on in CARPLAY, a stand-in for the BT stack's D-Bus iAP2 interface and one for the Apple authentication chip
(I2C), plus a link-level phone (IDEmu's fakephone).

## Lanes and exit info (the link hook)

This Cinemo drops lane guidance (0x5204, 0x5201 fields 16-18) and exit info (0x5202 fields 12 on), never asks for them (its route
guidance component has fields 0-6 only, its StartRouteGuidanceUpdates the component id only), and ignores 0x5204 (logged). So the
preload also interposes `NmeTransport::Send` / `NmeTransport::Recv` (libNmeBaseClasses, called by libNmeVfs's iAP2 link through its
PLT; every Send carries one whole link packet, Recv a byte stream, the same on every transport) and runs rghook.c's NBT Evo link code
there (RGE_CINEMO): the component gets the lane fields 7 and 8, Cinemo's own 0x5200 the SourceName / SourceSupportsRouteGuidance /
SupportsExitInfo requests (lengths and checksums fixed, numbering unchanged: nothing is injected), 0x5204 is in RECV_MSGS, and every
incoming 0x5201 / 0x5202 / 0x5204 is decoded whole and handed on unchanged. Cinemo's listener then stays quiet (it is the fallback when
the link hook sees nothing). `RGHOOK_CINEMO_LINK=0` turns the link hook off.

Checked in the emulated unit with `RGCINEMO_SELFTEST=link` (the real NmeTransport::Send / Recv on a stand-in transport): the
identification 113 -> 125 bytes with the lane fields, checksums valid; StartRouteGuidanceUpdates 22 -> 34 bytes with SupportsExitInfo;
521 bytes of a phone's IdentificationAccepted, an off-ramp maneuver with ExitInfo "23B", its lanes and three updates through Recv in
7-byte pieces, unchanged, decoded (lanes 1/0, 1/0, 2/45). The 6WA HUD drew the off-ramp arrow with the three lanes.
The exit number (ExitInfo, or "Take exit 23B" in the description) now leads the HUD's street line on exit maneuvers, as on the
KOMBI: "Exit 23B  Ring Road" (rgchs.c, so every librghook-chs build has it, NBT Evo included; also in
chs_guidance.road for clusters that draw their own picture). Seen on the emulated 6WA: "Exit 23B  Ring Road", 300 m, arrow, lanes.

## Installing on a car: carplay-advanced-entrynav2.sh

From a computer (macOS, Linux; Windows through `carplay-advanced-entrynav2.exe`, which runs the script with its own shell,
tools and ssh: `tools/winexe/`) with SSH to the head unit (ENET cable, root password: not part of this project), car parked,
ignition on. Step by step: every step says what it will do and waits for "y"; `check` changes nothing. `CPA_TEST_ANSWERS=yyyn`
gives the answers in advance (a run from a script: no question is asked once they are used up).

    ./carplay-advanced-entrynav2.sh --host 169.254.1.0 check
    ./carplay-advanced-entrynav2.sh --host 169.254.1.0 install
    ./carplay-advanced-entrynav2.sh status | disable | enable | reset-guard | uninstall | restore BACKUP/<time>-<action>-before

1. Check (read-only): an ARMv7 EntryNav2 with Cinemo CarPlay; the md5 of libNmeSDK, libNmeBaseClasses and libNmeVfs against the builds
   the library was written for (002_079_004 and the 2021-11 build, stamp 202111011321; both checked by disassembly to have the same
   layouts): any other build stops here, nothing changed; free space; what is installed already.
2. The files go to /tmp (RAM), are read back, the unit's own loader checks every library and name they need (nothing runs), and the
   library is loaded once into /bin/true.
3. Backup to this computer, BACKUP/<time>-install-before/: our two folders and the CARPLAY drop-in folder as they are (backup.tar),
   the firmware stamp, md5 of the CARPLAY unit, program and Cinemo, the mounts (manifest.txt). Every action that changes something
   makes one first; `restore` puts one back exactly (a backup from before the first install = uninstall).
4. Files on /opt/app/cisu (persistent, no remount): written next to the old ones, read back, then renamed into place (a running
   CARPLAY keeps the old file mapped); markers `.installed-by-carplay-advanced`.
5. The only change to the read-only system, asked for separately: `/etc/systemd/system/CARPLAY.service.d/50-carplay-advanced.conf`
   (LD_PRELOAD and RGCINEMO_HOME for CARPLAY). / is writable only for that file, then read-only again (checked; if not, a restart
   does it). A missing library is skipped by the loader (CARPLAY starts as before); a firmware update that replaces / drops it.
6. systemd's cgroup agent, where the unit lacks it (both firmware trains lack `/lib/systemd/systemd-cgroups-agent` in the
   root they run): without it an ssh session that leaves a process behind fails as a unit, and ResetManager restarts the
   head unit 256 s after any failed unit. Asked for; the file is the unit's own (md5 fe1ab804 checked) and is not carried in
   this repository - a copy named `systemd-cgroups-agent` next to the script. `check` and `status` say whether it is there.
7. The settings menu in the HMI (asked for; / writable only for that folder).
8. Restart of the head unit (offered, not forced): `sync; reboot -f`, in the foreground. Everything a session starts dies
   with it on these units, and the Windows exe closes its connection the moment the script ends: a restart left to a
   background process was killed before it ran (bench 2026-12-25).

The installed version (`$CP_HOME/version`) is what the build wrote into `plugin/entrynav2/version` (this repository's
describe and the service's version): the exe has no git to ask.

Safety in the library: `/opt/app/cisu/carplay-advanced/disabled` (`disable`) switches everything off without touching /; a crash
guard (state/guard) counts CARPLAY starts that end within 60 s and after 3 in a row keeps the hooks off until `reset-guard`. Outside
CARPLAY (its unit's helper commands inherit the environment) the library does nothing. Log: /dev/shm/carplay-advanced-rghook.log.

Tested in the emulated unit (IDEmu, the 2021-11 build, its own sshd on a forwarded port, /opt/app/cisu stood in by a RAM folder,
the unit's GPU-only ExecStartPre cleared by a /run override): check, install, reinstall over it, CARPLAY started by systemd as user
carplay with the library loaded, guard (3 early ends -> safe mode, logged), disable / enable / reset-guard, status, uninstall,
restore of the uninstall backup (identical files), restore of the pre-install backup (= uninstall). Not tried on a car.

## The settings menu: libCarPlayMenu.so (src/entrynav2/cpmentry.cpp)

The menu of NBT Evo (`plugin/`, src/cpm.cpp) is an HMI plugin app; its Entry Evo counterpart is built by `./build.sh entrynav2`
into `plugin/entrynav2/` (the library, `CarPlayMenu.xml`, `CarPlayMenu.manifest`, the text and image databases from
src/entrynav2/menu/) and `carplay-advanced-entrynav2.sh install` offers to put it in `/opt/hmi/data/ro/Plugins/CarPlayMenu/`
(Step 5, asked for separately; / writable only for that folder). A plugin app on this HU is what the EntryNav2-Android-Auto
project (Jiraiya43) has running: the framework's names of libAppFramework.A / libCoreFramework.A, the app's vtable copied with
onInit / onError / onFinalize replaced (the plugin looks up where they are at run time and declines to start if it cannot find
them). Its folder is where HmiMain3D looks for plugin apps (`-ro=/opt/hmi/data/ro` + `/Plugins`); the writable one under
/var/local is noexec.

- The row "CarPlay Advanced Settings" in the Media menu (native state 20, after focus 2270: the place of that project's row), one
  page: `CarPlay directions in the HUD` (the library's `disabled` file, inverted: applies after a restart of the unit), `Fill
  toward the turn` (`hud_fill`), `Blink near the turn` (`hud_blink`), `HUD debug log` (`hud_debug`). The files are in the hook's
  cfg folder (`/opt/app/cisu/carplay-advanced/cfg`), which rgchs.c reads when its worker starts: nothing to restart.
- Checkboxes only (raAction + raBoolModel): radio buttons are not tried on this HU. English in every language.
- Log `/dev/shm/carplaymenu.log`. Crash guard `/var/local/data/carplaymenu/guard`: three starts of the HMI in a row that came
  back inside 4 minutes of boot = the app is not created until the file is gone (`reset-guard`, a new install, `uninstall`).
**Since 2026-12-25 the menu is generated from the NBT Evo menu** - one source for both head units. `tools/menu_entrynav2.py`
reads `plugin/CarPlayMenu.xml` and `src/texts.py` (with `tools/menu_json.py`), `plugin/settings.json` (the file a switch
writes) and `src/entrynav2/menu/entrynav2_menu.json` (which NBT Evo rows the Entry Evo menu takes, in which pages; and its
own rows), and writes `CarPlayMenu.xml`, `texts.json`, `rhmi_ids.hpp` and `rows_gen.h` next to it (`--check`: out of date?).
The plugin works by the tables of `rows_gen.h`: a checkbox is a file (there = on, holding what the NBT Evo menu writes into
it; `invert`: on while absent - the hook's `disabled`), a group of radio buttons a file holding the value of the button that
is on (0 = removed for Automatic; without the file the first button is on). `make_db.py` reads `texts.json` (ASCII, 44
characters at most: a row is cut, never wrapped). One handler a row: templates handed their numbers by the generated
`CP_SWITCH_STUBS`, `CP_PICK_STUBS`, `CP_PAGE_STUBS`.

The page: CarPlay directions in the HUD; Arrow style > (Fill toward the turn, Blink near the turn, Effect colour);
Car and HUD type > (the family the clusterhud service takes: Automatic .. Generic MOST; every pick removes the state file
of the family it measured); Tester options > (MOST type, Wait time, All calls on MOST High, Detailed clusterhud log, No
clear before picture, 6WB HUD: base + layer - the service's prefs); Send car positioning data to CarPlay; Test directions
in the cluster and HUD; Restart to apply. Not taken from the NBT Evo menu: what has no counterpart here (the map and the
native guidance, their settings, the controller and the touchpad, the player's tester rows, the addons) and Restart
CarPlay, which resets a whole head unit on Entry Evo. A sub-page is opened by a button whose action is an `hmiAction` to the
page's state, a child of the page the button is on; radio buttons are `raAction` + `raBoolModel`, the plugin un-checks the
others. The log says a page that comes up (`page: focused, state N`) and a press (`menu: <row>: on = 1`).

Checked on the PC: `tests/test_entrynav2_menu.py` (the generated files are current; the description is consistent; the
texts; the databases; the switches write what the NBT Evo menu writes; the file logic of `cpmentry.cpp`, compiled on the
host, does what a tick and a pick should do). On the bench (2026-12-25, 002_176_001, the kit
`car_test_20261225b_carplay_advanced`): the HMI creates the plugin (create: app made; onInit: handlers registered); by hand
the main page, "Car and HUD type" and "Arrow style" opened (the log: states 10, 101, 100); "Arrow style" on a screenshot:
two boxes and three radio buttons, the dot on Automatic. Not seen yet: a tick or a pick writing its file through the HMI,
Tester options on the screen, Restart to apply from the row.

- Checked on the PC (2026-12-18): the build with every name the plugin needs looked up in the unit's own libraries; the ids of the
  XML against the code. On the bench (2026-12-18, a unit with Android Auto's and the Reboot-iDrive plugins in place): the first
  build hung the HMI in bmw::PluginApp's constructor (core tHMI_App.258): bmw::BasicString had been declared as a plain class,
  so it went into the constructor as its handle where the framework looks for the handle's address. With its copy constructor
  and destructor declared it is passed as the framework expects: the app is created (slots onInit / onError / onFinalize 22 / 21
  / 23), `onInit` returns true, the HMI runs on (5 minutes watched, no core). Not seen yet: the row in the Media menu and the
  checkboxes writing their files (the bench screen has to be turned to them by hand).

## Not done

- A car test of librghook-cinemo.so with an iPhone, and the systemd drop-in that preloads it into CARPLAY.
- The settings menu on a unit: a tick and a pick writing their files through the HMI, the Tester options pages, Restart to
  apply from the row (above).
- In a car: the hook with upstream's drawing code of 2.0.0-beta.17..19 and the service 0.5.21 (the bench has them since
  2026-12-25; the car ran the kit of 2026-12-24).
- A map in the HUD: the NBT Evo menu's second display of the iPhone does not exist in Cinemo's CarPlay (one `RegisterScreen`).
  It can be added as `src/altscreen.h` adds it on NBT Evo (the receiver announces an alternate display, stream 111, its
  SETUP answered with a port of our own, `showUI` with `maps:/car/instrumentcluster/map`) - but Cinemo's AirPlay receiver
  (`libNmeCarPlay.so`) has no documented plug-in API: its four places have to be found first. The stock composer's video
  can be tapped compressed at `NmeChunkVideo::Write` (the design of 2026-11-22; nothing was ever captured) and decoded on the
  unit: a map that mirrors the main screen. Not `ScreenShot.png` of the HMI: it reads the HMI's own buffer, and the video
  is another client's Wayland surface.
