/*
 * SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-only
 *
 * Copyright (c) 2024 xiphonics, inc.
 *
 * Adapted from the picoTracker firmware
 * (sources/Adapters/adv/platform/platform.h), which is BSD-3-Clause; the
 * changes made for Bramble are GPL-3.0-only. See NOTICE.md.
 */
// Host replacement for the firmware's Adapters/adv/platform/platform.h.
// Shadows the STM32 header via include order; see engine/CMakeLists.txt.
#ifndef _PLATFORM_PICO_H_
#define _PLATFORM_PICO_H_

#include "System/Process/SysMutex.h"
#include <cstdint>

#ifndef UNUSED
#define UNUSED(x) ((void)(x))
#endif

uint32_t platform_get_rand();
void platform_reboot();
void platform_bootloader();
SysMutex *platform_mutex();
uint32_t millis(void);
uint32_t micros(void);
void platform_brightness(uint8_t value);
int16_t battery_health();

#endif
