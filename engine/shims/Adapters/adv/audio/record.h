/*
 * SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-only
 *
 * Copyright (c) 2024 xiphonics, inc.
 *
 * Adapted from the picoTracker firmware (sources/Adapters/adv/audio/record.h).
 *
 * Inherited BSD-licensed material remains BSD-3-Clause.
 * New original contributions by xiphonics, inc. are GPL-3.0-only, as are the
 * changes made for Bramble. See NOTICE.md.
 */
// Host replacement for the firmware's Adapters/adv/audio/record.h.
// Same API without the FreeRTOS task plumbing; see host/HostRecord.cpp.
#ifndef _RECORD_H_
#define _RECORD_H_

#include <cstdint>

#define MAX_INT32 0xFFFFFFFF

#define RECORD_BUFFER_SIZE 35280 // Recording buffer is 200ms long
extern uint16_t recordBuffer[RECORD_BUFFER_SIZE];

#define LINEIN_GAIN_MINDB -6
#define LINEIN_GAIN_MAXDB 24
#define MIC_GAIN_MINDB 0
#define MIC_GAIN_MAXDB 20

enum RecordSource { AllOff, LineIn, Mic, USBIn };

void Record(void *);
bool StartRecording(const char *filename, uint8_t threshold,
                    uint32_t milliseconds);
void StopRecording();
void CancelRecording();
void RequestStopRecording();
bool WaitForRecordingStop(uint32_t timeoutMs);
void FinishStopRecording();
void StartMonitoring();
void StopMonitoring();
void SetInputSource(RecordSource source);
void SetLineInGain(int32_t gainDb);
void SetMicGain(int32_t gainDb);
bool IsRecordingActive();
bool IsSavingRecording();
uint8_t GetSavingProgressPercent();
bool DidLastRecordingCaptureAudio();

#endif
