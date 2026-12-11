// SPDX-License-Identifier: GPL-3.0-only
//
// The ColorBerry's status light, through the keyboard driver's files in
// /sys/firmware/beepy. Without the light, or without the right to set it,
// nothing happens.

#pragma once

namespace cb {

// Light it in this colour (each 0..255); all zero turns it off.
void setLed(int red, int green, int blue);

} // namespace cb
