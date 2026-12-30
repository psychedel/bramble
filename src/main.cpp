// SPDX-License-Identifier: GPL-3.0-only
//
// bramble: the picoTracker Advance engine as an instrument on the ColorBerry.
//
//   bramble <sd-root> [project|-] [options]
//
// <sd-root> is a folder laid out like the Advance's SD card. "-" (the default)
// opens what the device opens at power-on.
//
//   --audio WHERE   "auto" (default): straight to the USB sound card, picked up
//                   when plugged in; "hw:N" that card; "none" runs silent;
//                   "file:PATH" keeps the sound in a file at clock speed (tests);
//                   anything else is a command that plays raw S16LE stereo
//                   44.1 kHz from stdin (e.g. aplay ... -)
//   --fb PATH       framebuffer to draw on (default /dev/fb0); "none" for no screen
//   --input PATH    keyboard event device (default: every keyboard found); "none";
//                   a pipe carrying the kernel's input_event records also works (tests)
//   --keys PATH     a key layout that changes the built-in one (see Keys.h);
//                   default: keys.conf beside the <sd-root> folder, if there
//   --print-keys    print the built-in layout and leave
//   --script "..."  press buttons from a list instead of a keyboard (tests):
//                   chords (NAV+RIGHT), key:X, page, wait, dump:file.bmp, sum:NAME, quit
//
// The parts: Keys (layout and keyboards), Sound and Pcm (sound card), Screen
// (framebuffer), Pane (help, scope, info), Script (tests), CbDisplay (the
// tracker's picture on this panel).

#include "App.h"
#include "CbDisplay.h"
#include "Keys.h"
#include "Led.h"
#include "Pane.h"
#include "Screen.h"
#include "Script.h"
#include "Sound.h"
#include "ptcore/Engine.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <linux/input.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace cb {
std::atomic<bool> gRunning{true};
} // namespace cb

using namespace cb;

namespace {

void onStopSignal(int) { gRunning = false; }

void onCrashSignal(int sig) {
  restoreConsole(); // ioctl is async-signal-safe
  std::signal(sig, SIG_DFL);
  raise(sig);
}

} // namespace

int main(int argc, char **argv) {
  if (argc == 2 && std::string(argv[1]) == "--print-keys") {
    std::fputs(defaultKeys(), stdout);
    return 0;
  }
  if (argc < 2) {
    std::fprintf(stderr, "usage: bramble <sd-root> [project|-] [--audio auto|hw:N|none|file:PATH|CMD] "
                         "[--fb PATH|none] [--input PATH|none] [--keys PATH] [--script \"...\"]\n"
                         "       bramble --print-keys\n");
    return 2;
  }
  std::string sdRoot = argv[1];
  std::string project = "-";
  std::string audio = "auto";
  std::string fbPath = "/dev/fb0";
  std::string inputPath;
  std::string script;
  std::string keysPath;
  bool useInput = true;
  for (int i = 2; i < argc; i++) {
    const std::string arg = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "%s needs a value\n", arg.c_str());
        std::exit(2);
      }
      return argv[++i];
    };
    if (arg == "--audio") {
      audio = value();
    } else if (arg == "--fb") {
      fbPath = value();
    } else if (arg == "--input") {
      inputPath = value();
      useInput = inputPath != "none";
      if (!useInput) {
        inputPath.clear();
      }
    } else if (arg == "--keys") {
      keysPath = value();
    } else if (arg == "--script") {
      script = value();
    } else if (arg[0] != '-' || arg == "-") {
      project = arg;
    } else {
      std::fprintf(stderr, "unknown option %s\n", arg.c_str());
      return 2;
    }
  }

  // The key layout: the built-in one, changed by the file if there is one.
  {
    const bool named = !keysPath.empty();
    if (!named) {
      keysPath = sdRoot + "/../keys.conf";
    }
    std::ifstream file(keysPath);
    if (file) {
      std::stringstream text;
      text << file.rdbuf();
      std::string error;
      if (!applyKeys(text.str(), &error)) {
        std::fprintf(stderr, "bramble: %s, %s\n", keysPath.c_str(), error.c_str());
        return 2;
      }
      std::fprintf(stderr, "bramble: keys from %s\n", keysPath.c_str());
    } else if (named) {
      std::fprintf(stderr, "bramble: cannot read %s\n", keysPath.c_str());
      return 2;
    }
  }

  std::signal(SIGINT, onStopSignal);
  std::signal(SIGTERM, onStopSignal);
  std::signal(SIGHUP, onStopSignal);
  std::signal(SIGQUIT, onStopSignal);
  std::signal(SIGPIPE, SIG_IGN);
  for (int sig : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL}) {
    std::signal(sig, onCrashSignal);
  }

  pt::BootOptions options;
  options.sdRoot = sdRoot;
  options.readOnly = false;
  pt::Engine &engine = pt::Engine::Instance();
  std::string error;
  if (!engine.Boot(options, &error) ||
      !(project == "-" ? engine.OpenDefaultProject(&error) : engine.LoadProject(project, &error))) {
    std::fprintf(stderr, "bramble: %s\n", error.c_str());
    return 1;
  }

  std::string keyboardNames;
  std::vector<int> keyboards;
  if (useInput) {
    keyboards = openKeyboards(inputPath, &keyboardNames);
  }
  std::fprintf(stderr, "bramble: project %s, keyboards: %s\n", engine.ProjectName().c_str(),
               keyboards.empty() ? "none" : keyboardNames.c_str());

  Screen screen;
  if (fbPath != "none" && !screen.Open(fbPath)) {
    std::fprintf(stderr, "bramble: cannot use %s as a 16 or 32 bit framebuffer\n", fbPath.c_str());
  }

  std::vector<std::thread> threads;
  threads.emplace_back(soundThread, audio);
  for (int fd : keyboards) {
    threads.emplace_back(readKeyboard, fd);
  }
  if (!script.empty()) {
    threads.emplace_back(scriptThread, script);
  }

  const auto started = Clock::now();
  // The tracker button each key holds down. Kept per key because two keys may
  // stand for one button (U and the trackpad, T and ENTER): letting one go
  // must not release the other.
  static uint16_t keyButton[KEY_MAX + 1];
  auto heldButtons = [&]() {
    uint16_t mask = 0;
    for (uint16_t button : keyButton) {
      mask |= button;
    }
    return mask;
  };
  uint16_t held = 0;                // tracker buttons held on the keyboard
  int typed[KEY_MAX + 1] = {0};     // the character each held key typed
  bool ctrlLeft = false, ctrlRight = false;
  bool textMode = false;
  Page page = Page::Help;
  bool pageDirty = true;
  int scriptPagesSeen = 0;
  int shownCpu = -1;
  std::string shownProject;
  int shownTempo = -1;
  // Text mode has its own light: the pane may be hidden or on another page.
  auto showTextMode = [&] {
    if (textMode) {
      setLed(255, 140, 0);
    } else {
      setLed(0, 0, 0);
    }
  };
  auto setTextMode = [&](bool on) {
    textMode = on;
    showTextMode();
    std::memset(keyButton, 0, sizeof(keyButton));
    held = 0;
    pageDirty = true;
  };
  bool naming = false;
  bool shownAudio = false;
  uint32_t shownGeneration = ~0u;
  int uiFrames = 0;
  auto lastUi = Clock::now();
  auto lastStatus = Clock::now();

  auto nextPage = [&]() {
    page = page == Page::Help    ? Page::Scope
           : page == Page::Scope ? Page::Info
           : page == Page::Info  ? Page::Hidden
                                 : Page::Help;
    cb_set_wide(page == Page::Hidden);
    pageDirty = true;
  };

  while (gRunning) {
    // One key change per pass: the engine debounces like the device's key
    // scanner and drops changes that come closer than 5 ms.
    KeyEvent ev;
    if (popKey(&ev)) {
      const Binding *binding = bindingFor(ev.code);
      const bool ctrl = ctrlLeft || ctrlRight;
      if (!ev.down && ev.typed == 0 && !ev.releaseAll) {
        // The driver adds 119 to a key's code while alt is on. Should alt
        // change between a key going down and up, the release comes under
        // the other code: let go of what was recorded under that one too.
        for (const int other : {ev.code + kAlt, ev.code - kAlt}) {
          if (other < 0 || other > KEY_MAX) {
            continue;
          }
          if (typed[other] != 0) {
            engine.KeyUp(typed[other]);
            typed[other] = 0;
          }
          if (keyButton[other] != 0) {
            keyButton[other] = 0;
            held = heldButtons();
          }
        }
      }
      if (ev.releaseAll) {
        for (int &character : typed) {
          if (character != 0) {
            engine.KeyUp(character);
            character = 0;
          }
        }
        std::memset(keyButton, 0, sizeof(keyButton));
        held = 0;
        ctrlLeft = ctrlRight = false;
      } else if (ev.typed != 0) {
        if (ev.down) {
          engine.KeyDown(ev.typed);
        } else {
          engine.KeyUp(ev.typed);
        }
      } else if (ev.code == KEY_LEFTCTRL) {
        ctrlLeft = ev.down;
      } else if (ev.code == KEY_RIGHTCTRL) {
        ctrlRight = ev.down;
      } else if (ctrl && ev.code == KEY_Q && ev.down) {
        gRunning = false;
      } else if (!ev.down && ev.code <= KEY_MAX && typed[ev.code] != 0) {
        // Whatever this key typed when it went down, that is what ends now.
        engine.KeyUp(typed[ev.code]);
        typed[ev.code] = 0;
      } else if (binding != nullptr && binding->act == Act::NextPage) {
        if (ev.down) {
          nextPage();
        }
      } else if (binding != nullptr && binding->act == Act::TextMode) {
        if (ev.down) {
          setTextMode(!textMode);
        }
      } else {
        // In text mode the letters type; arrows from the trackpad, ENTER and
        // the digits keep working.
        const int letter = textMode ? textModeChar(ev.code) : 0;
        if (letter != 0) {
          if (ev.down) {
            engine.KeyDown(letter);
            typed[ev.code] = letter;
          }
        } else if (binding != nullptr && binding->act == Act::Button) {
          const uint16_t button = static_cast<uint16_t>(binding->value);
          if (ev.code <= KEY_MAX) {
            keyButton[ev.code] = ev.down ? button : 0;
          }
          // A modifier let go while an arrow is still down: without this the
          // engine would see that arrow as a fresh press on its own and act
          // twice. The arrow counts again once it is pressed anew.
          if (!ev.down && (button & kModifierButtons) && !(heldButtons() & button)) {
            for (uint16_t &other : keyButton) {
              other &= static_cast<uint16_t>(~kArrowButtons);
            }
          }
          held = heldButtons();
        } else if (binding != nullptr && binding->act == Act::Char && ev.down) {
          engine.KeyDown(binding->value);
          if (ev.code <= KEY_MAX) {
            typed[ev.code] = binding->value;
          }
        }
      }
    }
    while (scriptPagesSeen < gScriptPages.load()) {
      scriptPagesSeen++;
      nextPage();
    }
    engine.SetButtons(held);

    const auto now = Clock::now();
    if (now - lastUi >= std::chrono::milliseconds(33)) {
      // Keep to 30 frames a second on average; after a long stall start anew.
      lastUi += std::chrono::milliseconds(33);
      if (now - lastUi > std::chrono::milliseconds(100)) {
        lastUi = now;
      }
      uiFrames++;
      engine.UiFrame();
      // The dialog for a name turns text mode on by itself, and off again.
      if (engine.EnteringName() != naming) {
        naming = !naming;
        setTextMode(naming);
      }

      if (now - lastStatus >= std::chrono::seconds(1)) {
        lastStatus = now;
        if (std::getenv("BRAMBLE_STATS")) {
          int st[5];
          cb_stats(st);
          std::fprintf(stderr, "stats/s: composes %d, cells %d, with graphics %d, full %d, pane %d\n",
                       st[0], st[1], st[2], st[3], st[4]);
        }
        // The header shows whole percents; the info page shows the clock.
        const SoundStatus sound = soundStatus();
        if ((sound.cpuPermille + 5) / 10 != (shownCpu + 5) / 10 || sound.alive != shownAudio ||
            engine.ProjectName() != shownProject || engine.Tempo() != shownTempo ||
            page == Page::Info) {
          pageDirty = true;
        }
      }
      // The scope moves on its own, at half the UI rate.
      if (page == Page::Scope && uiFrames % 2 == 0) {
        pageDirty = true;
      }
      if (pageDirty && page != Page::Hidden) {
        const SoundStatus sound = soundStatus();
        shownCpu = sound.cpuPermille;
        shownAudio = sound.alive;
        Status status;
        status.project = shownProject = engine.ProjectName();
        status.tempo = shownTempo = engine.Tempo();
        status.cpuPermille = shownCpu;
        status.audio = shownAudio;
        status.sound = sound.what;
        status.dropouts = sound.dropouts;
        status.realtime = sound.realtime;
        status.textMode = textMode;
        if (page == Page::Help) {
          drawHelp(status);
        } else if (page == Page::Scope) {
          drawScope(status);
        } else {
          drawInfo(status, started);
        }
      }
      pageDirty = false;

      const uint32_t generation = cb_generation();
      if (generation != shownGeneration) {
        shownGeneration = generation;
        int row0 = 0, row1 = 0;
        const uint32_t *frame = cb_frame_update(&row0, &row1);
        screen.Present(frame, row0, row1);
      }
      std::lock_guard<std::mutex> guard(gScriptLock);
      while (!gScriptDumps.empty()) {
        const std::string &request = gScriptDumps.front();
        if (request.rfind("sum:", 0) == 0) {
          // The tracker's part only: the pane shows the clock and the load.
          const uint32_t *frame = cb_frame();
          const int width = cb_wide() ? 396 : 198;
          uint32_t sum = 2166136261u;
          for (int y = 0; y < kCbHeight; y++) {
            for (int x = 0; x < width; x++) {
              sum = (sum ^ frame[y * kCbWidth + x]) * 16777619u;
            }
          }
          std::fprintf(stderr, "picture %s %08x\n", request.c_str() + 4, sum);
        } else {
          writeBmp(request, cb_frame());
        }
        gScriptDumps.pop_front();
      }
    }
    // Keys waiting (a fast swipe): hurry, but stay above the 5 ms debounce.
    std::this_thread::sleep_for(std::chrono::milliseconds(keysWaiting() ? 6 : 10));
  }

  // Leaving. First of all the text console comes back, so that nothing that
  // goes wrong from here on can leave the device blind; and from now on a
  // second signal ends the program at once.
  screen.Close();
  if (textMode) {
    setLed(0, 0, 0);
  }
  for (int sig : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) {
    std::signal(sig, SIG_DFL);
  }
  // The sound thread leaves its loop on its own. A card or a player that is
  // stuck must not hold up the save: give it a second, make it let go, give
  // it another, then save without it.
  auto waitForSound = [] {
    for (int i = 0; i < 100 && !soundDone(); i++) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  };
  waitForSound();
  if (!soundDone()) {
    soundAbort();
    waitForSound();
  }
  if (soundDone()) {
    threads[0].join();
  } else {
    threads[0].detach();
  }
  // Keyboard readers sit in read() until the next key and the script thread
  // may be asleep: they are not waited for, _Exit ends them.
  for (size_t i = 1; i < threads.size(); i++) {
    threads[i].detach();
  }
  engine.Shutdown();
  std::fprintf(stderr, "bramble: saved, bye\n");
  // The keys go back to the console last, and what was typed meanwhile
  // (ctrl+Q still held down) is thrown away rather than left for the shell.
  for (int fd : keyboards) {
    ioctl(fd, EVIOCGRAB, 0);
  }
  tcflush(STDIN_FILENO, TCIFLUSH);
  std::_Exit(0);
}
