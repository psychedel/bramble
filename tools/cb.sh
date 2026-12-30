#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# cb.sh: from a PC to the ColorBerry over ssh (Linux, macOS, Git Bash).
# Where the device is comes from CB_HOST (user@address), or from a file
# local.env beside this project's README that sets it.
#
#   cb.sh install            put bramble and smp on the device and create the card folder ~/bramble/sd
#   cb.sh samples PATH [DIR] send a file or a folder of audio (any format) and import it
#                            into the tracker's library, optionally under DIR
#   cb.sh shot [FILE.png]    fetch what is on the device's screen right now
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")
if [ -z "${CB_HOST:-}" ] && [ -f "$ROOT/local.env" ]; then . "$ROOT/local.env"; fi
HOST=${CB_HOST:-}
[ -n "$HOST" ] || { echo "cb.sh: set CB_HOST=user@address (or put it into local.env)" >&2; exit 2; }
# CB_PORT: the device's ssh port when it is not 22 (also from local.env).
PORT=${CB_PORT:-22}
SSH=(ssh -p "$PORT" -o BatchMode=yes -o ConnectTimeout=25 "$HOST")
SCP=(scp -q -P "$PORT" -o BatchMode=yes -o ConnectTimeout=25)

case "${1:-}" in
install)
  "${SCP[@]}" "$ROOT/build/bramble-aarch64.gz" "$HERE/smp" "$HOST:/tmp/"
  "${SSH[@]}" 'set -e
    mkdir -p ~/bramble/sd/projects ~/bramble/sd/samples ~/bramble/sd/instruments ~/bramble/inbox ~/.local/bin
    gunzip -c /tmp/bramble-aarch64.gz > ~/bramble/bramble.new
    chmod +x ~/bramble/bramble.new
    mv ~/bramble/bramble.new ~/bramble/bramble
    # to keep the text console quiet also when started from tmux or over ssh
    sudo -n setcap cap_sys_tty_config+ep ~/bramble/bramble 2>/dev/null || echo "note: no setcap, start bramble on the console itself"
    tr -d "\r" < /tmp/smp > ~/.local/bin/smp
    chmod +x ~/.local/bin/smp
    printf "%s\n" "#!/bin/sh" "# The tracker. Extra arguments go to bramble (a project name, --audio none, ...)." \
      "exec \$HOME/bramble/bramble \$HOME/bramble/sd \"\$@\"" > ~/.local/bin/bramble
    chmod +x ~/.local/bin/bramble
    rm -f /tmp/bramble-aarch64.gz /tmp/smp
    ls -la ~/bramble/bramble ~/.local/bin/bramble ~/.local/bin/smp | awk "{print \$5, \$9}"
    case ":$PATH:" in *":$HOME/.local/bin:"*) ;; *) echo "note: ~/.local/bin is not in PATH for this shell" ;; esac'
  ;;
samples)
  [ $# -ge 2 ] || { echo "cb.sh samples PATH [DIR]" >&2; exit 2; }
  src=$2; dir=${3:-}
  [ -e "$src" ] || { echo "no such path: $src" >&2; exit 1; }
  # scp would take the "C:" of a Windows path for a host name.
  if command -v cygpath >/dev/null 2>&1; then src=$(cygpath -u "$src"); fi
  "${SSH[@]}" 'rm -rf ~/bramble/inbox && mkdir -p ~/bramble/inbox'
  "${SCP[@]}" -r "$src" "$HOST:bramble/inbox/"
  # Import what arrived (a folder keeps its subfolders), then empty the inbox.
  "${SSH[@]}" "cd ~/bramble/inbox && ~/.local/bin/smp add ${dir:+-d $(printf %q "$dir")} ./*; status=\$?; rm -rf ~/bramble/inbox/*; exit \$status"
  ;;
shot)
  out=${2:-cb-screen.png}
  "${SSH[@]}" 'cat /dev/fb0' > "$out.raw"
  ffmpeg -loglevel error -y -f rawvideo -pixel_format bgr0 -video_size 400x240 -i "$out.raw" "$out"
  rm -f "$out.raw"
  echo "$out"
  ;;
*)
  sed -n '3,10p' "$0" | sed 's/^# \{0,1\}//'
  [ $# -eq 0 ] || exit 2
  ;;
esac
