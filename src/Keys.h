// SPDX-License-Identifier: GPL-3.0-only
//
// The keyboard: which key does what, and the keys as they arrive.
//
// The layout is a short text: one line per key, "KEY ACTION". The one built in
// (defaultKeys()) suits the Q20: its top letter row holds no piano keys, so it
// carries the tracker's buttons and arrows, and moving around and entering
// notes never need a mode switch. A file of the same form changes it key by
// key; the help page on the device is drawn from whatever is in force.
//
//   KEY     a letter, a digit, SPACE ENTER BKSP DEL ESC BACK LEFT RIGHT UP DOWN,
//           $ (the Q20's currency key), alt+KEY, or #N for the key code N
//   ACTION  alt nav edit enter play left right up down   a tracker button
//           type X                                       types the character X
//                                                        (DEL clears the field)
//           page                                         next page of the pane
//           text                                         text mode on and off
//           none                                         the key does nothing
//   as X    optional, at the end: what is printed on the key, for the help page

#pragma once

#include "ptcore/Engine.h"

#include <cstdint>
#include <string>
#include <vector>

#include <linux/input.h>

namespace cb {

// The Q20's alt key does not arrive as a key: the driver adds 119 to the code
// of the key pressed with it (see beepy-kbd.map).
constexpr int kAlt = 119;

enum class Act {
  Button,   // a tracker button, value = pt::kButton*
  Char,     // types a character into the field under the cursor
  NextPage, // the pane beside the tracker: help, scope, info, hidden
  TextMode, // every letter types (names)
};

enum Group { kNone, kModifiers, kArrows, kPlay, kWhiteKeys, kSharp, kOctave, kClear };

struct Binding {
  uint16_t code;
  Act act;
  int value;
  Group group;      // where the help page lists it
  std::string cap;  // what is printed on the key
  std::string what; // what it does, for the help page
};

// The layout in force, in the order of the text it came from.
const std::vector<Binding> &bindings();

// The built-in layout as text.
const char *defaultKeys();

// Change the layout by the lines of TEXT. False with *ERROR set ("line 3: ...")
// when a line cannot be understood; the layout is then left as it was.
bool applyKeys(const std::string &text, std::string *error);

constexpr uint16_t kModifierButtons =
    pt::kButtonAlt | pt::kButtonNav | pt::kButtonEdit | pt::kButtonEnter;
constexpr uint16_t kArrowButtons =
    pt::kButtonLeft | pt::kButtonRight | pt::kButtonUp | pt::kButtonDown;

const Binding *bindingFor(uint16_t code);

// A key that is bound to this tracker button.
uint16_t codeForButton(int button);

// In text mode the letters type, so only keys that are not letters keep
// their meaning: the character a key types there, or 0.
int textModeChar(uint16_t code);

struct KeyEvent {
  uint16_t code;
  bool down;
  int typed = 0;           // not a key: this character typed directly (scripts)
  bool releaseAll = false; // not a key: a keyboard went away, nothing is held
};

// Key changes wait here, in order, for the main loop.
void pushKey(uint16_t code, bool down);
void pushTyped(int character, bool down);
bool popKey(KeyEvent *out);
bool keysWaiting();

// Open the keyboard at PATH, or every keyboard found when PATH is empty, and
// keep their keys away from the console. NAMES gets what was opened.
std::vector<int> openKeyboards(const std::string &path, std::string *names);

// Thread: pass the key changes of one keyboard on to the queue.
void readKeyboard(int fd);

} // namespace cb
