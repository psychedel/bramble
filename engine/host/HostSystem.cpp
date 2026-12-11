// SPDX-License-Identifier: GPL-3.0-only
#include "HostSystem.h"
#include "platform.h"

#include <cstdio>

uint32_t HostSystem::randomState_ = 0x2545F491u;
uint32_t HostSystem::identitySeed_ = 0;

unsigned long HostSystem::GetClock() { return millis(); }

void HostSystem::GetBatteryState(BatteryState &state) {
  state.percentage = 100;
  state.voltage_mv = 4200;
  state.temperature_c = 25;
  state.charging = false;
  state.error = false;
}

void HostSystem::SystemPutChar(int c) { std::fputc(c, stderr); }

uint32_t HostSystem::Micros() { return micros(); }
uint32_t HostSystem::Millis() { return millis(); }

void HostSystem::SeedRandom(uint32_t seed) {
  randomState_ = seed ? seed : 0x2545F491u;
}

uint32_t HostSystem::NextRandom() {
  // xorshift32, same generator family as the firmware.
  uint32_t x = randomState_;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  randomState_ = x;
  return x;
}
