// SPDX-License-Identifier: GPL-3.0-only
#ifndef PT_HOST_TIMER_H
#define PT_HOST_TIMER_H

#include "System/Timer/Timer.h"

// Like the hardware build, timers never fire on their own: the firmware's
// timer service is effectively inert on the Advance (see advTimer.cpp).
class HostTimer : public I_Timer {
public:
  void SetPeriod(float msec) override { period_ = msec; }
  bool Start() override { return false; }
  void Stop() override {}
  float GetPeriod() override { return period_; }

private:
  float period_ = -1.0f;
};

class HostTimerService : public TimerService {
public:
  I_Timer *CreateTimer() override;
  void TriggerCallback(int msec, timerCallback cb) override;
};

#endif
