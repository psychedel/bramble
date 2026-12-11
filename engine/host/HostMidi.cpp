// SPDX-License-Identifier: GPL-3.0-only
#include "HostMidi.h"

HostMidiOutDevice::HostMidiOutDevice(const char *name, uint8_t port,
                                     std::vector<HostMidiOutEvent> &sink)
    : MidiOutDevice(name), port_(port), sink_(sink) {}

void HostMidiOutDevice::SendMessage(MidiMessage &m) {
  HostMidiOutEvent event{};
  event.port = port_;
  event.data[0] = m.status_;
  event.length = 1;
  // System real-time messages are one byte; program change and channel
  // pressure carry one data byte; every other channel message carries two.
  if (m.status_ < 0xF0) {
    const uint8_t type = m.status_ & 0xF0;
    event.data[1] = m.data1_;
    event.length = 2;
    if (type != 0xC0 && type != 0xD0) {
      event.data[2] = m.data2_;
      event.length = 3;
    }
  }
  sink_.push_back(event);
}

void HostMidiOutDevice::SendRawBytes(const uint8_t *data, uint8_t len) {
  for (uint8_t offset = 0; offset < len;) {
    HostMidiOutEvent event{};
    event.port = port_;
    while (offset < len && event.length < 3) {
      event.data[event.length++] = data[offset++];
    }
    sink_.push_back(event);
  }
}

HostMidiInDevice::HostMidiInDevice(const char *name, MidiInputSource source)
    : MidiInDevice(name), source_(source) {}

bool HostMidiInDevice::Start() {
  isRunning_ = true;
  return true;
}

void HostMidiInDevice::Stop() { isRunning_ = false; }

void HostMidiInDevice::Feed(const uint8_t *data, size_t length) {
  for (size_t i = 0; i < length; ++i) {
    processMidiData(data[i]);
  }
}

HostMidiService::HostMidiService()
    : trsOut_("MIDI OUT", 0, output_), usbOut_("USB", 1, output_),
      trsIn_("MIDI IN", MidiInputSource::Trs),
      usbIn_("USB MIDI IN", MidiInputSource::Usb) {
  outList_.push_back(&trsOut_);
  outList_.push_back(&usbOut_);
  registerUsbControlSurfaceOutDevice(usbOut_);
  inList_.push_back(&trsIn_);
  inList_.push_back(&usbIn_);
}

void HostMidiService::registerControlSurfaceInputs(IControlSurface &surface) {
  surface.RegisterMidiInput(usbIn_);
}
