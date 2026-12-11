// SPDX-License-Identifier: GPL-3.0-only
//
// Playing straight to a sound card through the kernel's PCM interface, with no
// library and no player program in between: the buffer is ours to size, and a
// card that goes away or comes back is something we see.

#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace cb {

class Pcm {
public:
  // DEVICE is "hw:CARD" or "hw:CARD,DEVICE" by number; empty picks the first
  // USB sound card (other cards only when named).
  // WHAT gets a line for the info page ("KA17 16 bit, 35 ms").
  bool Open(const std::string &device, std::string *what);
  bool IsOpen() const { return fd_ >= 0; }
  // Blocks until the card has taken the frames. False: the card is gone, and
  // the device is closed.
  bool Write(const int16_t *stereo, int frames);
  void Close();
  // From another thread: make a Write() that is stuck return, for good.
  void Abort();
  // Times the card ran dry since Open().
  int Dropouts() const { return dropouts_; }

private:
  bool openCard(int card, int device, std::string *what);

  std::atomic<int> fd_{-1};
  int bytesPerSample_ = 2;
  std::atomic<int> dropouts_{0};
  std::atomic<bool> aborted_{false};
  std::vector<uint8_t> converted_;
};

} // namespace cb
