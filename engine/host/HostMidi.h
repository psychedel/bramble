// SPDX-License-Identifier: GPL-3.0-only
#ifndef PT_HOST_MIDI_H
#define PT_HOST_MIDI_H

#include "Services/Midi/MidiService.h"

#include <cstdint>
#include <vector>

// One MIDI message leaving the engine. `port` is 0 for the device's TRS
// output and 1 for its USB output; which of them is active follows the
// project/device MIDI settings exactly as on the hardware.
struct HostMidiOutEvent {
  uint8_t port;
  uint8_t length;
  uint8_t data[3];
};

class HostMidiOutDevice : public MidiOutDevice {
public:
  HostMidiOutDevice(const char *name, uint8_t port,
                    std::vector<HostMidiOutEvent> &sink);

  bool Init() override { return true; }
  void Close() override {}
  bool Start() override { return true; }
  void Stop() override {}
  void SendMessage(MidiMessage &m) override;
  void SendRawBytes(const uint8_t *data, uint8_t len) override;

private:
  uint8_t port_;
  std::vector<HostMidiOutEvent> &sink_;
};

class HostMidiInDevice : public MidiInDevice {
public:
  HostMidiInDevice(const char *name, MidiInputSource source);

  bool Start() override;
  void Stop() override;
  void poll() override {}

  // Feed raw MIDI bytes from the host (a MIDI port).
  void Feed(const uint8_t *data, size_t length);

protected:
  bool initDriver() override { return true; }
  void closeDriver() override {}
  bool startDriver() override { return true; }
  void stopDriver() override {}
  MidiInputSource getInputSource() const override { return source_; }

private:
  MidiInputSource source_;
};

class HostMidiService : public MidiService {
public:
  HostMidiService();

  HostMidiInDevice &TrsIn() { return trsIn_; }
  HostMidiInDevice &UsbIn() { return usbIn_; }

  // Messages sent since the last call to TakeOutput(). They belong to the
  // audio tick that was rendered most recently.
  std::vector<HostMidiOutEvent> &Output() { return output_; }

protected:
  void registerControlSurfaceInputs(IControlSurface &surface) override;

private:
  std::vector<HostMidiOutEvent> output_;
  HostMidiOutDevice trsOut_;
  HostMidiOutDevice usbOut_;
  HostMidiInDevice trsIn_;
  HostMidiInDevice usbIn_;
};

#endif
