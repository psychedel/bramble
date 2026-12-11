// SPDX-License-Identifier: GPL-3.0-only
#ifndef PT_HOST_SYSTEM_H
#define PT_HOST_SYSTEM_H

#include "System/System/System.h"

// Desktop stand-in for advSystem.
class HostSystem : public System {
public:
  unsigned long GetClock() override;
  void GetBatteryState(BatteryState &state) override;
  void SetDisplayBrightness(unsigned char) override {}
  void PostQuitMessage() override {}
  unsigned int GetMemoryUsage() override { return 0; }
  void PowerDown() override {}
  void SystemPutChar(int c) override;
  void SystemBootloader() override {}
  void SystemReboot() override {}
  uint32_t GetRandomNumber() override { return NextRandom(); }
  uint32_t GetDeviceIdentitySeed() override { return identitySeed_; }
  uint32_t Micros() override;
  uint32_t Millis() override;

  // The device seeds its RNG from hardware entropy, so CHN/RND differ on every
  // run. The host uses a fixed, settable seed so renders are repeatable.
  static void SeedRandom(uint32_t seed);
  static uint32_t NextRandom();

  // StarLoom's "signature" is derived from the unit's chip ID. Set this to the
  // seed of a physical unit to match its sound.
  static void SetIdentitySeed(uint32_t seed) { identitySeed_ = seed; }

private:
  static uint32_t randomState_;
  static uint32_t identitySeed_;
};

#endif
