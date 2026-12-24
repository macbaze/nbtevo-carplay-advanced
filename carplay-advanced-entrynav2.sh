#!/bin/sh
# carplay-advanced-entrynav2.sh - CarPlay directions in the HUD for EntryNav2 / Entry Evo head units, installed over SSH from a computer,
# step by step: every step says what it will do and waits for "y" before it changes anything. On macOS and Linux in a POSIX shell;
# on Windows through carplay-advanced-entrynav2.exe, which runs this script with its own tools (tools/winexe).
#
#   ./carplay-advanced-entrynav2.sh [--host 169.254.1.0] [--port 22] [--key <file>] [action]
#
# actions:  check        read-only: the unit, its Cinemo version, space, the files' loader check (nothing is changed)
#           install      check, backup, files on /opt/app/cisu, systemd's cgroup agent where the unit lacks it (asked for; from
#                        systemd-cgroups-agent next to this script), one systemd drop-in for CARPLAY on /, the settings menu in
#                        the HMI (asked for; a folder on /), restart (asked for)
#           status       what is installed, whether CARPLAY has the library loaded and the HMI the menu, the cgroup agent, the
#                        crash guards, the last log lines
#           disable      switch it off without touching /: a "disabled" file on /opt/app/cisu (CARPLAY then runs untouched)
#           enable       remove that file
#           reset-guard  leave the crash guards' safe modes (after 3 CARPLAY starts that ended within 60 s; after 3 starts of
#                        the HMI in a row that came back inside 4 minutes with the menu)
#           uninstall    backup, remove the drop-in and the menu (/ rw only for that), remove our folders, restart
#           restore <BACKUP/...>  put back exactly what a backup holds (our folders, the drop-in folder and the menu folder as
#                        they were)
#
# What is on the head unit afterwards (nothing else is touched):
#   /opt/app/cisu/carplay-advanced/   librghook-cinemo.so, version, cfg/ (the menu's switch files), state/ (crash guard),
#                                     .installed-by-carplay-advanced
#   /opt/app/cisu/clusterhud/         the clusterhud service (libclusterhud-svc.so, version, prefs/ state/ users/), the same marker
#   /etc/systemd/system/CARPLAY.service.d/50-carplay-advanced.conf   LD_PRELOAD of the library into CARPLAY: the only file on the
#                                     read-only system. If the library is missing, CARPLAY starts as before (the loader skips it); a
#                                     firmware update that replaces / simply drops the drop-in.
#   /opt/hmi/data/ro/Plugins/CarPlayMenu/   the settings menu (libCarPlayMenu.so, CarPlayMenu.xml, .manifest, the text and image
#                                     databases): a plugin app HmiMain3D loads at its start, the row "CarPlay Advanced Settings" in
#                                     the Media menu. Only when asked for at the install; on the read-only system too.
#   /lib/systemd/systemd-cgroups-agent   systemd's own file where the firmware's root lacks it (asked for at the install): without
#                                     it an ssh session can make the head unit restart itself. It stays at 'uninstall'.
# Backups: before any change, a copy of everything the run may change (our folders, the CARPLAY drop-in folder, the menu folder) and
# the unit's identity (version, hashes of the CARPLAY unit, program and Cinemo, mounts) goes to BACKUP/<time>-<action>-before/ next to this script (backup.tar + manifest.txt).
#
# The cgroup agent of systemd, where the cgroup mount looks for it (its release_agent= option). Both firmware trains lack the file in
# the root they run: without it a unit whose cgroup is not empty when its main process ends waits 90 s and FAILS - an ssh session's
# unit too - and ResetManager restarts the whole head unit 256 s after any failed unit. The file is in the unit's own bootloader
# layer and is not carried here: a copy next to this script as systemd-cgroups-agent is put back by 'install' (asked for).
# Restarts are "sync; reboot -f": a plain reboot can stop half way on these units (black screen until the power is cycled).

# The root password is asked for by ssh (it is not part of this project). Car parked, ignition on, for the whole run. If the run stops
# while / is writable, restarting the head unit puts it back to read-only.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
PLUGIN=$HERE/plugin/entrynav2
LOCAL_BACKUPS=$HERE/BACKUP
HOST=169.254.1.0
PORT=22
KEY=
ACTION=install
RESTORE_FROM=

CP_HOME=/opt/app/cisu/carplay-advanced
CHS_HOME=/opt/app/cisu/clusterhud
DROPIN_DIR=/etc/systemd/system/CARPLAY.service.d
DROPIN=$DROPIN_DIR/50-carplay-advanced.conf
UNIT=/etc/systemd/system/CARPLAY.service
MARK=.installed-by-carplay-advanced
TMP=/tmp/carplay-advanced-entrynav2
CINEMO=/usr/local/lib/cinemo
FILES_CP="librghook-cinemo.so"
FILES_CHS="libclusterhud-svc.so clusterhud.version libchs-tool.so"   # the tool: the service's test pictures and caps (the kits' hudtest)
AGENT=/lib/systemd/systemd-cgroups-agent
AGENT_FILE=$HERE/systemd-cgroups-agent   # a copy of it next to this script (md5 $AGENT_MD5): 'install' puts it back where it is missing
AGENT_MD5=fe1ab8041d24adade73edcd2c7b5d465
# the settings menu (a plugin app of the HMI): where the HMI looks for plugin apps on this unit (its -ro folder + /Plugins), as the
# EntryNav2-Android-Auto project installs its app; new folders only, on the read-only system
MENU_DIR=/opt/hmi/data/ro/Plugins/CarPlayMenu
MENU_LIB=libCarPlayMenu.so
FILES_MENU="$MENU_LIB CarPlayMenu.xml CarPlayMenu.manifest CarPlayMenu_ALL_Texts.zip CarPlayMenu_ALL_Images.zip"
MENU_GUARD=/var/local/data/carplaymenu/guard  # the menu's crash guard (the HMI starts that loaded it, as seconds since boot)
MENU_OK=0                                     # 1: the menu's files passed the loader check on this unit (this run)

# The Cinemo builds the library was written for (its struct layouts and vtable slots come from them). md5 of libNmeSDK.so,
# libNmeBaseClasses.so, cinemo/libNmeVfs.so, then the firmware. Both builds checked by disassembly to have the same layouts.
supported_table() {
  cat <<'EOF'
3cc92a08acce7a655df2ad0e198bc741 26917fa5d40d78ed178361a5a83c8d6d 072fae65d6c89049b0bfa71c2394255d 002_079_004
5af2efd7f644cf024d5db2e5745a8dcd 9d90c0e3578e12c9348ba491bf66e579 7daa75f36cbf502d7888c5a9e5af30e4 2021-11_(stamp_202111011321)
EOF
}

say() { printf '%s\n' "$*"; }
step() { printf '\n== %s\n' "$*"; }
ok() { printf '   ok: %s\n' "$*"; }
note() { printf '   note: %s\n' "$*"; }
die() { printf '\nSTOPPED: %s\n' "$*" >&2; cleanup; exit 1; }
ask() { # ask "<question>": yes only for y / yes. CPA_TEST_ANSWERS: the answers in order, e.g. "yyn" (the tests; and a run that
        # must not ask, as through carplay-advanced-entrynav2.exe from a script): no question once they are used up. The first
        # character is taken by the shell itself: the exe's printf has no %.1s
  printf '\n   %s [y/N] ' "$1"
  if [ "${CPA_TEST_ANSWERS+set}" = set ]; then
    a=${CPA_TEST_ANSWERS%"${CPA_TEST_ANSWERS#?}"}; CPA_TEST_ANSWERS=${CPA_TEST_ANSWERS#?}; a=${a:-n}; echo "$a"
  else
    read -r a </dev/tty || a=
  fi
  case "$a" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac
}

WORK=$(mktemp -d "${TMPDIR:-/tmp}/cpa-entrynav2.XXXXXX") || exit 1
SOCK=$WORK/ssh.sock
cleanup() {
  [ -S "$SOCK" ] && ssh -S "$SOCK" -O exit x >/dev/null 2>&1
  rm -rf "$WORK"
}
trap 'cleanup' EXIT
trap 'printf "\nInterrupted.\n"; exit 130' INT TERM

usage() { awk 'NR > 1 && /^set -u/ {exit} NR > 1 {sub(/^# ?/, ""); print}' "$0"; exit "${1:-0}"; }
file_md5() { ( md5sum < "$1" 2>/dev/null || md5 -r "$1" ) | awk '{print $1}'; }   # Linux and the unit, macOS (md5)
while [ $# -gt 0 ]; do
  case "$1" in
    --host) HOST=${2:?}; shift ;;
    --port) PORT=${2:?}; shift ;;
    --key) KEY=${2:?}; shift ;;
    -h|--help) usage 0 ;;
    check|install|status|disable|enable|reset-guard|uninstall) ACTION=$1 ;;
    restore) ACTION=restore; RESTORE_FROM=${2:-}; shift ;;
    *) say "unknown: $1"; usage 1 ;;
  esac
  shift
done

# ---- the connection: one login (the password once), every command and file over it -------------------------------------------------
connect() {
  step "Connecting to root@$HOST (port $PORT)"
  # shellcheck disable=SC2086
  ssh -o ControlMaster=yes -o ControlPath="$SOCK" -o ControlPersist=900 -o ConnectTimeout=15 -o HostKeyAlgorithms=+ssh-rsa \
      -o StrictHostKeyChecking=accept-new ${CPA_SSH_OPTS:-} -p "$PORT" ${KEY:+-i "$KEY"} -fN "root@$HOST" \
    || die "no SSH login to root@$HOST. Check the ENET cable, the address (--host) and the root password."
  rsh true || die "the SSH connection does not run commands"
  ok "logged in"
}
rsh() { ssh -S "$SOCK" -p "$PORT" "root@$HOST" "$@"; }
put() { rsh "cat > '$2'" < "$1"; } # put <local file> <unit path>

root_is_ro() { rsh "awk '\$2==\"/\" {last=\$4} END {print last}' /proc/mounts | grep -q '^ro'"; } # / is listed twice (rootfs, then /dev/root): the last line is the one in force
rw_root() { # / writable, only for the few commands that need it
  rsh "mount -o remount,rw /" || die "/ could not be made writable; nothing on / was changed"
  ok "/ writable"
}
ro_root() {
  rsh "sync; mount -o remount,ro /" 2>/dev/null
  if root_is_ro; then ok "/ read-only again"; else
    note "/ is still writable (a program keeps a file open). Restart the head unit: it comes back read-only."
  fi
}

# ---- check (read-only) ---------------------------------------------------------------------------------------------------------------
LOCAL_OK=
local_files() {
  [ -n "$LOCAL_OK" ] && return 0
  for f in $FILES_CP $FILES_CHS $FILES_MENU; do [ -s "$PLUGIN/$f" ] || die "missing $PLUGIN/$f (./build.sh entrynav2 builds them)"; done
  LOCAL_OK=1
}
VERSION_LINE=
check_unit() {
  step "Step 1 - checking the head unit (nothing is changed)"
  VERSION_LINE=$(rsh "head -n 1 /etc/version" 2>/dev/null)
  say "   firmware stamp (/etc/version): ${VERSION_LINE:-?}"
  [ "$(rsh 'uname -m')" = armv7l ] || die "not an ARMv7 Linux head unit: this is for EntryNav2 / Entry Evo only"
  rsh "[ -f $UNIT ] && [ -x /usr/local/bin/CARPLAY ] && [ -d $CINEMO ]" \
    || die "no CARPLAY service or no Cinemo here: not an EntryNav2 head unit with CarPlay"
  ok "EntryNav2 with Cinemo CarPlay"
  sums=$(rsh "md5sum $CINEMO/libNmeSDK.so $CINEMO/libNmeBaseClasses.so $CINEMO/cinemo/libNmeVfs.so" | awk '{print $1}' | tr '\n' ' ')
  set -- $sums
  [ $# -eq 3 ] || die "could not read the Cinemo libraries"
  build=$(supported_table | awk -v a="$1" -v b="$2" -v c="$3" '$1==a && $2==b && $3==c {print $4}')
  if [ -z "$build" ]; then
    say "   Cinemo here: $1 $2 $3"
    die "this Cinemo build is not one the library was written for (its layouts would not match: CARPLAY could crash). Nothing was
changed. Please open an issue with the line above and the firmware stamp."
  fi
  ok "Cinemo of firmware $build (supported)"
  free_cisu=$(rsh "df -k /opt/app/cisu | awk 'NR==2 {print \$4}'")
  [ "${free_cisu:-0}" -gt 2048 ] || die "less than 2 MB free on /opt/app/cisu"
  ok "$free_cisu KB free on /opt/app/cisu"
  if root_is_ro; then ok "/ is read-only (as it should be)"; else note "/ is writable now (an earlier run?): it will be set back"; fi
  if rsh "[ -f $CP_HOME/$MARK ]"; then note "installed already: $(rsh "cat $CP_HOME/version 2>/dev/null") (this run replaces it)"; fi
  if rsh "[ -d $CHS_HOME ] && [ ! -f $CHS_HOME/$MARK ]"; then
    note "$CHS_HOME exists and was not installed by this script (another app's clusterhud): it is kept and backed up"
  fi
  rsh "[ -f $DROPIN ]" && note "the CARPLAY drop-in is there already"
  others=$(rsh "ls $DROPIN_DIR 2>/dev/null | grep -v '^50-carplay-advanced.conf\$'")
  [ -n "$others" ] && note "other drop-ins for CARPLAY (kept as they are): $others"
  rsh "pidof CARPLAY >/dev/null" && ok "CARPLAY is running" || note "CARPLAY is not running now"
  agent_state
}

# systemd's cgroup agent: what keeps an ssh session that leaves a process behind from failing as a unit (see the top of this file)
agent_state() {
  if rsh "[ -x $AGENT ]"; then ok "systemd's cgroup agent is in place ($AGENT)"; return 0; fi
  note "MISSING: $AGENT. Without it an ssh session that leaves a process behind fails as a unit 90 s later, and ResetManager"
  note "restarts the head unit 256 s after any failed unit. 'install' puts the file back from systemd-cgroups-agent next to this script"
  [ -f "$AGENT_FILE" ] || note "(there is no systemd-cgroups-agent next to this script yet: nothing could be put back)"
  return 1
}
upload_and_test() {
  local_files
  step "Step 2 - copying the files to the head unit's memory ($TMP, RAM) and testing them there (nothing is installed)"
  rsh "rm -rf $TMP && mkdir -p $TMP" || die "cannot write to /tmp"
  for f in $FILES_CP $FILES_CHS $FILES_MENU; do put "$PLUGIN/$f" "$TMP/$f" || die "copy of $f failed"; done
  ( cd "$PLUGIN" && md5sum $FILES_CP $FILES_CHS $FILES_MENU 2>/dev/null || md5 -r $FILES_CP $FILES_CHS $FILES_MENU ) | awk '{print $1"  "$2}' > "$WORK/MD5SUMS"
  put "$WORK/MD5SUMS" "$TMP/MD5SUMS"
  rsh "cd $TMP && md5sum -c MD5SUMS" >/dev/null || die "the copies on the head unit differ from the files here"
  ok "copied and read back"
  # the unit's own loader: every library and every name the files need must exist here (nothing runs)
  bad=$(rsh "cd $TMP; for f in $FILES_CP $FILES_CHS; do case \$f in *.so) LD_TRACE_LOADED_OBJECTS=1 LD_WARN=yes LD_BIND_NOW=yes \
LD_LIBRARY_PATH=/usr/local/lib:/usr/lib:/lib /lib/ld-linux-armhf.so.3 ./\$f 2>&1 | grep -E 'not found|undefined symbol' ;; esac; done")
  [ -z "$bad" ] || die "the head unit's loader misses something the files need (nothing was installed):
$bad"
  ok "the unit's loader finds every library and name"
  # loaded into a harmless program: the constructor runs outside CARPLAY (no hook acts there)
  rsh "RGCINEMO_HOME=$TMP/home RGHOOK_LOG=$TMP/test.log RGHOOK_PPS=$TMP/test.rg LD_PRELOAD=$TMP/librghook-cinemo.so /bin/true" \
    || die "the library does not load cleanly here" # (its own log: the one in /dev/shm belongs to CARPLAY's user)
  ok "the library loads and unloads cleanly"
  # the menu: the unit's loader against the HMI's libraries too (the plugin leaves the HMI framework's names to the HMI, which has
  # them loaded). It is not loaded into anything here, and a miss is no reason to stop: the menu is left out of this install
  bad=$(rsh "cd $TMP; LD_TRACE_LOADED_OBJECTS=1 LD_WARN=yes LD_BIND_NOW=yes LD_LIBRARY_PATH=/opt/hmi/lib:/usr/local/lib:/usr/lib:/lib \
    /lib/ld-linux-armhf.so.3 ./$MENU_LIB 2>&1 | grep -E 'not found|undefined symbol'")
  if [ -z "$bad" ]; then MENU_OK=1; ok "the menu plugin: the unit's loader finds every library and name (the HMI's included)"; else
    MENU_OK=0; note "the menu is left out of this install: the unit's loader misses something the plugin needs:"
    printf '%s\n' "$bad" | sed 's/^/     /'
  fi
}

# ---- backup ----------------------------------------------------------------------------------------------------------------------------
BACKUP_DIR=
backup() { # backup <action>
  step "Backup - a copy of everything this run may change, to this computer"
  BACKUP_DIR=$LOCAL_BACKUPS/$(date +%Y%m%d-%H%M%S)-$1-before
  mkdir -p "$BACKUP_DIR" || die "cannot create $BACKUP_DIR"
  paths=$(rsh "for p in $CP_HOME $CHS_HOME $DROPIN_DIR $MENU_DIR; do [ -e \$p ] && echo \$p; done" | tr '\n' ' ')
  {
    echo "carplay-advanced-entrynav2 backup, $(date), action $1, host $HOST"
    echo "firmware stamp: $(rsh 'head -n 1 /etc/version')"
    echo "kernel: $(rsh 'uname -a')"
    echo "--- md5 (CARPLAY unit and program, Cinemo; never changed by this script)"
    rsh "md5sum $UNIT /opt/app/usr/MediaPlayer/bin/CARPLAY $CINEMO/libNmeSDK.so $CINEMO/libNmeBaseClasses.so $CINEMO/cinemo/libNmeVfs.so"
    echo "--- mounts"
    rsh "cat /proc/mounts"
    echo "--- saved paths (backup.tar): ${paths:-none}"
  } > "$BACKUP_DIR/manifest.txt" 2>&1
  if [ -n "$paths" ]; then
    rsh "cd / && tar -cf - $(echo $paths | sed 's#^/##; s# /# #g')" > "$BACKUP_DIR/backup.tar" || die "the backup could not be read; nothing was changed"
    tar -tf "$BACKUP_DIR/backup.tar" > "$BACKUP_DIR/files.txt" 2>/dev/null || die "the backup is not readable here; nothing was changed"
    ok "BACKUP/${BACKUP_DIR##*/}: $(wc -l < "$BACKUP_DIR/files.txt" | tr -d ' ') entries of $paths"
  else
    ok "BACKUP/${BACKUP_DIR##*/}: nothing of ours there yet (manifest.txt only)"
  fi
}

# ---- the changes ---------------------------------------------------------------------------------------------------------------------
install_files() {
  step "Step 3 - files on /opt/app/cisu (the persistent partition; / is not touched)"
  say "   $CP_HOME: $FILES_CP, version, cfg/, state/ (crash guard)"
  say "   $CHS_HOME: $FILES_CHS, prefs/ state/ users/ (writable by the carplay user)"
  ask "Write these files?" || die "nothing was installed (the backup stays in BACKUP/${BACKUP_DIR##*/})"
  # the installed version: what the build wrote next to the files (plugin/entrynav2/version: this repository's describe), else
  # git's describe of this folder, else "unknown" (the Windows exe has no git: there the file is what counts)
  ver=$(cat "$PLUGIN/version" 2>/dev/null)
  [ -n "$ver" ] || ver=$(git -C "$HERE" describe --tags --always 2>/dev/null || echo unknown)
  rsh "set -e
    mkdir -p $CP_HOME/cfg $CP_HOME/state $CHS_HOME/prefs $CHS_HOME/state $CHS_HOME/users
    for f in $FILES_CP; do cp $TMP/\$f $CP_HOME/.\$f.new; done
    for f in $FILES_CHS; do cp $TMP/\$f $CHS_HOME/.\$f.new; done
    sync
    cd $CP_HOME; for f in $FILES_CP; do [ \"\$(md5sum < .\$f.new)\" = \"\$(md5sum < $TMP/\$f)\" ]; done
    cd $CHS_HOME; for f in $FILES_CHS; do [ \"\$(md5sum < .\$f.new)\" = \"\$(md5sum < $TMP/\$f)\" ]; done
    cd $CP_HOME; for f in $FILES_CP; do mv -f .\$f.new \$f; chmod 755 \$f; done
    cd $CHS_HOME; for f in $FILES_CHS; do mv -f .\$f.new \$f; done; chmod 755 libclusterhud-svc.so libchs-tool.so
    chmod 755 $CP_HOME $CP_HOME/cfg $CHS_HOME
    chmod 777 $CP_HOME/state $CHS_HOME/prefs $CHS_HOME/state $CHS_HOME/users
    rm -f $CP_HOME/state/guard
    echo '$ver' > $CP_HOME/version
    touch $CP_HOME/$MARK
    [ -f $CHS_HOME/version ] || cp $CHS_HOME/clusterhud.version $CHS_HOME/version
    [ -e $CHS_HOME/$MARK ] || touch $CHS_HOME/$MARK
    sync" || die "writing the files failed: run 'status', or 'restore BACKUP/${BACKUP_DIR##*/}' to go back"
  rsh "cd $TMP && for f in $FILES_CP; do [ \"\$(md5sum < $CP_HOME/\$f)\" = \"\$(md5sum < \$f)\" ] || exit 1; done;
       for f in $FILES_CHS; do [ \"\$(md5sum < $CHS_HOME/\$f)\" = \"\$(md5sum < \$f)\" ] || exit 1; done" \
    || die "a file read back from /opt/app/cisu differs: run 'restore BACKUP/${BACKUP_DIR##*/}'"
  ok "written, read back, in place (version $ver)"
}
install_agent() {
  if rsh "[ -x $AGENT ]"; then ok "systemd's cgroup agent is in place already"; return 0; fi
  step "Step 4 - systemd's cgroup agent, missing on this unit"
  if [ ! -f "$AGENT_FILE" ]; then
    note "nothing done: $AGENT is missing and there is no systemd-cgroups-agent next to this script."
    note "Without the file an ssh session that leaves a process behind fails as a unit 90 s later, and ResetManager restarts"
    note "the head unit 256 s after any failed unit. Put a copy of the unit's own file next to this script (md5 $AGENT_MD5)"
    note "and install again; the rest is not affected."
    return 0
  fi
  [ "$(file_md5 "$AGENT_FILE")" = "$AGENT_MD5" ] \
    || die "systemd-cgroups-agent next to this script is not the file this script knows (md5 $AGENT_MD5): nothing was changed. Nothing of it was installed"
  say "   $AGENT, from systemd-cgroups-agent next to this script: the unit's own file, which the root of both firmware trains lacks."
  say "   / is made writable only for this file, then read-only again. It takes effect at once; a restart is not needed for it."
  ask "Put it back?" || { note "skipped: $AGENT stays missing"; return 0; }
  put "$AGENT_FILE" "$TMP/systemd-cgroups-agent"
  was_ro=0; root_is_ro && was_ro=1
  [ $was_ro = 1 ] && rw_root
  rsh "mkdir -p /lib/systemd; cp $TMP/systemd-cgroups-agent $AGENT.new && chmod 755 $AGENT.new && sync && mv -f $AGENT.new $AGENT && sync" \
    || { ro_root; die "the agent could not be written (the files on /opt/app/cisu stay; 'uninstall' removes them)"; }
  ro_root
  rsh "[ \"\$(md5sum < $AGENT)\" = \"\$(md5sum < $TMP/systemd-cgroups-agent)\" ]" || die "the agent read back differs: remove $AGENT by hand"
  ok "agent in place, read back"
}

install_dropin() {
  step "Step 5 - the one change to the read-only system: a drop-in that preloads the library into CARPLAY"
  say "   $DROPIN:"
  dropin_text | sed 's/^/     /'
  say "   / is made writable only for this file, then read-only again. CARPLAY itself is not changed."
  ask "Write the drop-in?" || { note "skipped: the files are on /opt/app/cisu but CARPLAY will not load them"; return 1; }
  dropin_text > "$WORK/dropin"
  put "$WORK/dropin" "$TMP/dropin.conf"
  was_ro=0; root_is_ro && was_ro=1
  [ $was_ro = 1 ] && rw_root
  rsh "mkdir -p $DROPIN_DIR && cp $TMP/dropin.conf $DROPIN.new && sync && mv -f $DROPIN.new $DROPIN && sync" \
    || { ro_root; die "the drop-in could not be written (the files on /opt/app/cisu stay; 'uninstall' removes them)"; }
  ro_root
  rsh "cmp -s $TMP/dropin.conf $DROPIN" || die "the drop-in read back differs"
  rsh "systemctl daemon-reload" || note "systemctl daemon-reload failed: the restart will read it"
  rsh "systemctl show CARPLAY.service -p Environment | grep -q librghook-cinemo" && ok "systemd has the preload for CARPLAY" \
    || note "systemd does not show the preload yet (it will after the restart)"
}
install_menu() {
  [ $MENU_OK = 1 ] || return 0
  step "Step 6 - the settings menu in the HMI (optional)"
  say "   $MENU_DIR: $FILES_MENU"
  say "   The row \"CarPlay Advanced Settings\" in the Media menu, with: CarPlay directions in the HUD (on / off); Arrow style (fill,"
  say "   blink, the effect colour); Car and HUD type; Tester options (the clusterhud service's MOST switches); the car's position"
  say "   to the phone; a test route. The HMI loads the app when it starts. / is made writable only for this folder, then"
  say "   read-only again. Should the HMI not come up with it three times in a row, the app stays out by itself from then on"
  say "   (remove $MENU_GUARD to let it in again; 'uninstall' always removes the folder)."
  ask "Install the menu?" || { note "no menu (the directions work without it: the same switches are files in $CP_HOME/cfg)"; return 0; }
  was_ro=0; root_is_ro && was_ro=1
  [ $was_ro = 1 ] && rw_root
  rsh "set -e
    mkdir -p $MENU_DIR
    for f in $FILES_MENU; do cp $TMP/\$f $MENU_DIR/.\$f.new; done
    sync
    cd $MENU_DIR; for f in $FILES_MENU; do cmp -s .\$f.new $TMP/\$f; done
    for f in $FILES_MENU; do mv -f .\$f.new \$f; done
    chmod 755 $MENU_DIR $MENU_LIB; chmod 644 CarPlayMenu.xml CarPlayMenu.manifest CarPlayMenu_ALL_Texts.zip CarPlayMenu_ALL_Images.zip
    touch $MARK; sync; rm -rf /var/local/data/carplaymenu" \
    || { ro_root; die "the menu's folder could not be written (the rest stays installed; 'uninstall' removes it)"; }
  ro_root
  rsh "cd $TMP && for f in $FILES_MENU; do cmp -s \$f $MENU_DIR/\$f || exit 1; done" \
    || die "a menu file read back from /opt/hmi differs: run 'status', or 'restore BACKUP/${BACKUP_DIR##*/}'"
  ok "menu in place, read back"
}
dropin_text() {
  cat <<EOF
# CarPlay Advanced (EntryNav2): CarPlay directions in the HUD. Remove this file (and run systemctl daemon-reload) to switch it off;
# or create $CP_HOME/disabled, which needs no change to /.
[Service]
Environment="LD_PRELOAD=$CP_HOME/librghook-cinemo.so" "RGCINEMO_HOME=$CP_HOME"
EOF
}
restart_unit() { # sync; reboot -f: the only restart that never stops half way on these units (a plain reboot did, 2026-11-22).
  # Run in the foreground: everything a session started dies with it on these units (systemd), and the Windows exe closes its
  # connection the moment the script ends - a restart left to a background process would be killed before it ran. The command
  # does not return: the connection ends with the unit (the error of that is not an error here).
  rsh "$1; sync; reboot -f" >/dev/null 2>&1
}

restart_offer() {
  step "Restart"
  say "   CARPLAY reads the drop-in when it starts, the HMI loads the menu when it starts. A restart of the head unit is the clean way"
  say "   (about a minute)."
  if ask "Restart the head unit now?"; then
    restart_unit "rm -rf $TMP"; ok "restarting; run '$0 status' once iDrive is back"
  else
    rsh "rm -rf $TMP"; note "not restarted: CarPlay directions start with the next start of the head unit"
  fi
}

# ---- actions ---------------------------------------------------------------------------------------------------------------------------
do_check() { local_files; connect; check_unit; upload_and_test; rsh "rm -rf $TMP"; step "Check done: nothing was changed"; }
do_install() {
  local_files; connect; check_unit; upload_and_test
  ask "Checks passed. Make a backup and install?" || { rsh "rm -rf $TMP"; step "Nothing was changed"; exit 0; }
  backup install
  install_files
  install_agent
  if install_dropin; then install_menu; restart_offer; else rsh "rm -rf $TMP"; fi
  step "Done"
  say "   backup: BACKUP/${BACKUP_DIR##*/}   switch off without /: $0 disable   remove: $0 uninstall"
}
do_status() {
  connect
  step "Status"
  rsh "
    echo \"   installed: \$( [ -f $CP_HOME/$MARK ] && cat $CP_HOME/version || echo no )\"
    echo \"   clusterhud: \$(cat $CHS_HOME/version 2>/dev/null || echo none)\"
    echo \"   drop-in: \$( [ -f $DROPIN ] && echo present || echo absent )\"
    echo \"   switched off (disabled file): \$( [ -f $CP_HOME/disabled ] && echo yes || echo no )\"
    echo \"   crash guard: \$(cat $CP_HOME/state/guard 2>/dev/null || echo 'no record') (pending strikes; 3 strikes = safe mode)\"
    p=\$(pidof CARPLAY); echo \"   CARPLAY: \${p:-not running}\"
    [ -n \"\$p\" ] && { grep -q librghook-cinemo /proc/\$p/maps && echo '   library loaded in CARPLAY: yes' || echo '   library loaded in CARPLAY: no'; }
    echo \"   menu: \$( [ -d $MENU_DIR ] && echo installed || echo no )   switch files in cfg: \$(ls $CP_HOME/cfg 2>/dev/null | tr '\n' ' ')\"
    h=\$(pidof HmiMain3D); echo \"   HmiMain3D: \${h:-not running}\"
    [ -n \"\$h\" ] && { grep -q libCarPlayMenu /proc/\$h/maps && echo '   menu loaded in the HMI: yes' || echo '   menu loaded in the HMI: no'; }
    echo \"   menu crash guard: \$(tr '\n' ' ' 2>/dev/null < $MENU_GUARD) (seconds since boot of the HMI starts that loaded it)\"
    echo \"   / mounted: \$(awk '\$2==\"/\" {last=\$4} END {print last}' /proc/mounts | cut -d, -f1)\"
    echo \"   cgroup agent: \$( [ -x $AGENT ] && echo present || echo 'MISSING (an ssh session that leaves a process behind fails as a unit; the unit restarts itself 256 s after any failed unit)')\"
    echo \"   failed units: \$(systemctl list-units --state=failed --no-pager --no-legend 2>/dev/null | grep -c .) (a restart clears them)\"
    echo '   last log lines (/dev/shm/carplay-advanced-rghook.log):'
    tail -n 12 /dev/shm/carplay-advanced-rghook.log 2>/dev/null | sed 's/^/     /'
    echo '   last menu log lines (/dev/shm/carplaymenu.log):'
    tail -n 8 /dev/shm/carplaymenu.log 2>/dev/null | sed 's/^/     /'
    true"
}
do_disable() {
  connect; rsh "[ -f $CP_HOME/$MARK ]" || die "not installed here"
  rsh "touch $CP_HOME/disabled && sync" && ok "switched off: CARPLAY runs untouched from its next start (/ unchanged)"
}
do_enable() {
  connect; rsh "rm -f $CP_HOME/disabled && sync" && ok "switched on again from CARPLAY's next start"
}
do_reset_guard() {
  connect; rsh "rm -f $CP_HOME/state/guard; rm -rf /var/local/data/carplaymenu; sync" \
    && ok "crash guards reset: the hooks are active again from CARPLAY's next start, the menu is taken in at the HMI's next start"
}
do_uninstall() {
  connect
  rsh "[ -f $CP_HOME/$MARK ] || [ -f $DROPIN ] || [ -d $MENU_DIR ]" || die "nothing of this project is installed here"
  backup uninstall
  step "Uninstall"
  say "   removes $DROPIN and, if this script installed it, the menu's folder $MENU_DIR (/ writable only for that), then $CP_HOME"
  say "   and, if this script installed it and no other app marked it, $CHS_HOME. systemd's cgroup agent ($AGENT) stays: it is the"
  say "   unit's own file, and without it an ssh session can restart the head unit"
  ask "Uninstall?" || { step "Nothing was changed"; exit 0; }
  if rsh "[ -f $DROPIN ]"; then
    was_ro=0; root_is_ro && was_ro=1
    [ $was_ro = 1 ] && rw_root
    rsh "rm -f $DROPIN; rmdir $DROPIN_DIR 2>/dev/null; sync" || note "the drop-in could not be removed"
    ro_root
    rsh "systemctl daemon-reload" >/dev/null 2>&1
    ok "drop-in removed"
  fi
  if rsh "[ -f $MENU_DIR/$MARK ]"; then
    was_ro=0; root_is_ro && was_ro=1
    [ $was_ro = 1 ] && rw_root
    rsh "rm -rf $MENU_DIR; rmdir ${MENU_DIR%/*} 2>/dev/null; sync" && ok "menu removed" || note "the menu's folder could not be removed"
    ro_root
  fi
  rsh "rm -rf /var/local/data/carplaymenu"
  rsh "rm -rf $CP_HOME && sync" && ok "$CP_HOME removed"
  if rsh "[ -f $CHS_HOME/$MARK ]"; then rsh "rm -rf $CHS_HOME && sync" && ok "$CHS_HOME removed"; fi
  if ask "Restart the head unit now (CARPLAY still has the library loaded until then)?"; then
    restart_unit "true"; ok "restarting"
  fi
  say "   backup: BACKUP/${BACKUP_DIR##*/}"
}
do_restore() {
  [ -n "$RESTORE_FROM" ] && [ -f "$RESTORE_FROM/manifest.txt" ] || die "restore needs a backup folder (BACKUP/<time>-...-before)"
  if [ ! -f "$RESTORE_FROM/backup.tar" ]; then # taken before anything of ours was there: going back to it is the uninstall
    say "This backup was taken before anything of this project was on the head unit: restoring it means uninstalling."
    do_uninstall
    return
  fi
  connect
  step "Restore from ${RESTORE_FROM}"
  say "   puts back exactly what it holds: $(grep '^--- saved paths' "$RESTORE_FROM/manifest.txt" | sed 's/.*: //')"
  say "   our folders, the drop-in folder and the menu folder are emptied first; anything else is not touched"
  ask "Restore?" || { step "Nothing was changed"; exit 0; }
  backup restore
  put "$RESTORE_FROM/backup.tar" /tmp/cpa-restore.tar || die "copy of the backup failed"
  # the archive holds only our two folders and the drop-in folder (backup()): it is unpacked whole, with / writable for that moment
  rsh "rm -rf $CP_HOME; [ -f $CHS_HOME/$MARK ] && rm -rf $CHS_HOME; true"
  was_ro=0; root_is_ro && was_ro=1
  [ $was_ro = 1 ] && rw_root
  rsh "[ ! -f $MENU_DIR/$MARK ] || rm -rf $MENU_DIR; rm -rf $DROPIN_DIR; cd / && tar -xf /tmp/cpa-restore.tar && sync" || note "unpacking reported an error: check with 'status'"
  ro_root
  rsh "rm -f /tmp/cpa-restore.tar; systemctl daemon-reload" >/dev/null 2>&1
  ok "restored; restart the head unit for CARPLAY to start as it was"
}

case $ACTION in
  check) do_check ;;
  install) do_install ;;
  status) do_status ;;
  disable) do_disable ;;
  enable) do_enable ;;
  reset-guard) do_reset_guard ;;
  uninstall) do_uninstall ;;
  restore) do_restore ;;
esac
