// SPDX-License-Identifier: GPL-3.0-only
//
#include "Screen.h"

#include "CbDisplay.h"

#include <cstring>
#include <fstream>
#include <string>

#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace cb {

namespace {
// The tty switched to graphics mode, or -1. Kept global so that a crash can
// give the text console back: without that the device would be left blind.
int gTty = -1;
} // namespace

void restoreConsole() {
  if (gTty >= 0) {
    ioctl(gTty, KDSETMODE, KD_TEXT);
  }
}

bool Screen::Open(const std::string &path) {
  fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    return false;
  }
  fb_var_screeninfo var{};
  fb_fix_screeninfo fix{};
  if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) {
    close(fd);
    fd = -1;
    return false;
  }
  width = static_cast<int>(var.xres);
  height = static_cast<int>(var.yres);
  bpp = static_cast<int>(var.bits_per_pixel);
  stride = static_cast<int>(fix.line_length);
  buffer.assign(static_cast<size_t>(stride) * height, 0);
  if (bpp != 32 && bpp != 16) {
    close(fd);
    fd = -1;
    return false;
  }
  // Stop the text console from drawing over the picture.
  if (isatty(STDIN_FILENO) && ioctl(STDIN_FILENO, KDSETMODE, KD_GRAPHICS) == 0) {
    gTty = STDIN_FILENO;
  } else {
    // Started from tmux or over ssh: the console in front is not ours, and the
    // kernel asks for a capability then (tools/cb.sh install gives it).
    std::string name;
    std::getline(std::ifstream("/sys/class/tty/tty0/active"), name);
    const int tty = open(("/dev/" + name).c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (tty >= 0 && ioctl(tty, KDSETMODE, KD_GRAPHICS) == 0) {
      gTty = tty;
    } else if (tty >= 0) {
      close(tty);
    }
  }
  return true;
}

void Screen::Present(const uint32_t *frame, int row0, int row1) {
  row1 = row1 > height ? height : (row1 > kCbHeight ? kCbHeight : row1);
  if (fd < 0 || row0 >= row1) {
    return;
  }
  for (int y = row0; y < row1; y++) {
    uint8_t *row = buffer.data() + static_cast<size_t>(y) * stride;
    for (int x = 0; x < width && x < kCbWidth; x++) {
      const uint32_t c = frame[y * kCbWidth + x];
      if (bpp == 32) {
        std::memcpy(row + x * 4, &c, 4);
      } else {
        const uint16_t v = static_cast<uint16_t>((((c >> 19) & 0x1F) << 11) |
                                                 (((c >> 10) & 0x3F) << 5) | ((c >> 3) & 0x1F));
        std::memcpy(row + x * 2, &v, 2);
      }
    }
  }
  const size_t offset = static_cast<size_t>(row0) * stride;
  (void)!pwrite(fd, buffer.data() + offset, static_cast<size_t>(row1 - row0) * stride,
                static_cast<off_t>(offset));
}

void Screen::Close() {
  restoreConsole();
  gTty = -1;
  if (fd >= 0) {
    close(fd);
    fd = -1;
  }
}

bool writeBmp(const std::string &path, const uint32_t *frame) {
  std::ofstream out(path, std::ios::binary);
  if (!out) {
    return false;
  }
  auto put = [&](uint32_t v, int n) {
    for (int i = 0; i < n; i++) {
      out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
    }
  };
  const uint32_t bytes = kCbWidth * kCbHeight * 3;
  out.write("BM", 2);
  put(54 + bytes, 4); put(0, 4); put(54, 4); put(40, 4);
  put(kCbWidth, 4); put(kCbHeight, 4); put(1, 2); put(24, 2); put(0, 4);
  put(bytes, 4); put(2835, 4); put(2835, 4); put(0, 4); put(0, 4);
  for (int y = kCbHeight - 1; y >= 0; y--) {
    for (int x = 0; x < kCbWidth; x++) {
      const uint32_t c = frame[y * kCbWidth + x];
      out.put(static_cast<char>(c & 0xFF));
      out.put(static_cast<char>((c >> 8) & 0xFF));
      out.put(static_cast<char>((c >> 16) & 0xFF));
    }
  }
  return static_cast<bool>(out);
}
} // namespace cb
