#!/bin/sh
# Builds carplay-advanced.exe (Windows, x86-64; Windows on ARM runs it emulated) at the top of the repository, next to
# carplay-advanced.sh and plugin/, and carplay-advanced-entrynav2.exe: the same program for the Entry Evo installer
# (carplay-advanced-entrynav2.sh, plugin/entrynav2/), with the name of its script linked in (main.go: scriptName).
# The build is reproducible: same Go version and go.sum, same file.
#   build.sh              both
#   build.sh nbtevo       carplay-advanced.exe only
#   build.sh entrynav2    carplay-advanced-entrynav2.exe only
set -eu
cd "$(dirname "$0")"
what=${1:-all}
sum_of() { (sha256sum "$1" 2>/dev/null || shasum -a 256 "$1") | cut -d' ' -f1; }
export GOOS=windows GOARCH=amd64 CGO_ENABLED=0
case $what in
  all|nbtevo)
    go build -trimpath -buildvcs=false -ldflags '-s -w -buildid=' -o ../../carplay-advanced.exe .
    echo "carplay-advanced.exe built ($(go env GOVERSION), $(wc -c < ../../carplay-advanced.exe | tr -d ' ') bytes)"
    # what the test (tests/test_installer.py, ExeBuildTest) rebuilds and compares with, when it has the same Go
    echo "$(go env GOVERSION) $(sum_of ../../carplay-advanced.exe)" > BUILT_WITH ;;
esac
case $what in
  all|entrynav2)
    go build -trimpath -buildvcs=false -ldflags '-s -w -buildid= -X main.scriptName=carplay-advanced-entrynav2.sh' \
        -o ../../carplay-advanced-entrynav2.exe .
    echo "carplay-advanced-entrynav2.exe built ($(go env GOVERSION), $(wc -c < ../../carplay-advanced-entrynav2.exe | tr -d ' ') bytes)"
    echo "$(go env GOVERSION) $(sum_of ../../carplay-advanced-entrynav2.exe)" > BUILT_WITH_ENTRYNAV2 ;;
  *) echo "build.sh: nbtevo, entrynav2 or nothing for both, not '$what'" >&2; exit 1 ;;
esac
