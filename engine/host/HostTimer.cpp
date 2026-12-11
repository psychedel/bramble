// SPDX-License-Identifier: GPL-3.0-only
#include "HostTimer.h"

I_Timer *HostTimerService::CreateTimer() {
  static HostTimer timer;
  timer.Stop();
  timer.SetPeriod(-1.0f);
  return &timer;
}

void HostTimerService::TriggerCallback(int, timerCallback) {}
