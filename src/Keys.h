// SPDX-License-Identifier: GPL-3.0-only
//
// The keyboard: which key does what, and the keys as they arrive.
//
// The table kBindings is the layout; the help page on the device is generated
// from the same table. The top letter row of the Q20 holds no piano keys, so
// it carries the tracker's buttons and arrows, and moving around and entering
// notes never need a mode switch.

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
  const char *cap;  // what is printed on the key
  const char *what; // what it does, for the help page
};

inline const Binding kBindings[] = {
    // Left hand: the tracker's modifier buttons.
    {KEY_Q, Act::Button, pt::kButtonAlt, kModifiers, "Q", "alt"},
    {KEY_W, Act::Button, pt::kButtonNav, kModifiers, "W", "nav"},
    {KEY_R, Act::Button, pt::kButtonEdit, kModifiers, "R", "edit"},
    {KEY_T, Act::Button, pt::kButtonEnter, kModifiers, "T", "enter"},
    // Right hand: arrows. The trackpad sends the arrow keys itself.
    {KEY_U, Act::Button, pt::kButtonLeft, kArrows, "U", "left"},
    {KEY_I, Act::Button, pt::kButtonUp, kArrows, "I", "up"},
    {KEY_O, Act::Button, pt::kButtonRight, kArrows, "O", "right"},
    {KEY_K, Act::Button, pt::kButtonDown, kArrows, "K", "down"},
    {KEY_LEFT, Act::Button, pt::kButtonLeft, kNone, "", ""},
    {KEY_UP, Act::Button, pt::kButtonUp, kNone, "", ""},
    {KEY_RIGHT, Act::Button, pt::kButtonRight, kNone, "", ""},
    {KEY_DOWN, Act::Button, pt::kButtonDown, kNone, "", ""},
    {KEY_SPACE, Act::Button, pt::kButtonPlay, kPlay, "SPACE", "play"},
    {KEY_ENTER, Act::Button, pt::kButtonEnter, kPlay, "ENTER", "enter"},
    // Notes by position, as in computer trackers: whites on the bottom row,
    // sharps above them. In a hex field A-F are digits instead.
    {KEY_Z, Act::Char, 'Z', kWhiteKeys, "Z", "C"},
    {KEY_X, Act::Char, 'X', kWhiteKeys, "X", "D"},
    {KEY_C, Act::Char, 'C', kWhiteKeys, "C", "E"},
    {KEY_V, Act::Char, 'V', kWhiteKeys, "V", "F"},
    {KEY_B, Act::Char, 'B', kWhiteKeys, "B", "G"},
    {KEY_N, Act::Char, 'N', kWhiteKeys, "N", "A"},
    {KEY_M, Act::Char, 'M', kWhiteKeys, "M", "B"},
    {KEY_S, Act::Char, 'S', kSharp, "S", "C#"},
    {KEY_D, Act::Char, 'D', kSharp, "D", "D#"},
    {KEY_G, Act::Char, 'G', kSharp, "G", "F#"},
    {KEY_H, Act::Char, 'H', kSharp, "H", "G#"},
    {KEY_J, Act::Char, 'J', kSharp, "J", "A#"},
    // Hex digits that are not piano keys. E sits between NAV and EDIT, where a
    // slip would type it, so it is on the # of the keypad corner instead (alt+Q).
    {KEY_A, Act::Char, 'A', kNone, "A", ""},
    {KEY_F, Act::Char, 'F', kNone, "F", ""},
    {KEY_Q + kAlt, Act::Char, 'E', kNone, "#", ""},
    // Keyboard octave: the - and + printed on I and O. Not on bare letters:
    // next to ENTER and the arrows a slip would change it unnoticed.
    {KEY_I + kAlt, Act::Char, '-', kOctave, "-", "octave down"},
    {KEY_O + kAlt, Act::Char, '=', kOctave, "+", "up"},
    // Clearing a field is the backspace key and nothing else: no letter next
    // to an arrow may destroy data.
    {KEY_BACKSPACE, Act::Char, pt::kKeyDelete, kClear, "BKSP", "clear field"},
    {KEY_DELETE, Act::Char, pt::kKeyDelete, kNone, "", ""},
    // Digits as printed on the keycaps: alt + W E R / S D F / Z X C, and 0.
    {KEY_W + kAlt, Act::Char, '1', kNone, "", ""},
    {KEY_E + kAlt, Act::Char, '2', kNone, "", ""},
    {KEY_R + kAlt, Act::Char, '3', kNone, "", ""},
    {KEY_S + kAlt, Act::Char, '4', kNone, "", ""},
    {KEY_D + kAlt, Act::Char, '5', kNone, "", ""},
    {KEY_F + kAlt, Act::Char, '6', kNone, "", ""},
    {KEY_Z + kAlt, Act::Char, '7', kNone, "", ""},
    {KEY_X + kAlt, Act::Char, '8', kNone, "", ""},
    {KEY_C + kAlt, Act::Char, '9', kNone, "", ""},
    {KEY_0, Act::Char, '0', kNone, "", ""},
    {KEY_0 + kAlt, Act::Char, '0', kNone, "", ""},
    // The program's own keys: the ? printed on V, the back key, the $ key.
    {KEY_V + kAlt, Act::NextPage, 0, kNone, "?", ""},
    {KEY_ESC, Act::NextPage, 0, kNone, "", ""},
    {KEY_BACK, Act::NextPage, 0, kNone, "", ""},
    {KEY_MUTE, Act::TextMode, 0, kNone, "$", ""},
};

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
