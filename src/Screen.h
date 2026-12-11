// SPDX-License-Identifier: GPL-3.0-only
//
// The panel through the framebuffer, and the text console underneath it.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cb {

// Give the text console back, if it was taken. Safe in a signal handler.
void restoreConsole();

struct Screen {
  int fd = -1;
  int width = 0, height = 0, bpp = 0, stride = 0;
  std::vector<uint8_t> buffer;
  // False when PATH is not a 16 or 32 bit framebuffer; drawing is then skipped.
  bool Open(const std::string &path);
  // Send the panel rows [row0, row1) of the picture.
  void Present(const uint32_t *frame, int row0, int row1);
  void Close();
};

// The picture as a 24-bit BMP file (tests, screenshots).
bool writeBmp(const std::string &path, const uint32_t *frame);

} // namespace cb
