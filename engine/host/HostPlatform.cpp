// SPDX-License-Identifier: GPL-3.0-only
//
// Free functions the firmware expects from its hardware platform layer.

#include "Adapters/adv/Core/Inc/firmware_info.h"
#include "Adapters/adv/system/critical_error_message.h"
#include "Adapters/adv/usb/usb_utils.h"
#include "Application/Model/FirmwareVersionCode.h"
#include "HostSystem.h"
#include "platform.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>

// As Adapters/adv/Core/Src/main.c has it.
extern "C" const firmware_info_t firmware_info = {
    .magic = 0xC0D31355,
    .length = 0,
    .version = FIRMWARE_VERSION,
    .crc32 = 0,
    .type = 0x00006677,
};

namespace {

// The firmware's mutex is a binary semaphore, but on the device every lock is
// taken from cooperative tasks. On the host the same thread can re-enter
// (render -> player -> mixer), so a recursive mutex keeps that legal.
class HostMutex : public SysMutex {
public:
  bool Lock() override {
    mutex_.lock();
    return true;
  }
  void Unlock() override { mutex_.unlock(); }

private:
  std::recursive_mutex mutex_;
};

const auto gStart = std::chrono::steady_clock::now();

} // namespace

SysMutex *platform_mutex() {
  static HostMutex mutex;
  return &mutex;
}

uint32_t micros(void) {
  return static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - gStart)
          .count());
}

uint32_t millis(void) {
  return static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - gStart)
          .count());
}

uint32_t platform_get_rand() { return HostSystem::NextRandom(); }
void platform_reboot() {}
void platform_bootloader() {}
void platform_brightness(uint8_t) {}
int16_t battery_health() { return 100; }

// USB: there is no USB stack on the host. MIDI goes through HostMidi instead.
extern "C" {
void sendUSBMidiMessage(const uint8_t *, uint8_t) {}
void pumpUSBMidiTxQueue(void) {}
void handleUSBInterrupts() {}
void resetUSBMidiSoftwareState(void) {}
bool usbHostMidiMounted(void) { return false; }
UsbHostControlSurfaceType usbHostControlSurfaceType(void) {
  return USB_HOST_CONTROL_SURFACE_NONE;
}
bool usbHostModeActive(void) { return false; }
bool usbHostDeviceEnumerated(void) { return false; }
bool usbHostEnumerationTimedOut(void) { return false; }
bool usbHostStartupFailed(void) { return false; }
void usbHostSetStartupFailed(bool) {}
uint32_t usbHostMidiDroppedTxCount(void) { return 0; }
void suppressDwc2OtgInt(void) {}
}

// The device shows this instead of the tracker and switches itself off.
extern "C" void critical_error_message(const ErrorBitmap *, const char *title,
                                       const char *const *lines, size_t count,
                                       int) {
  std::fprintf(stderr, "the tracker stopped: %s\n", title ? title : "");
  for (size_t i = 0; i < count; i++) {
    std::fprintf(stderr, "  %s\n", lines[i] ? lines[i] : "");
  }
  std::_Exit(1);
}
