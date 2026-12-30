# Bramble

A tracker for the ColorBerry handheld: a Raspberry Pi Zero 2 W with a 400x240
eight-colour panel and a BlackBerry Q20 keyboard. Bramble runs the engine of
the picoTracker Advance firmware on it, with the keyboard laid out for typing
notes the way computer trackers do, and plays through a USB DAC.

![help pane](docs/screen-help.png)
![full width](docs/screen-wide.png)

Bramble is an unofficial, independent project. It is not affiliated with,
endorsed or supported by xiphonics, the makers of picoTracker.

**State: alpha.** A personal project in daily change; expect things to break
and to move. It is tested in an emulator (`tests/emulator.sh`) and on the
device, where it plays real projects through a USB DAC (FiiO KA17) without
dropouts. Not yet confirmed by hand: the alt layer of the keyboard and the
status light, which needs write access to the driver's LED files.

## What it does

- Opens and saves picoTracker Advance projects, unchanged.
- The tracker takes the left half of the panel; the right half is a pane with
  the key layout, a scope or system information. The pane can be hidden, and
  the tracker then fills the panel.
- Sound goes straight to the kernel's PCM device, 35 ms of buffer, no sound
  library. A DAC plugged in later is picked up; one pulled out is survived.
- `smp` on the device gets samples ready: import any format or a link, cut a
  loop at its attacks or on a grid, stretch a loop to a tempo.

## Keys

Q W R T are ALT NAV EDIT ENTER, U I O K the arrows (the trackpad too), SPACE
plays. Notes sit on Z X C V B N M with the sharps on S D G H J. Everything
else is on keys that cannot be hit by a slip next to those: backspace clears a
field, and alt with a key gives what is printed on it - digits, `-` and `+`
(alt+I, alt+O) for the octave, `?` (alt+V) to turn the pages of the pane,
`#` (alt+Q) for the hex digit E. `$` is text mode, shown by the status light;
ctrl+Q saves and quits.

The layout is a short text, one line per key (`bramble --print-keys` shows
it, `src/Keys.h` explains it). A file `keys.conf` beside the card folder
changes it key by key, and the help pane follows:

    A      page  as A      # the A key turns the pages of the pane
    alt+V  none

## Building

On Linux, or Windows with WSL. Debian and Ubuntu packages:
`g++-aarch64-linux-gnu` (GCC 13 or newer, for C++23), `cmake`, `ninja-build`,
and for the emulator test `qemu-user-static` with binfmt.

The engine is compiled from a checkout of the firmware, which is not part of
this repository. Put it beside this one (or point `PT_FIRMWARE` at it):

    git clone https://github.com/maks/advance-firmware
    cd advance-firmware
    git checkout v4.0-beta1
    git apply /path/to/bramble/engine/firmware-keyboard.patch

Then, in this repository:

    ./build.sh                   # leaves build/bramble-aarch64.gz
    tests/emulator.sh            # runs it under qemu-user: builds a song, listens, saves

## On the device

The device runs Void Linux and is reached over ssh. Say where it is once:

    echo 'CB_HOST=user@address' > local.env

    tools/cb.sh install              # the tracker and smp; the card folder is ~/bramble/sd
    tools/cb.sh samples ~/kits/808   # send audio of any format into the library
    tools/cb.sh shot                 # fetch what is on the screen

On the device, `bramble` opens what was open last and `bramble NAME` a
project. `~/bramble/sd` is laid out like the Advance's SD card.

The sound thread asks for real-time priority and the status light needs the
keyboard driver's files; both are refused to an ordinary user by default. On
the device, once:

    echo '@audio - rtprio 70' | sudo tee /etc/security/limits.d/audio-rt.conf
    # and add beepy_kbd.sysfs_gid=25 (the input group) to /boot/cmdline.txt

Without them Bramble still works: the info page then says "priority normal",
and text mode is shown on the help page only.

`smp` needs `ffmpeg`, `sox`, `aubio`, `rubberband` and `curl` on the device;
`cb.sh shot` needs `ffmpeg` on the PC.

`tests/device-test.sh`, copied to the device and run there, drives the tracker
with no hands - keys through a pipe, sound into a file, the screen read back -
and leaves measurements and pictures in `/tmp/bramble-test.tar` to look at.
`tests/device-cpu.sh` measures the load while a project plays.

## Where things are

- `src/` - the program: `Keys` (layout, keyboards), `Sound` and `Pcm` (sound
  card), `Screen` (framebuffer), `Led` (status light), `Pane` (help, scope,
  info), `Script` (tests), `CbDisplay` (the firmware's LCD driver redone for
  this panel), `main.cpp`
- `engine/` - the firmware as a library: a host layer in place of the STM32
  hardware, and the keyboard patch for the firmware
- `tools/` - `cb.sh` for the PC, `smp` for the device
- `tests/` - the emulator session and the self-tests for the device

## Projects and the Advance

Advance projects are a subset of what Bramble works with:

- Every picoTracker Advance project opens here, always.
- The Advance project file is never extended and the meaning of its fields
  never changes. Whatever is specific to Bramble lives in separate files
  beside it in the project folder, named `bramble.*`, which the Advance does
  not look at.
- This build is on a beta of firmware 4.0. A project that uses what is new in
  it (the multisample and streaming instruments, the master effects) does not
  play the same on an Advance with firmware 3.
- Going back: a project that uses nothing of its own opens on the Advance as
  it is. Otherwise export bakes the extras into what the Advance can play
  (a part rendered to a sample, for instance) and checks that the samples and
  the load fit there. (Nothing of Bramble's own exists yet, so today every
  project goes both ways.)

## Licence

GPL-3.0-only, because the binary contains the picoTracker Advance firmware.
See [NOTICE.md](NOTICE.md) for the credits and what that means for passing
binaries on.
