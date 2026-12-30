# Licence and credits

Bramble is free software under the GNU General Public License, version 3 only
(`GPL-3.0-only`); the full text is in [LICENSE](LICENSE). It comes with no
warranty.

## Why GPL-3.0-only

Bramble's binary contains the picoTracker Advance firmware, whose new
contributions are GPL-3.0-only. A program that includes them can only be
distributed under the same licence, so all of Bramble's own files carry it too.

Whoever passes on a binary has to offer the matching source: this repository,
and the firmware at the release and with the patch named in the README,
together with the firmware's own `LICENSE`, `LICENSING.md` and `LICENSES/`.

## What Bramble is built from

- **picoTracker Advance firmware** by xiphonics, inc. - the engine. GPL-3.0-only
  for contributions after the picoTracker v2.3.0 baseline, BSD-3-Clause for the
  baseline (which descends from LittleGPTracker by Marc Nostromo and
  contributors). The firmware's sources are not included in this repository;
  they are compiled from its own checkout. Its `LICENSE`, `LICENSING.md` and
  `LICENSES/` say which third-party parts it contains and under what terms;
  those apply to a Bramble binary as well.
- Five files here are adapted from firmware files and keep the firmware's
  notices, Copyright (c) 2024 xiphonics, inc., BSD-3-Clause AND GPL-3.0-only:
  `src/CbDisplay.cpp`, `engine/host/HostWindow.cpp` and the three headers
  under `engine/shims/Adapters/adv/`. The BSD text with the baseline's
  notices is in [LICENSES/BSD-3-Clause.txt](LICENSES/BSD-3-Clause.txt).
- `engine/firmware-keyboard.patch` changes firmware files and is under the
  licences of the files it changes (BSD-3-Clause AND GPL-3.0-only); the one
  file it adds, `KeyInput.h`, is GPL-3.0-only.
- `src/font6x10.h` - the 6x10 font of the X11 misc-fixed family, public domain.
- `src/font4x6.h` - the 4x6 font of the same family, public domain.
- `src/font8x8_basic.h` - font8x8 by Daniel Hepper, based on work by Marcel
  Sondaar and on IBM's public domain VGA fonts, public domain.

## Names

"picoTracker" is xiphonics' name for their products. Bramble is an unofficial,
independent project: not affiliated with, endorsed or supported by xiphonics.
The name is used here only to say which firmware the engine is.

## Not in this repository

No samples, songs or factory content of the picoTracker Advance are included.
