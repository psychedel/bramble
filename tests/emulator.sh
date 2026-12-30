#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# The tracker without the device: the aarch64 binary runs under qemu-user
# (binfmt), a script presses the buttons, the sound goes to a file and the
# pictures are saved. Checks that a new project can be built, heard and saved,
# and that leaving works whatever the sound output does.
#   tests/emulator.sh [BINARY]      (default: what build.sh leaves)
# KEEP=dir keeps the pictures as BMP files; ACCEPT=1 takes the pictures of this
# run as the known good ones.
GOLDEN=$(cd "$(dirname "$0")" && pwd)/pictures.txt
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
  ENTER ENTER NAV+RIGHT ENTER ENTER NAV+RIGHT key:Z key:C key:B key:M wait
  sum:phrase dump:1-phrase.bmp
  NAV+RIGHT! ENTER+RIGHT! ENTER+RIGHT! ENTER+RIGHT! wait sum:instrument dump:2-instrument.bmp
  page page page wait sum:instrument-wide NAV+LEFT wait sum:phrase-wide page
  NAV+LEFT NAV+LEFT wait sum:song PLAY wait wait dump:3-help-playing.bmp
  page wait dump:4-scope.bmp page wait dump:5-info.bmp page wait dump:6-wide.bmp
  NAV+RIGHT NAV+RIGHT wait dump:7-wide-phrase.bmp page PLAY wait quit" > log 2>&1
check "session ends by itself and saves" "$( [ $? -eq 0 ] && grep -q 'saved, bye' log && echo ok)"
check "seven pictures" "$( [ "$(ls *.bmp 2>/dev/null | wc -l)" -eq 7 ] && echo ok)"
# What the tracker draws while nothing plays must be exactly what it drew when
# somebody last looked at it and found it right (tests/pictures.txt).
grep '^picture ' log | cut -d' ' -f2,3 > pictures.now
if [ -n "${ACCEPT:-}" ]; then
  cp pictures.now "$GOLDEN"
  echo "      tests/pictures.txt rewritten: $(wc -l < pictures.now) pictures"
fi
if cmp -s pictures.now "$GOLDEN"; then
  check "the pictures are the known good ones ($(wc -l < pictures.now))" ok
else
  check "the pictures are the known good ones" no
  diff "$GOLDEN" pictures.now | sed 's/^/      /'
  echo "      look at them (KEEP=dir keeps the BMP files); if they are right, run with ACCEPT=1"
fi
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

# 3. Advance projects stay a subset: a project is the firmware's files and
#    nothing else (what is Bramble's own would be called bramble.*), and opening
#    one and leaving again does not change a byte of it.
cp -r sd sd.before
timeout 60 "$B" "$T/sd" - --audio none --fb none --input none --script "wait quit" > log 2>&1
check "opening a project and leaving changes nothing in it" "$(diff -r sd.before/projects sd/projects > /dev/null && echo ok)"
STRANGE=$(find sd/projects -mindepth 2 -maxdepth 2 ! -name autosave.dat ! -name ptsav.dat ! -name samples ! -name 'bramble.*' | head -3)
check "a project holds only the firmware's files${STRANGE:+ (found $STRANGE)}" "$( [ -z "$STRANGE" ] && echo ok)"

# 4. An autosave cut short by a power loss must not lock its project.
P=$(ls -A sd/projects | head -1); cp "sd/projects/$P/autosave.dat" whole.dat
for left in 0 500; do
  head -c $left whole.dat > "sd/projects/$P/autosave.dat"
  timeout 60 "$B" "$T/sd" "$P" --audio none --fb none --input none --script "wait quit" > log 2>&1
  check "a project opens although its autosave was cut to $left bytes" "$( [ $? -eq 0 ] && grep -q 'is broken' log && [ "$(stat -c %s "sd/projects/$P/bramble.autosave-broken")" = $left ] && echo ok)"
done

# 5. The key layout as a file.
"$B" --print-keys > keys.conf
printf 'A  page  as A\nalt+V  none\n' >> keys.conf
timeout 60 "$B" "$T/sd" - --audio none --fb none --input none --keys keys.conf --script "wait quit" > log 2>&1
check "a layout file is taken" "$( [ $? -eq 0 ] && grep -q 'keys from' log && echo ok)"
printf 'Q  fly\n' > bad.conf
timeout 60 "$B" "$T/sd" - --audio none --fb none --input none --keys bad.conf --script "quit" > log 2>&1
check "a layout file with a mistake is refused, with the line" "$( [ $? -eq 2 ] && grep -q 'line 1: unknown action fly' log && echo ok)"

if [ -n "${KEEP:-}" ]; then mkdir -p "$KEEP" && cp "$T"/*.bmp "$KEEP"/; fi
[ $FAILED -eq 0 ] && echo "all passed" || echo "SOME FAILED"
exit $FAILED
