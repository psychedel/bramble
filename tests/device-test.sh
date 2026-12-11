#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Self-test of bramble on the device, no keyboard and no sound card needed: key events are fed in
# the kernel's input_event format through a pipe, the sound goes to a file at the speed of the
# clock, the screen is read back from the framebuffer. Results land in /tmp/bramble-test.
trap '' PIPE   # the last key releases go to a tracker that has already quit
P=${BRAMBLE:-$HOME/bramble/bramble}
T=/tmp/bramble-test
rm -rf $T; mkdir -p $T/sd; mkfifo $T/keys

# One EV_KEY record (24 bytes on a 64-bit kernel): 16 bytes of time, type, code, value.
key() {
  printf '\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00'"\\x$(printf %02x $(($1 & 255)))\\x$(printf %02x $(($1 >> 8)))\\x$(printf %02x "$2")"'\x00\x00\x00' >&3
}
tap() { key "$1" 1; sleep 0.08; key "$1" 0; sleep 0.18; }
chord() { key "$1" 1; sleep 0.06; tap "$2"; key "$1" 0; sleep 0.25; }   # hold $1, tap $2
shot() { cat /dev/fb0 > "$T/$1.raw"; }

# Linux key codes of the Q20 letters used by the layout.
Q=16 W=17 R=19 T_=20 U=22 I=23 O=24 K=37 Z=44 C=46 B=48 M=50 SPACE=57 CTRL=29
PAGE=166   # alt+V: the driver reports alt+key as the key's code plus 119

[ -x "$P" ] || { echo "no tracker at $P"; exit 1; }
exec 3<> $T/keys   # read-write: does not wait for the tracker to open its end
"$P" $T/sd - --audio file:$T/out.raw --input $T/keys 2> $T/log &
PID=$!
trap 'kill $PID 2>/dev/null' EXIT
sleep 0.5
kill -0 $PID 2>/dev/null || { echo "the tracker did not start:"; cat $T/log; exit 1; }
T0=$(date +%s.%N)
sleep 2;                                   shot 0-start
tap $T_; tap $T_; sleep 0.4;               shot 1-song-chain        # ENTER twice: new chain
chord $W $O; sleep 0.5;                    shot 2-chain             # NAV+RIGHT
tap $T_; tap $T_; chord $W $O; sleep 0.5;  shot 3-phrase            # new phrase, go into it
tap $Z; tap $C; tap $B; tap $M                                      # notes C E G B
sleep 0.3;                                 shot 4-notes
# Straight to the instrument screen and three type changes in a row, NONE -> SAMPLE -> SID -> FM6.
# Before key releases reached the engine, the audition of the typed notes kept running here and
# the type could not change ("Not while playing").
chord $W $O; sleep 0.4
chord $T_ $O; sleep 0.5; chord $T_ $O; sleep 0.5; chord $T_ $O; sleep 0.8
                                           shot 5-instrument
chord $W $U; chord $W $U; chord $W $U; sleep 0.4                    # back to the song
BEFORE=$(stat -c %s $T/out.raw); T1=$(date +%s.%N)
tap $SPACE; sleep 3;                       shot 6-playing
tap $PAGE; sleep 0.7;                      shot 7-scope             # alt+V, the "?" key
tap $PAGE; sleep 1.2;                      shot 8-info
tap $PAGE; sleep 0.7;                      shot 9-wide              # pane hidden, tracker full width
tap $PAGE; sleep 0.5                                                # back to help
tap $SPACE; sleep 1
AFTER=$(stat -c %s $T/out.raw); T2=$(date +%s.%N)
key $CTRL 1; sleep 0.05; tap $Q; key $CTRL 0                        # ctrl+Q: save and quit
for i in 1 2 3 4 5 6 7 8 9 10; do kill -0 $PID 2>/dev/null || break; sleep 0.5; done
if kill -0 $PID 2>/dev/null; then echo "QUIT: did not exit on ctrl+Q, killing"; kill $PID; fi
wait $PID; STATUS=$?
trap - EXIT
if [ $STATUS -eq 0 ] && grep -q "saved, bye" $T/log; then echo "QUIT: exited on ctrl+Q, saved"
else echo "QUIT: FAILED, exit status $STATUS (above 128 = ended by a signal)"; fi
exec 3>&-

echo "== log"; cat $T/log
echo "== saved project"; ls -la $T/sd/projects/.untitled/ | awk '{print $5, $9}' | tail -3
echo "== sound: $(stat -c %s $T/out.raw) bytes total, $(( (AFTER - BEFORE) / 176400 )).$(( (AFTER - BEFORE) % 176400 * 10 / 176400 )) s of sound written in $(awk -v a="$T1" -v b="$T2" 'BEGIN { printf "%.1f", b - a }') s of clock (these two must agree; the song plays for about the first 7 s of it)"
RAW="-t raw -r 44100 -e signed -b 16 -c 2"
echo "-- whole file";  sox $RAW $T/out.raw -n stat 2>&1 | grep -E "Length|Maximum amplitude|RMS     amplitude|Rough"
echo "-- while playing"; tail -c +$((BEFORE + 1)) $T/out.raw | head -c $((AFTER - BEFORE)) | sox $RAW - -n stat 2>&1 | grep -E "Length|Maximum amplitude|RMS     amplitude|Rough"
tail -c +$((BEFORE + 1)) $T/out.raw | head -c $((AFTER - BEFORE)) | sox $RAW - -r 22050 -c 1 $T/play.flac 2>/dev/null
cd $T && gzip -f [0-9]-*.raw && tar cf /tmp/bramble-test.tar [0-9]-*.raw.gz play.flac log 2>/dev/null; ls -la /tmp/bramble-test.tar | awk '{print $5}'
