#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# The tracker without the device: the aarch64 binary runs under qemu-user
# (binfmt), a script presses the buttons, the sound goes to a file and the
# pictures are saved. Checks that a new project can be built, heard and saved,
# and that leaving works whatever the sound output does.
#   tests/emulator.sh [BINARY]      (default: what build.sh leaves)
B=${1:-${BRAMBLE_WORK:-$HOME/.cache/bramble-build}/bramble}
T=$(mktemp -d /tmp/bramble-test.XXXXXX)
trap 'rm -rf "$T"' EXIT
FAILED=0
check() { if [ "$2" = ok ]; then echo "ok    $1"; else echo "FAIL  $1"; FAILED=1; fi; }
[ -x "$B" ] || { echo "no binary at $B"; exit 1; }

# 1. Chain, phrase, four notes, then straight to the instrument screen and three type changes
#    (this used to fail with "Not while playing"), play the song, turn the pane's pages.
mkdir -p "$T/sd" && cd "$T"
timeout 90 "$B" "$T/sd" - --audio file:out.raw --fb none --input none --script "
  ENTER ENTER NAV+RIGHT ENTER ENTER NAV+RIGHT key:Z key:C key:B key:M dump:1-phrase.bmp
  NAV+RIGHT! ENTER+RIGHT! ENTER+RIGHT! ENTER+RIGHT! wait dump:2-instrument.bmp
  NAV+LEFT NAV+LEFT NAV+LEFT PLAY wait wait dump:3-help-playing.bmp
  page wait dump:4-scope.bmp page wait dump:5-info.bmp page wait dump:6-wide.bmp
  NAV+RIGHT NAV+RIGHT wait dump:7-wide-phrase.bmp page PLAY wait quit" > log 2>&1
check "session ends by itself and saves" "$( [ $? -eq 0 ] && grep -q 'saved, bye' log && echo ok)"
check "seven pictures" "$( [ "$(ls *.bmp 2>/dev/null | wc -l)" -eq 7 ] && echo ok)"
check "the project file is written" "$( [ -n "$(find sd/projects -type f | head -1)" ] && echo ok)"
PEAK=$(od -An -v -t d2 -w2 out.raw | awk '{ a = $1 < 0 ? -$1 : $1; if (a > m) m = a } END { print m + 0 }')
check "the song is heard (peak $PEAK of 32767)" "$( [ "$PEAK" -gt 3000 ] && [ "$PEAK" -lt 32767 ] && echo ok)"

# 2. Leaving must save whatever the sound output does.
leave() {  # name, --audio value, longest time in seconds
  local s=$(date +%s)
  timeout 60 "$B" "$T/sd" - --audio "$2" --fb none --input none --script "PLAY wait wait quit" > log 2>&1
  local status=$?
  check "$1" "$( [ $status -eq 0 ] && grep -q 'saved, bye' log && [ $(( $(date +%s) - s )) -le "$3" ] && echo ok)"
}
leave "leaves with a player that never reads" "sleep 1000" 8
check "and that player is gone" "$(pgrep -f 'sleep 1000' > /dev/null || echo ok)"
leave "leaves with a player that dies at once" "exit 3" 7
leave "leaves with no sound card" "auto" 7
leave "leaves with a sound file it cannot write" "file:/nonexistent/x.raw" 7

if [ -n "${KEEP:-}" ]; then mkdir -p "$KEEP" && cp "$T"/*.bmp "$KEEP"/; fi
[ $FAILED -eq 0 ] && echo "all passed" || echo "SOME FAILED"
exit $FAILED
