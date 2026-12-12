// SPDX-License-Identifier: GPL-3.0-only
//
#include "Pane.h"

#include "CbDisplay.h"
#include "Keys.h"
#include "Sound.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <vector>

namespace cb {

namespace {

constexpr uint32_t kWhite = 0xFFFFFF, kYellow = 0xFFFF00, kCyan = 0x00FFFF, kGreen = 0x00FF00,
                   kRed = 0xFF0000, kBlack = 0x000000;

void drawHeader(const Status &s) {
  char line[64];
  std::snprintf(line, sizeof(line), "%-16.16s %3d bpm", s.project.c_str(), s.tempo);
  cb_pane_text(0, 0, line, kYellow);
  std::snprintf(line, sizeof(line), "cpu %2d%%  %s", (s.cpuPermille + 5) / 10,
                s.audio ? "sound on" : "NO SOUND");
  cb_pane_text(0, 1, line, s.audio ? kGreen : kRed);
}

// "Q alt  W nav ..." for one group of the key table.
std::string describe(Group group, const char *gap) {
  std::string out;
  for (const Binding &b : bindings()) {
    if (b.group == group) {
      out += (out.empty() ? "" : gap) + std::string(b.cap) + " " + b.what;
    }
  }
  return out;
}

std::string capOf(int button) {
  for (const Binding &b : bindings()) {
    if (b.act == Act::Button && b.value == button && b.group == kArrows) {
      return b.cap;
    }
  }
  return "?";
}

// The first key bound to a tracker button.
std::string capOfButton(int button) {
  for (const Binding &b : bindings()) {
    if (b.act == Act::Button && b.value == button && !b.cap.empty()) {
      return b.cap;
    }
  }
  return "?";
}

// The caps (or the note names) of one piano row, spaced so that the sharps
// sit between the whites they belong to.
std::string pianoRow(Group group, bool names) {
  std::string out = group == kSharp ? " " : "";
  // In the order of the notes, whatever the order of the layout's lines.
  for (const char note : std::string(group == kSharp ? "SDGHJ" : "ZXCVBNM")) {
    // No sharp between E and F: leave its place empty.
    if (note == 'G' && group == kSharp) {
      out += "  ";
    }
    std::string shown = " ";
    for (const Binding &b : bindings()) {
      if (b.group == group && b.value == note) {
        shown = names ? std::string(1, b.what[0]) : b.cap;
        break;
      }
    }
    out += " " + shown;
  }
  return out;
}

// What is printed on the first key that does this.
std::string capOfAct(Act act) {
  for (const Binding &b : bindings()) {
    if (b.act == act && !b.cap.empty()) {
      return b.cap;
    }
  }
  return "?";
}

std::string readLine(const char *path) {
  std::ifstream in(path);
  std::string line;
  std::getline(in, line);
  return line;
}

} // namespace

void drawHelp(const Status &s) {
  cb_pane_clear();
  drawHeader(s);
  if (s.textMode) {
    cb_pane_text(0, 3, "TEXT MODE", kBlack, kYellow);
    cb_pane_text(0, 4, ("letters type, " + capOfAct(Act::TextMode) + " to leave").c_str(), kWhite);
    cb_pane_text(0, 5, "trackpad arrows, ENTER", kWhite);
  } else {
    cb_pane_text(0, 3, describe(kModifiers, "  ").c_str(), kCyan);
    cb_pane_text(4, 4, capOf(pt::kButtonUp).c_str(), kWhite);
    cb_pane_text(2, 5, capOf(pt::kButtonLeft).c_str(), kWhite);
    cb_pane_text(6, 5, capOf(pt::kButtonRight).c_str(), kWhite);
    cb_pane_text(12, 5, "arrows", kWhite);
    cb_pane_text(4, 6, capOf(pt::kButtonDown).c_str(), kWhite);
    cb_pane_text(12, 6, "(trackpad too)", kWhite);
    cb_pane_text(0, 7, describe(kPlay, "   ").c_str(), kCyan);
  }
  cb_pane_text(0, 9, "notes", kYellow);
  cb_pane_text(0, 10, (pianoRow(kSharp, false) + "    sharps").c_str(), kWhite);
  cb_pane_text(0, 11, (pianoRow(kWhiteKeys, false) + "  " + pianoRow(kWhiteKeys, true)).c_str(),
               kWhite);
  cb_pane_text(0, 12, describe(kOctave, "   ").c_str(), kCyan);
  cb_pane_text(0, 13, describe(kClear, "  ").c_str(), kCyan);
  cb_pane_text(0, 15, "values", kYellow);
  cb_pane_text(0, 16, (capOfButton(pt::kButtonEnter) + "+arrows   change").c_str(), kWhite);
  cb_pane_text(0, 17, "alt+key 0-9   A-D F   # = E", kWhite);
  cb_pane_text(0, 19, "screens", kYellow);
  cb_pane_text(0, 20, (capOfButton(pt::kButtonNav) + "+arrows   move between").c_str(), kWhite);
  cb_pane_text(0, 22, (capOfAct(Act::NextPage) + " next page    " + capOfAct(Act::TextMode) + " text mode").c_str(),
               kCyan);
  cb_pane_text(0, 23, "ctrl+Q save and quit", kCyan);
}

void drawScope(const Status &s) {
  static std::vector<int16_t> mono;
  int peakLeft, peakRight;
  scopeSnapshot(&mono, &peakLeft, &peakRight);
  cb_pane_clear();
  drawHeader(s);

  // The wave of the last tick: one column per pixel, from its lowest to its
  // highest sample.
  constexpr int kTop = 30, kHalf = 60, kMid = kTop + kHalf;
  cb_pane_fill(0, kMid, kCbPaneW, 1, 0x0000FF);
  const int n = static_cast<int>(mono.size());
  for (int x = 0; x < kCbPaneW && n > 0; x++) {
    const int a = x * n / kCbPaneW, b = (x + 1) * n / kCbPaneW;
    int lo = 32767, hi = -32768;
    for (int i = a; i < b || i == a; i++) {
      lo = mono[static_cast<size_t>(i)] < lo ? mono[static_cast<size_t>(i)] : lo;
      hi = mono[static_cast<size_t>(i)] > hi ? mono[static_cast<size_t>(i)] : hi;
    }
    const int y0 = kMid - hi * kHalf / 32768, y1 = kMid - lo * kHalf / 32768;
    cb_pane_fill(x, y0, 1, y1 - y0 + 1, kGreen);
  }

  // Peak of each channel: green, yellow near full scale, red at it.
  const int peaks[2] = {peakLeft, peakRight};
  for (int ch = 0; ch < 2; ch++) {
    const int y = 170 + ch * 22;
    cb_pane_text(0, y / 10, ch == 0 ? "L" : "R", kWhite);
    const int width = peaks[ch] * (kCbPaneW - 14) / 32768;
    const uint32_t color = peaks[ch] >= 32000 ? kRed : (peaks[ch] >= 23000 ? kYellow : kGreen);
    cb_pane_fill(12, y + 1, width, 8, color);
  }
  cb_pane_text(0, 23, (capOfAct(Act::NextPage) + " next page").c_str(), kCyan);
}

void drawInfo(const Status &s, Clock::time_point started) {
  char line[64];
  cb_pane_clear();
  drawHeader(s);

  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  std::snprintf(line, sizeof(line), "time      %02d:%02d", local.tm_hour, local.tm_min);
  cb_pane_text(0, 3, line, kWhite);

  const long up = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - started).count();
  std::snprintf(line, sizeof(line), "session   %ld:%02ld:%02ld", up / 3600, up / 60 % 60, up % 60);
  cb_pane_text(0, 4, line, kWhite);

  // From the keyboard driver; an estimate from the voltage, so it sags under load.
  const std::string percent = readLine("/sys/firmware/beepy/battery_percent");
  const std::string volts = readLine("/sys/firmware/beepy/battery_volts");
  if (!percent.empty()) {
    std::snprintf(line, sizeof(line), "battery   %s%%  %.2f V", percent.c_str(), std::atof(volts.c_str()));
    cb_pane_text(0, 6, line, std::atoi(percent.c_str()) < 15 ? kRed : kWhite);
  } else {
    cb_pane_text(0, 6, "battery   n/a", kWhite);
  }

  std::ifstream meminfo("/proc/meminfo");
  std::string key;
  long value = 0, available = -1;
  while (meminfo >> key >> value) {
    if (key == "MemAvailable:") {
      available = value;
      break;
    }
    meminfo.ignore(64, '\n');
  }
  if (available >= 0) {
    std::snprintf(line, sizeof(line), "memory    %ld MB free", available / 1024);
    cb_pane_text(0, 7, line, kWhite);
  }

  std::snprintf(line, sizeof(line), "engine    %d.%d%% of a core", s.cpuPermille / 10, s.cpuPermille % 10);
  cb_pane_text(0, 9, line, kWhite);
  std::snprintf(line, sizeof(line), "sound     %.21s", s.audio ? s.sound.c_str() : "no sound card");
  cb_pane_text(0, 10, line, s.audio ? kWhite : kRed);
  cb_pane_text(0, 11, s.realtime ? "priority  real time" : "priority  normal", s.realtime ? kWhite : kYellow);
  if (s.dropouts > 0) {
    std::snprintf(line, sizeof(line), "dropouts  %d", s.dropouts);
    cb_pane_text(0, 12, line, kYellow);
  }
  cb_pane_text(0, 23, (capOfAct(Act::NextPage) + " next page").c_str(), kCyan);
}
} // namespace cb
