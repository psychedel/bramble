// SPDX-License-Identifier: GPL-3.0-only
//
#include "Keys.h"

#include "App.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>

#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace cb {

const Binding *bindingFor(uint16_t code) {
  for (const Binding &b : kBindings) {
    if (b.code == code) {
      return &b;
    }
  }
  return nullptr;
}

uint16_t codeForButton(int button) {
  for (const Binding &b : kBindings) {
    if (b.act == Act::Button && b.value == button) {
      return b.code;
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
