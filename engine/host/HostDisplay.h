// SPDX-License-Identifier: GPL-3.0-only
//
// What the engine asks of the display besides the firmware's own interface
// (Adapters/adv/display/display.h).
#ifndef PT_HOST_DISPLAY_H
#define PT_HOST_DISPLAY_H

#include <cstdint>

extern "C" {
// The composed picture; its size and pixel format are the display's own.
const uint32_t *display_host_framebuffer(void);
// Incremented every time pixels change.
uint32_t display_host_generation(void);
}

#endif
