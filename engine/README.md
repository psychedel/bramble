# engine

The picoTracker Advance firmware built as a library (`ptcore`) for a computer:
the sequencer, instruments, mixer, project files and the tracker's own screens
are the firmware's sources, compiled from a firmware checkout that is not part
of this repository. A few files here are adapted from firmware files and keep
their notices (see NOTICE.md).

- `host/` stands in for the STM32 hardware layer (files, timer, audio driver,
  MIDI, window and events).
- `shims/` are headers that shadow hardware headers by include order.
- `include/ptcore/Engine.h` is the whole interface a program uses. It offers
  more than Bramble calls (rendering without a screen, MIDI in and out).
- `firmware-keyboard.patch` adds typing from a keyboard to the firmware
  (notes and hex digits in the song, chain and phrase screens, names, and the end of
  a note when its key goes up). Apply it to firmware v4.0-beta1.

The display host is not here: the program that uses the engine supplies it
(`src/CbDisplay.cpp` for the ColorBerry panel).
