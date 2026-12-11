// SPDX-License-Identifier: GPL-3.0-only
//
// Host replacement for the STM32 timer header used by System/Console/Trace.cpp
// to timestamp log lines.
#ifndef PT_HOST_TIM_H
#define PT_HOST_TIM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C++" {
uint32_t micros(void);
}
#endif

struct PtHostTimHandle {
  int unused;
};
static struct PtHostTimHandle htim2 __attribute__((unused));

#define __HAL_TIM_GET_COUNTER(handle) ((void)(handle), micros())

#endif
