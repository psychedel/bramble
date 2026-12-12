// SPDX-License-Identifier: GPL-3.0-only
//
// The pane beside the tracker: help, scope, info.

#pragma once

#include "App.h"

#include <string>

namespace cb {

enum class Page { Help, Scope, Info, Hidden };

struct Status {
  std::string project;
  int tempo = 0;
  int cpuPermille = 0;
  bool audio = false;
  std::string sound; // where the sound goes, for the info page
  int dropouts = 0;
  bool realtime = false;
  bool textMode = false;
};

void drawHelp(const Status &s);
void drawScope(const Status &s);
void drawInfo(const Status &s, Clock::time_point started);

} // namespace cb
