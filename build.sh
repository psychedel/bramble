#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Cross-build the tracker for the ColorBerry (aarch64, static). Runs on Linux
# or in WSL with g++-aarch64-linux-gnu, cmake and ninja.
#
#   PT_FIRMWARE   the picoTracker Advance firmware checkout the engine is built
#                 from (default ../advance-firmware), see the README
#   BRAMBLE_WORK  where the build goes (default ~/.cache/bramble-build)
#
# Leaves build/bramble-aarch64.gz, which tools/cb.sh install sends to the device.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
# local.env (not in the repository) may set PT_FIRMWARE for this machine.
if [ -z "${PT_FIRMWARE:-}" ] && [ -f "$HERE/local.env" ]; then . "$HERE/local.env"; fi
W=${BRAMBLE_WORK:-$HOME/.cache/bramble-build}
FW=${PT_FIRMWARE:-$HERE/../advance-firmware}
mkdir -p "$W" "$HERE/build"

# The build tree is kept off the source folder: under WSL that one is a slow
# Windows mount.
cmake -G Ninja -S "$HERE" -B "$W" -DCMAKE_SYSTEM_NAME=Linux \
    -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
    -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ -DCMAKE_C_FLAGS=-mcpu=cortex-a53 \
    -DCMAKE_CXX_FLAGS=-mcpu=cortex-a53 -DCMAKE_EXE_LINKER_FLAGS=-static \
    -DPT_FIRMWARE_DIR="$FW" > "$W/configure.log" ||
  { cat "$W/configure.log"; exit 1; }
ninja -C "$W" bramble
aarch64-linux-gnu-strip -o "$W/bramble.stripped" "$W/bramble"
gzip -9 -c "$W/bramble.stripped" > "$HERE/build/bramble-aarch64.gz"
ls -la "$W/bramble" "$HERE/build/bramble-aarch64.gz" | awk '{print $5, $9}'
