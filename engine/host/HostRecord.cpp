// SPDX-License-Identifier: GPL-3.0-only
//
// Recording from line-in / mic is a hardware feature. On the host these
// report "nothing recorded" so the Record screen opens but stays idle. A host
// with an audio input can replace this file with a real implementation.

#include "Adapters/adv/audio/record.h"

uint16_t recordBuffer[RECORD_BUFFER_SIZE];

void Record(void *) {}
bool StartRecording(const char *, uint8_t, uint32_t) { return false; }
void StopRecording() {}
void CancelRecording() {}
void RequestStopRecording() {}
bool WaitForRecordingStop(uint32_t) { return true; }
void FinishStopRecording() {}
void StartMonitoring() {}
void StopMonitoring() {}
void SetInputSource(RecordSource) {}
void SetLineInGain(int32_t) {}
void SetMicGain(int32_t) {}
bool IsRecordingActive() { return false; }
bool IsSavingRecording() { return false; }
uint8_t GetSavingProgressPercent() { return 0; }
bool DidLastRecordingCaptureAudio() { return false; }
