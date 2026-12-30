// SPDX-License-Identifier: GPL-3.0-only
//
#include "Keys.h"

#include "App.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <sstream>

#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace cb {

namespace {

const char kDefaultKeys[] = R"(# Left hand: the tracker's modifier buttons.
Q  alt
W  nav
R  edit
T  enter
# Right hand: arrows. The trackpad sends the arrow keys itself.
U  left
I  up
O  right
K  down
LEFT   left
UP     up
RIGHT  right
DOWN   down
SPACE  play
ENTER  enter
# Notes by position, as in computer trackers: whites on the bottom row, sharps
# above them. In a hex field A-F are digits instead.
Z  type Z
X  type X
C  type C
V  type V
B  type B
N  type N
M  type M
S  type S
D  type D
G  type G
H  type H
J  type J
# Hex digits that are not piano keys. E sits between NAV and EDIT, where a slip
# would type it, so it is on the # of the keypad corner instead.
A  type A
F  type F
alt+Q  type E  as #
# Keyboard octave: the - and + printed on I and O. Not on bare letters: next to
# ENTER and the arrows a slip would change it unnoticed.
alt+I  type -  as -
alt+O  type =  as +
# Clearing a field is the backspace key and nothing else: no letter next to an
# arrow may destroy data.
BKSP  type DEL
DEL   type DEL
# Digits as printed on the keycaps.
alt+W  type 1
alt+E  type 2
alt+R  type 3
alt+S  type 4
alt+D  type 5
alt+F  type 6
alt+Z  type 7
alt+X  type 8
alt+C  type 9
0      type 0
alt+0  type 0
# The program's own keys: the ? printed on V, the back key, the currency key.
alt+V  page  as ?
ESC    page
BACK   page
$      text
)";

std::vector<Binding> gBindings;

const char kRows[3][11] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
const int kRowStart[3] = {KEY_Q, KEY_A, KEY_Z};

// The key code a name stands for, or -1.
int codeOf(const std::string &name) {
  if (name.rfind("alt+", 0) == 0) {
    const int base = codeOf(name.substr(4));
    return base < 0 ? -1 : base + kAlt;
  }
  if (name.size() > 1 && name[0] == '#') {
    char *end = nullptr;
    const long code = std::strtol(name.c_str() + 1, &end, 10);
    return *end == 0 && code > 0 && code <= KEY_MAX ? static_cast<int>(code) : -1;
  }
  if (name.size() == 1) {
    for (int row = 0; row < 3; row++) {
      if (const char *at = std::strchr(kRows[row], name[0])) {
        return kRowStart[row] + static_cast<int>(at - kRows[row]);
      }
    }
    if (name[0] >= '1' && name[0] <= '9') {
      return KEY_1 + (name[0] - '1');
    }
    if (name[0] == '0') {
      return KEY_0;
    }
    return name[0] == '$' ? KEY_MUTE : -1;
  }
  static const struct {
    const char *name;
    int code;
  } named[] = {{"SPACE", KEY_SPACE}, {"ENTER", KEY_ENTER}, {"BKSP", KEY_BACKSPACE},
               {"DEL", KEY_DELETE},  {"ESC", KEY_ESC},     {"BACK", KEY_BACK},
               {"LEFT", KEY_LEFT},   {"RIGHT", KEY_RIGHT}, {"UP", KEY_UP},
               {"DOWN", KEY_DOWN}};
  for (const auto &entry : named) {
    if (name == entry.name) {
      return entry.code;
    }
  }
  return -1;
}

// One line of a layout as a binding; false with a reason when it makes no sense.
// A binding with act NextPage and value -1 stands for "none".
bool parseLine(const std::string &line, Binding *out, std::string *why) {
  std::istringstream words(line);
  std::string key, action, argument, word;
  words >> key >> action;
  const int code = codeOf(key);
  if (code < 0) {
    *why = "unknown key " + key;
    return false;
  }
  const bool letter = key.size() == 1 && std::isalpha(static_cast<unsigned char>(key[0]));
  *out = Binding{static_cast<uint16_t>(code), Act::Button, 0, kNone, "", ""};
  // What is printed on the key: its own name, unless it is a key that is not
  // shown in the help (the trackpad's arrows, alt combinations without a label).
  if (letter || key == "SPACE" || key == "ENTER" || key == "BKSP" || key == "$") {
    out->cap = key;
  }
  static const struct {
    const char *name;
    int button;
  } buttons[] = {{"alt", pt::kButtonAlt},     {"nav", pt::kButtonNav},   {"edit", pt::kButtonEdit},
                 {"enter", pt::kButtonEnter}, {"play", pt::kButtonPlay}, {"left", pt::kButtonLeft},
                 {"right", pt::kButtonRight}, {"up", pt::kButtonUp},     {"down", pt::kButtonDown}};
  bool known = false;
  for (const auto &entry : buttons) {
    if (action == entry.name) {
      known = true;
      out->value = entry.button;
      out->what = action;
      if (entry.button & kArrowButtons) {
        out->group = letter ? kArrows : kNone;
      } else if (entry.button == pt::kButtonPlay || !letter) {
        out->group = kPlay;
      } else {
        out->group = kModifiers;
      }
    }
  }
  if (action == "type") {
    known = true;
    words >> argument;
    out->act = Act::Char;
    if (argument == "DEL") {
      out->value = pt::kKeyDelete;
      out->what = "clear field";
      out->group = out->cap.empty() ? kNone : kClear;
    } else if (argument.size() == 1) {
      out->value = static_cast<unsigned char>(argument[0]);
      // The engine reads these characters as notes and as the octave keys.
      static const char whites[] = "ZXCVBNM", sharps[] = "SDGHJ";
      static const char *const sharpNames[] = {"C#", "D#", "F#", "G#", "A#"};
      if (const char *at = std::strchr(whites, argument[0])) {
        out->group = kWhiteKeys;
        out->what = std::string(1, "CDEFGAB"[at - whites]);
      } else if (const char *sharp = std::strchr(sharps, argument[0])) {
        out->group = kSharp;
        out->what = sharpNames[sharp - sharps];
      } else if (argument[0] == '-' || argument[0] == '=') {
        out->group = kOctave;
        out->what = argument[0] == '-' ? "octave down" : "up";
      }
    } else {
      *why = "type needs one character, or DEL";
      return false;
    }
  } else if (action == "page") {
    known = true;
    out->act = Act::NextPage;
  } else if (action == "text") {
    known = true;
    out->act = Act::TextMode;
  } else if (action == "none") {
    known = true;
    out->act = Act::NextPage;
    out->value = -1;
  }
  if (!known) {
    *why = "unknown action " + action;
    return false;
  }
  if (words >> word) {
    if (word != "as" || !(words >> out->cap) || (words >> word)) {
      *why = "after the action only \"as LABEL\" may follow";
      return false;
    }
  }
  return true;
}

} // namespace

const char *defaultKeys() { return kDefaultKeys; }

bool applyKeys(const std::string &text, std::string *error) {
  std::vector<Binding> result = gBindings;
  std::istringstream lines(text);
  std::string line;
  for (int number = 1; std::getline(lines, line); number++) {
    const size_t start = line.find_first_not_of(" \t\r");
    if (start == std::string::npos || line[start] == '#') {
      continue;
    }
    Binding binding;
    std::string why;
    if (!parseLine(line, &binding, &why)) {
      *error = "line " + std::to_string(number) + ": " + why;
      return false;
    }
    // A key has one meaning: a new line for it replaces the old one in place.
    const bool none = binding.act == Act::NextPage && binding.value == -1;
    bool placed = false;
    for (size_t i = 0; i < result.size(); i++) {
      if (result[i].code == binding.code) {
        if (none) {
          result.erase(result.begin() + static_cast<long>(i));
        } else {
          result[i] = binding;
        }
        placed = true;
        break;
      }
    }
    if (!placed && !none) {
      result.push_back(binding);
    }
  }
  gBindings = result;
  return true;
}

const std::vector<Binding> &bindings() {
  if (gBindings.empty()) {
    std::string error;
    applyKeys(kDefaultKeys, &error);
  }
  return gBindings;
}

const Binding *bindingFor(uint16_t code) {
  for (const Binding &b : bindings()) {
    if (b.code == code) {
      return &b;
    }
  }
  return nullptr;
}

uint16_t codeForButton(int button) {
  // One that is no letter if there is any: it means the same in text mode.
  for (const bool letters : {false, true}) {
    for (const Binding &b : bindings()) {
      if (b.act == Act::Button && b.value == button && (letters || textModeChar(b.code) == 0)) {
        return b.code;
      }
    }
  }
  return 0;
}

// In text mode the letters type, so only keys that are not letters keep
// their meaning.
int textModeChar(uint16_t code) {
  static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
  if (code >= KEY_Q && code <= KEY_P) {
    return row1[code - KEY_Q];
  }
  if (code >= KEY_A && code <= KEY_L) {
    return row2[code - KEY_A];
  }
  if (code >= KEY_Z && code <= KEY_M) {
    return row3[code - KEY_Z];
  }
  if (code == KEY_BACKSPACE) {
    return pt::kKeyBackspace; // in a name: the character before the cursor
  }
  return code == KEY_SPACE ? ' ' : 0;
}

namespace {
std::mutex gKeyLock;
std::deque<KeyEvent> gKeys;
} // namespace

void pushTyped(int character, bool down) {
  std::lock_guard<std::mutex> guard(gKeyLock);
  gKeys.push_back({0, down, character, false});
}

void pushKey(uint16_t code, bool down) {
  std::lock_guard<std::mutex> guard(gKeyLock);
  gKeys.push_back({code, down});
}

bool popKey(KeyEvent *out) {
  std::lock_guard<std::mutex> guard(gKeyLock);
  if (gKeys.empty()) {
    return false;
  }
  *out = gKeys.front();
  gKeys.pop_front();
  return true;
}

bool keysWaiting() {
  std::lock_guard<std::mutex> guard(gKeyLock);
  return !gKeys.empty();
}

namespace {
bool isKeyboard(int fd) {
  unsigned long bits[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = {0};
  if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) {
    return false;
  }
  auto has = [&](int key) {
    return (bits[key / (8 * sizeof(unsigned long))] >> (key % (8 * sizeof(unsigned long)))) & 1;
  };
  return has(KEY_Q) && has(KEY_SPACE);
}
} // namespace

void readKeyboard(int fd) {
  input_event ev;
  while (gRunning) {
    const ssize_t n = read(fd, &ev, sizeof(ev));
    if (n != static_cast<ssize_t>(sizeof(ev))) {
      break;
    }
    if (ev.type == EV_KEY && ev.value != 2) {
      pushKey(ev.code, ev.value == 1);
    }
  }
  if (gRunning) {
    // The keyboard is gone: whatever it held must not stay held.
    std::lock_guard<std::mutex> guard(gKeyLock);
    gKeys.push_back({0, false, 0, true});
  }
}

std::vector<int> openKeyboards(const std::string &path, std::string *names) {
  std::vector<int> fds;
  std::vector<std::string> candidates;
  if (!path.empty()) {
    candidates.push_back(path);
  } else if (DIR *dir = opendir("/dev/input")) {
    while (dirent *entry = readdir(dir)) {
      if (std::strncmp(entry->d_name, "event", 5) == 0) {
        candidates.push_back(std::string("/dev/input/") + entry->d_name);
      }
    }
    closedir(dir);
  }
  for (const std::string &candidate : candidates) {
    // A path given by hand may be a pipe carrying the kernel's input_event
    // records (tests): opened read-write it never reports end of file.
    int fd = path.empty() ? -1 : open(candidate.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
      fd = open(candidate.c_str(), O_RDONLY | O_CLOEXEC);
    }
    if (fd < 0) {
      continue;
    }
    char name[80] = "?";
    if (isKeyboard(fd)) {
      ioctl(fd, EVIOCGNAME(sizeof(name)), name);
      // Keep the keys away from the console underneath while the tracker runs.
      if (ioctl(fd, EVIOCGRAB, 1) < 0) {
        std::fprintf(stderr, "bramble: %s is shared with the console, keys go there too\n", name);
      }
    } else if (!path.empty()) {
      std::snprintf(name, sizeof(name), "events from %s", candidate.c_str());
    } else {
      close(fd);
      continue;
    }
    *names += std::string(names->empty() ? "" : ", ") + name;
    fds.push_back(fd);
  }
  return fds;
}
} // namespace cb
