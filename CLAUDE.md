# Notes for AI assistants

This is the only file in the repository written for AI tools. Everything else
is an ordinary repository: keep it that way (no generated notes, plans or
tool folders committed).

## What this is

Bramble: a tracker for the ColorBerry handheld (Raspberry Pi Zero 2 W, 400x240
eight-colour panel, BlackBerry Q20 keyboard, USB DAC, Void Linux). It runs the
picoTracker Advance firmware as its engine. The README explains the layout.

## Rules that are decided

- ColorBerry only. No desktop, laptop or other screen targets.
- C++. No rewrite in another language.
- The binary stays static with no libraries beyond libc and libstdc++: no
  libasound, no SDL. No Python on the device.
- The firmware is compiled from its own checkout and is not copied here. The
  only changes to it are `engine/firmware-keyboard.patch`; keep that patch
  small and applicable to the firmware tag named in the README.
- Advance projects stay a subset: every picoTracker Advance project must open
  here; the Advance project file is never extended and its fields never change
  meaning; anything specific to Bramble goes into a separate file beside it.
- Keep the scope small. Do not add features, options or files nobody asked for.
- No personal data in the repository: the device address lives in `local.env`,
  which is ignored.

## Working on it

- Build: `./build.sh` (Linux or WSL, aarch64 cross compiler, cmake, ninja).
- Test after every change: `tests/emulator.sh` must pass. It compares the tracker's
  picture with known good checksums (`tests/pictures.txt`): when a change
  alters the picture on purpose, look at the pictures (`KEEP=dir`) before
  accepting them with `ACCEPT=1`.
- The emulator has no sound card, no panel and no Q20. Anything touching
  `src/Pcm.cpp`, the keyboard's alt layer or how the picture looks is not
  verified until `tests/device-test.sh` has run on the device and a person has
  looked and listened. Say so instead of calling it done.
- Never reboot the device or replace the running tracker without asking.
- Commit and push only when asked. The six scripts (`build.sh`, `tools/*`,
  `tests/*.sh`) must be committed executable (`git add --chmod=+x`).
- Commit messages carry no `Co-Authored-By` or other AI attribution line.
