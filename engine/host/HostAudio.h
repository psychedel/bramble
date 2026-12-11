// SPDX-License-Identifier: GPL-3.0-only
#ifndef PT_HOST_AUDIO_H
#define PT_HOST_AUDIO_H

#include "Services/Audio/Audio.h"
#include "Services/Audio/AudioDriver.h"

#include <cstdint>

// The firmware pushes audio: a DAC interrupt asks for the next buffer, and one
// buffer is exactly one sequencer tick (1/24 beat). On the host the roles are
// reversed -- whoever owns the audio callback pulls ticks out of the engine
// with RenderTick().
class HostAudioDriver : public AudioDriver {
public:
  explicit HostAudioDriver(AudioSettings &settings);

  bool InitDriver() override { return true; }
  void CloseDriver() override {}
  bool StartDriver() override;
  void StopDriver() override {}
  bool Interlaced() override { return true; }
  int GetPlayedBufferPercentage() override { return 0; }
  double GetStreamTime() override;

  // Runs one sequencer tick and returns its interleaved stereo frames
  // (44.1 kHz, 16-bit, already clipped exactly like the device's DAC feed).
  // The pointer stays valid until the next call. Returns the frame count, or
  // 0 when the engine is not running.
  int RenderTick(const int16_t **frames);

private:
  uint64_t renderedFrames_ = 0;
};

class HostAudio : public Audio {
public:
  explicit HostAudio(AudioSettings &hints);

  void Init() override;
  void Close() override;

  HostAudioDriver *Driver() { return driver_; }

private:
  HostAudioDriver *driver_ = nullptr;
};

#endif
