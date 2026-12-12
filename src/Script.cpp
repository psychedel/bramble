// SPDX-License-Identifier: GPL-3.0-only
//
#include "Script.h"

#include "App.h"
#include "Keys.h"

#include <cstdio>
#include <sstream>
#include <thread>

namespace cb {

std::atomic<int> gScriptPages{0};
std::mutex gScriptLock;
std::deque<std::string> gScriptDumps;

namespace {
uint16_t parseChord(const std::string &text, bool *ok) {
  static const struct {
    const char *name;
    uint16_t bit;
  } names[] = {
      {"LEFT", pt::kButtonLeft},   {"DOWN", pt::kButtonDown}, {"RIGHT", pt::kButtonRight},
      {"UP", pt::kButtonUp},       {"ALT", pt::kButtonAlt},   {"EDIT", pt::kButtonEdit},
      {"ENTER", pt::kButtonEnter}, {"NAV", pt::kButtonNav},   {"PLAY", pt::kButtonPlay},
  };
  uint16_t mask = 0;
  std::stringstream stream(text);
  std::string part;
  *ok = true;
  while (std::getline(stream, part, '+')) {
    bool found = false;
    for (const auto &entry : names) {
      if (part == entry.name) {
        mask |= entry.bit;
        found = true;
      }
    }
    *ok = *ok && found;
  }
  return mask;
}
} // namespace

void scriptThread(std::string script) {
  using namespace std::chrono_literals;
  std::this_thread::sleep_for(500ms);
  std::stringstream stream(script);
  std::string token;
  while (gRunning && stream >> token) {
    if (token == "quit") {
      gRunning = false;
    } else if (token == "wait") {
      std::this_thread::sleep_for(1s);
    } else if (token == "page") {
      gScriptPages++;
    } else if (token.rfind("key:", 0) == 0 && token.size() > 4) {
      // Through the key queue, like everything else that reaches the engine's
      // screens: they belong to the main thread.
      pushTyped(token[4], true);
      std::this_thread::sleep_for(80ms);
      pushTyped(token[4], false);
    } else if (token.rfind("dump:", 0) == 0 || token.rfind("sum:", 0) == 0) {
      // Both are done by the main loop, which owns the picture: "sum:" stays
      // in the request so that it can tell the two apart.
      std::this_thread::sleep_for(200ms);
      std::lock_guard<std::mutex> guard(gScriptLock);
      gScriptDumps.push_back(token.rfind("dump:", 0) == 0 ? token.substr(5) : token);
    } else {
      // "NAV+RIGHT!" lets go of the modifier before the arrow, as a hurried
      // hand may; the default is arrow first.
      const bool modifierFirst = token.back() == '!';
      if (modifierFirst) {
        token.pop_back();
      }
      bool ok = false;
      const uint16_t chord = parseChord(token, &ok);
      if (!ok) {
        std::fprintf(stderr, "script: unknown action %s\n", token.c_str());
        continue;
      }
      // Through the same queue as a real keyboard, modifiers first: the main
      // loop takes one key change per pass, so a chord can never collapse
      // into a single change however slow a pass is.
      const uint16_t modifiers =
          chord & (pt::kButtonAlt | pt::kButtonEdit | pt::kButtonEnter | pt::kButtonNav);
      for (const uint16_t part : {modifiers, static_cast<uint16_t>(chord & ~modifiers)}) {
        for (int bit = 0; bit < 16; bit++) {
          if (part & (1 << bit)) {
            pushKey(codeForButton(1 << bit), true);
          }
        }
      }
      std::this_thread::sleep_for(100ms);
      // Let go the way a hand does: the arrow first, then the modifier. The
      // other way round the arrow is, for a moment, a plain arrow press.
      for (int i = 0; i < 16; i++) {
        const int bit = modifierFirst ? 15 - i : i;
        if (chord & (1 << bit)) {
          pushKey(codeForButton(1 << bit), false);
        }
      }
    }
    std::this_thread::sleep_for(120ms);
  }
}
} // namespace cb
