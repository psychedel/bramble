#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# How much CPU a bramble binary takes while playing a project and drawing on the panel.
#   device-cpu.sh BINARY PROJECT [script actions before PLAY]
# Prints, per thread, the share of one core over 10 seconds of playback (sound goes nowhere,
# the screen is really drawn).
BIN=$1; PROJECT=$2; PRE=${3:-}
"$BIN" $HOME/bramble/sd "$PROJECT" --audio none --input none \
  --script "$PRE PLAY wait wait wait wait wait wait wait wait wait wait wait wait wait wait PLAY quit" 2>/dev/null &
PID=$!
sleep 4
snap() { for t in /proc/$PID/task/*; do echo "$(basename $t) $(awk '{print $14+$15}' $t/stat)"; done; }
A=$(snap); sleep 10; B=$(snap)
TICK=$(getconf CLK_TCK)
paste <(echo "$A") <(echo "$B") | awk -v hz=$TICK '{d=($4-$2)/hz/10*100; total+=d; printf "%s%.1f", (NR>1?" + ":""), d} END {printf " = %.1f%% of a core\n", total}'
wait $PID 2>/dev/null
