// SPDX-License-Identifier: GPL-3.0-only
//
#include "Led.h"

#include <cstdio>

#include <fcntl.h>
#include <unistd.h>

namespace cb {

namespace {

bool put(const char *name, int value) {
  char path[64], text[8];
  std::snprintf(path, sizeof(path), "/sys/firmware/beepy/%s", name);
  const int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0) {
    return false;
  }
  const int length = std::snprintf(text, sizeof(text), "%d", value);
  const bool ok = write(fd, text, static_cast<size_t>(length)) == length;
  close(fd);
  return ok;
}

} // namespace

void setLed(int red, int green, int blue) {
  if (red == 0 && green == 0 && blue == 0) {
    put("led", 0);
    return;
  }
  // The colour is taken over when "led" is written.
  if (put("led_red", red) && put("led_green", green) && put("led_blue", blue)) {
    put("led", 1);
  }
}

} // namespace cb
