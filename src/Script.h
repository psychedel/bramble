// SPDX-License-Identifier: GPL-3.0-only
//
// Scripted input, for tests: press buttons from a list instead of a keyboard.
//
//   chords (NAV+RIGHT; NAV+RIGHT! lets go of the modifier first), key:X, page,
//   wait, dump:file.bmp, sum:NAME (prints a checksum of the tracker's part of
//   the picture, for comparing with a known good one), quit

#pragma once

#include <atomic>
#include <deque>
#include <mutex>
#include <string>

namespace cb {

// What the script asks of the main loop: page changes, and pictures to save
// (a file name) or to sum up ("sum:NAME").
extern std::atomic<int> gScriptPages;
extern std::mutex gScriptLock;
extern std::deque<std::string> gScriptDumps;

// Thread: run the script.
void scriptThread(std::string script);

} // namespace cb
