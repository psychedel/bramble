// SPDX-License-Identifier: GPL-3.0-only
//
// What every part of bramble shares.

#pragma once

#include <atomic>
#include <chrono>

namespace cb {

using Clock = std::chrono::steady_clock;

// Cleared to make every thread leave: ctrl+Q, a signal, "quit" in a script.
extern std::atomic<bool> gRunning;

} // namespace cb
