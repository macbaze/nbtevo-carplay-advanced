# Installing and updating from an app

How an installer app (on a computer or a phone, in its own repository) installs and updates CarPlay Advanced Settings. The head unit does
the installation itself; an app only fetches a signed release, puts its files on the head unit and runs the release's installer
there. This file is the contract between the releases and those apps.

## Connections

| Way | Address | Login | Used for |
|---|---|---|---|
| ENET cable | `root@169.254.199.99`, port 22 | the unit's root password (`SSH_PASSWORD` in the release's `carplay-advanced.sh`) | the first installation, re-installations, updates |
| The car's Wi-Fi | `root@172.16.224.1`, port 61022 | key only, `ssh-rsa` (the unit runs OpenSSH 5.2: no Ed25519 or ECDSA keys) | updates |

The SSH server answers with an `ssh-rsa` host key and offers only SHA-1 key exchanges (`diffie-hellman-group14-sha1`,
`diffie-hellman-group1-sha1`) and `hmac-sha1`; a client must allow them for this host.

The Wi-Fi is the wireless CarPlay access point of the head unit (interface `uap0`). A phone that runs wireless CarPlay is on it
already; a computer joins it like any Wi-Fi. The SSH server there (172.16.224.1:61022, key login only) is not part of this plugin:
it is the installer app's own (the app installs it). The plugin up to 2.0.0-beta.16 ran it itself
(`plugin/wifi_ssh.sh`, `carplay-advanced.sh wifi-key`); an install of a later release stops that one, and the app's install
moves its keys.

The login lands on the node `hu-jacinto` (`uname -n`). The plugin lives on `hu-omap`: run every command below as
`on -f hu-omap <command>` when `uname -n` says `hu-jacinto`, and as it is when it says `hu-omap`.

**Pin the host key.** The Wi-Fi sshd uses the unit's own RSA host key, the same one the cable shows. An app records the host key's
fingerprint when it sets the car up over the cable, and over the Wi-Fi it connects only to a unit that shows a recorded fingerprint.

## Signed releases

Releases are on GitHub (`https://api.github.com/repos/st1ng/nbtevo-carplay-advanced/releases`). A signed release has two assets:

- `nbtevo-carplay-advanced.zip`: the repository at the release's tag (`git archive --prefix=nbtevo-carplay-advanced/`);
- `nbtevo-carplay-advanced.zip.sig.json`: its signature.

```json
{
  "format": "carplay-advanced-signature-1",
  "tag": "v2.0.0-beta.17",
  "file": "nbtevo-carplay-advanced.zip",
  "size": 4194304,
  "sha256": "<64 hex digits>",
  "key": "190bd6a3d9b359a3",
  "signature": "<base64, 64 bytes>"
}
```

`signature` is an Ed25519 signature over this UTF-8 text, each line ended by `\n` (five lines):

    carplay-advanced-signature-1
    <tag>
    <file>
    <size in decimal>
    <sha256 in lower-case hex>

`key` is the first 16 hex digits of the SHA-256 of the 32-byte public key. The public keys an app trusts are built into the app:

| Key id | Role | Ed25519 public key (base64) |
|---|---|---|
| `190bd6a3d9b359a3` | `release`: releases and the project's own addons | `8f3Dp24zkkIgLXgIWEgkhv2NU2OsrPyFSxi9LbO4yzw=` |
| `f2744550a999efa8` | `addons`: other authors' addons only ([ADDONS.md](ADDONS.md)) | `nGshtqzVv6wTaju4whpf6iK+5OpgXYbk4OyDfl4AGZw=` |

An app checks, before it unpacks anything: the release's tag equals `tag`, the asset's name equals `file`, the downloaded bytes have
`size` and `sha256`, `key` is a trusted key of the role `release`, and the signature is good. A release without a signature, or with any of these wrong, is
not installed. The tag in the signed text stops a signed older archive from being offered as a newer release.

A release is signed with the release key (Ed25519, over the five lines above; the private key stays outside every repository).

Releases before the first signed one have no `.sig.json`; apps list them as not signed.

## What an app reads from a release

From `nbtevo-carplay-advanced/carplay-advanced.sh` in the archive:

- `VERSION=` the release's version;
- `RGHOOKS=` and `FILES=`: the files of `plugin/` that go to the head unit (`$RGHOOKS` inside `FILES` expanded);
- whether it can update by itself: it has the action `update` and writes `install_record`.

`plugin/menu_rules.json`: which iDrive menu rows each car can use (below). A release without it has no rows hidden.

## Reading the car

Read-only commands on hu-omap. The paths are the ones the installer uses:

| What | How |
|---|---|
| HMI build line | first line of `/opt/hmi/ID5/data/ro/version.txt` |
| plugin installed | `/var/opt/hmi/data/rw/Plugins/CarPlayMenu` exists; `hud_only` in it = the turn-by-turn install |
| last install | `/var/opt/hmi/data/rw/carplaymenu/install_record`, `key=value` lines: `version`, `mode` (full / hud), `kind` (id5 / id6), `hmi`, `cluster`, `hmi_line` |
| what an app found earlier | `carplaymenu/car_profile`, `key=value` lines (below) |
| clusterhud's view of the car | `/dev/shmem/clusterhud-state` while the clusterhud service runs (during CarPlay, or started by the caps test below): `struct chs_caps` of clusterhud's `include/clusterhud.h` (little-endian, 232 bytes: `family` at 8, per display at 64 + 84 × d: installed, allowed, available, transport, ..., source at +6, areas at +12 + 24 × a with their installed kinds), then text |
| Ethernet KOMBI | `LD_PRELOAD=<plugin>/libcpprobe.so /bin/cat` prints `kombi=1` (G-series, J29: SOME/IP 0xB006 answers) or `kombi=0 <reason>`; one TCP connect, nothing sent |
| cluster family without CarPlay | `CPM_TEST=caps LD_PRELOAD=<plugin>/libcppip.so /bin/cat < /dev/null`: a clusterhud session of its own, which starts the service (it exits 60 s after its last session); it waits up to 10 s for the measured caps and prints `CAPS family=<f> source=<measured|profile|none> waited_ms=<n>`. Then read the state file |
| full HUD | `CPM_TEST=full LD_PRELOAD=<plugin>/libcppip.so /bin/cat < /dev/null`, ignition on; CarPlay need not be connected (its session starts the service): a test picture on the HUD for 20 s, a white frame "1" over the normal map box and yellow stripes "2" over the rest of clusterhud's extended box. Standard output: `FULLHUD shown <w> <h> <x> <y> nominal <w> <h>` and `FULLHUD done taken <n> refused <n>`, or `FULLHUD none <reason>` / `FULLHUD refused <error>`. Whether the HUD shows it whole depends on the cluster software: only the user can tell, so ask |

**The car's diagnostics** (read only, UDS ReadDataByIdentifier through the central gateway, the ZGW, by HSFZ):

- The gateway: over the ENET cable, the computer finds it by a UDP broadcast to port 6811 (an empty message with control 0x0011;
  the answer has `DIAGADR<n>BMWMAC<hex>BMWVIN<...>`: do not keep the vehicle identification number). Through the head unit (cable
  or Wi-Fi): an SSH-forwarded TCP connection to `169.254.21.3:6801`, the gateway's address on the head unit's side (unverified on a
  car: whether the head unit's sshd forwards there).
- A request is `[length u32 BE][0x0001][0xF4][<unit>][22 F1 01]`; the gateway acknowledges with control 0x0002, then passes the
  answer `[unit][0xF4][62 F1 01 <software list>]`. Answer its alive check (control 0x0012) with 0x0013. A `7F 22 78` is "pending".
- The software list (SVK): `[version][dependencies][count u16]`, then count entries `[process class][unit id u32][main][sub][patch]`
  (classes: 0x01 hardware, 0x05 coding data, 0x06 boot loader, 0x08 software).
- Units: the cluster 0x60, the head-up display 0x3D, the head unit 0x63. The cluster's software unit ids name its family (the
  table in `app/lib/zgw.js`, from HMIEmu's family registry). A HUD unit that answers is a HUD fitted; one that does not answer says
  nothing, as some HUDs are not a unit of their own.

## The menu for this car

`plugin/menu_rules.json` (format 1) lists rules `{ "rows": [component ids], "show_if": <fact> | {"any": [...]} | {"all": [...]}, "why" }`.
A rule hides its rows when its condition is false. A fact is true, false or not known; **not known counts as true**, so nothing is
hidden on a guess. The facts are declared in the file (`most`, `someip`, `hud`, `hud_pictures`, `cluster_pictures`, `pictures`,
`polygons`, `bmw_6wb_hud`, `full_hud`). An app finds them from clusterhud's state (measured), the cluster's software list (the
gateway), the KOMBI probe, a table per clusterhud family (clusterhud `docs/FAMILIES.md`), and the user's answers where none of these
tells (`full_hud` only from the user, after the test picture).

The app writes two files into `/var/opt/hmi/data/rw/carplaymenu` (each written as `.tmp`, then renamed):

- `menu_hide`: the component ids to hide, one per line; the plugin hides them when the HMI starts (at most 64). No file = every row.
- `car_profile`: `family=`, `source=`, `transport=` and one line per fact (`1`, `0`, or empty = not known).

Every install and update keeps both.

## First installation

Over the cable, with the computer half of the release's installer: `sh carplay-advanced.sh install --yes [--full|--hud]` (Windows:
`carplay-advanced.exe`). It hashes the HMI, scans it when the build is not known, keeps a copy of every file it changes on the
computer, and writes `install_record` on the unit. A phone cannot do this part.

## Update

Over the cable or the Wi-Fi, by the head unit alone:

1. `rm -rf /fs/sda1/opt/carplay-advanced-upload; mkdir -p /fs/sda1/opt/carplay-advanced-upload/CarPlayMenu`
2. Upload `carplay-advanced.sh` to `/fs/sda1/opt/carplay-advanced-upload/carplay-advanced.sh` and each file of `FILES` from `plugin/`
   to `/fs/sda1/opt/carplay-advanced-upload/CarPlayMenu/<file>`: `/bin/ksh -c 'cat > <path>'` with the bytes on standard input (the
   unit may have no `scp` or SFTP), then `/bin/cat <path>` and compare with the bytes sent.
3. `/bin/ksh /fs/sda1/opt/carplay-advanced-upload/carplay-advanced.sh update --payload /fs/sda1/opt/carplay-advanced-upload/CarPlayMenu`
   (`--dry-run` checks and changes nothing). It installs with the choices of `install_record` (mode, kind, HMI build, cluster
   choice), with the same plan, backups and rollback as an install. Its first line is `UPDATE: <old> -> <new> (...)`. Exit codes:
   - 0: done (a `SUCCESS: update completed. ...` line);
   - 1: failed or refused, rolled back (an `ERROR:` line);
   - 3: done, but a restart asked for with `--restart-hmi` was not confirmed;
   - 4: update not possible: no record (installed by a release without one), no plugin, the HMI build line changed since the last
     install (the head unit's software was updated), or a scanned build whose `build.tab` is gone. Install over the cable again.

   Match `SUCCESS:` and `ERROR:` at the start of any line, not only the last one (notes and rollback lines may follow), and go by the
   exit code.
4. `rm -rf /fs/sda1/opt/carplay-advanced-upload`
5. Write `menu_hide` and `car_profile` again, from the new release's rules.

Show every line of step 3 to the user.

## Restart

The plugin is loaded when the HMI starts. Upload `carplay-advanced.sh` and `plugin/libcpreboot.so` to the upload folder and run
`/bin/sh /fs/sda1/opt/carplay-advanced-upload/carplay-advanced.sh restart`. The unit goes down with the connection open: stop waiting
once a line has `rebooting the head unit`, or `Restarting the head unit (` and `OnOffDSICommander`.

## Wi-Fi keys

Not the plugin's (above): the installer app keeps them with its own SSH server.
