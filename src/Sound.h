// SPDX-License-Identifier: GPL-3.0-only
//
// The sound thread: renders the engine's ticks and gets them heard.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cb {

// Thread. TARGET says where the sound goes:
//   ""  or "auto"    straight to the USB sound card.
//                    A card plugged in later is picked up, one pulled out is
//                    survived
//   "hw:N[,D]"       straight to that card
//   "none"           nowhere, at the speed of the clock
//   "file:PATH"      into a file as raw S16LE stereo, at the speed of the clock
//   anything else    a command that plays raw S16LE stereo 44.1 kHz from stdin
void soundThread(std::string target);

// After gRunning was cleared: true once the thread has left.
bool soundDone();
// Make a sound thread that is stuck on a card or a player let go.
void soundAbort();

struct SoundStatus {
  bool alive = false;   // somebody is taking the sound
  int cpuPermille = 0;  // rendering time, in 1/1000 of one core
  int dropouts = 0;     // times the card ran dry
  bool realtime = false; // the sound thread got real-time priority
  std::string what;     // "KA17 16 bit, 35 ms"
};
SoundStatus soundStatus();

// The last rendered tick, for the scope: left+right mixed, and each channel's peak.
void scopeSnapshot(std::vector<int16_t> *mono, int *peakLeft, int *peakRight);

} // namespace cb
