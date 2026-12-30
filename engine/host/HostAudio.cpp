// SPDX-License-Identifier: GPL-3.0-only
#include "HostAudio.h"

#include "Services/Audio/AudioConstants.h"
#include "Services/Audio/AudioOutDriver.h"

#include <utility>

HostAudioDriver::HostAudioDriver(AudioSettings &settings)
    : AudioDriver(settings) {
  isPlaying_ = false;
}

bool HostAudioDriver::StartDriver() {
  renderedFrames_ = 0;
  return true;
}

double HostAudioDriver::GetStreamTime() {
  return static_cast<double>(renderedFrames_) / kAudioSampleRateHz;
}

int HostAudioDriver::RenderTick(const int16_t **frames) {
  if (!isPlaying_) {
    return 0;
  }

  // The pool is the device's double buffer. We consume each buffer as soon as
  // it is produced, so every slot is free before asking for the next one.
  for (int i = 0; i < SOUND_BUFFER_COUNT; i++) {
    pool_[i].empty_ = true;
  }
  hasData_ = false;

  OnNewBufferNeeded();

  if (!hasData_) {
    return 0;
  }

  const int produced =
      (poolQueuePosition_ + SOUND_BUFFER_COUNT - 1) % SOUND_BUFFER_COUNT;
  AudioBufferData &buffer = pool_[produced];
  const int frameCount = buffer.size_ / (2 * static_cast<int>(sizeof(short)));
  buffer.empty_ = true;
  renderedFrames_ += static_cast<uint64_t>(frameCount);

  // The Advance's output is wired left for right, and the firmware renders for
  // that (AudioVoice::processPan). Turn it back, to hear what it plays there.
  int16_t *samples = reinterpret_cast<int16_t *>(buffer.buffer_);
  for (int i = 0; i < frameCount; i++) {
    std::swap(samples[2 * i], samples[2 * i + 1]);
  }

  if (frames) {
    *frames = reinterpret_cast<const int16_t *>(buffer.buffer_);
  }
  return frameCount;
}

HostAudio::HostAudio(AudioSettings &hints) : Audio(hints) {}

void HostAudio::Init() {
  if (driver_ != nullptr) {
    return;
  }
  AudioSettings settings;
  settings.audioAPI_ = GetAudioAPI();
  settings.bufferSize_ = GetAudioBufferSize();
  settings.preBufferCount_ = GetAudioPreBufferCount();

  driver_ = new HostAudioDriver(settings);
  // AudioOutDriver owns the driver and deletes it in its destructor.
  AudioOutDriver *out = new AudioOutDriver(*driver_);
  AddOutput(*out);
}

void HostAudio::Close() {
  for (auto *out : Outputs()) {
    if (out) {
      out->Close();
    }
  }
}
