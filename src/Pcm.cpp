// SPDX-License-Identifier: GPL-3.0-only
//
#include "Pcm.h"

#include "ptcore/Engine.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>

#include <fcntl.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace cb {

namespace {

// How much sound waits in the card at most: this is the delay between a key
// and its note, so it is kept short. 1536 frames are 35 ms.
constexpr unsigned kBufferFrames = 1536;
constexpr unsigned kPeriodMin = 256;

void anyParams(snd_pcm_hw_params *p) {
  std::memset(p, 0, sizeof(*p));
  for (auto &mask : p->masks) {
    mask.bits[0] = mask.bits[1] = ~0u;
  }
  for (auto &interval : p->intervals) {
    interval.min = 0;
    interval.max = ~0u;
  }
  p->rmask = ~0u;
  p->info = ~0u;
}

void onlyBit(snd_pcm_hw_params *p, int param, unsigned bit) {
  snd_mask &mask = p->masks[param - SNDRV_PCM_HW_PARAM_FIRST_MASK];
  std::memset(mask.bits, 0, sizeof(mask.bits));
  mask.bits[bit >> 5] = 1u << (bit & 31);
}

void range(snd_pcm_hw_params *p, int param, unsigned low, unsigned high) {
  snd_interval &interval = p->intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
  interval.min = low;
  interval.max = high;
  interval.integer = 1;
}

unsigned valueOf(const snd_pcm_hw_params &p, int param) {
  return p.intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min;
}

std::string firstLine(const std::string &path) {
  std::ifstream in(path);
  std::string line;
  std::getline(in, line);
  return line;
}

} // namespace

bool Pcm::openCard(int card, int device, std::string *what) {
  char path[64];
  std::snprintf(path, sizeof(path), "/dev/snd/pcmC%dD%dp", card, device);
  // Non-blocking only for the open itself: a card in use must not hold us up.
  // The kernel takes note of the change at PREPARE, which follows below.
  const int fd = open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) {
    return false;
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);

  // The engine renders 16 bit; a card that only takes wider samples gets them
  // padded. Short buffer first, then whatever the card will do.
  static const struct {
    unsigned format;
    int bytes;
  } formats[] = {{SNDRV_PCM_FORMAT_S16_LE, 2}, {SNDRV_PCM_FORMAT_S32_LE, 4},
                 {SNDRV_PCM_FORMAT_S24_3LE, 3}};
  snd_pcm_hw_params params;
  bool found = false;
  // The kernel picks the shortest period and the longest buffer the ranges
  // allow, so every try bounds both.
  for (const unsigned cap : {kBufferFrames, 2 * kBufferFrames, 4 * kBufferFrames}) {
    for (const auto &format : formats) {
      if (found) {
        break;
      }
      anyParams(&params);
      onlyBit(&params, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
      onlyBit(&params, SNDRV_PCM_HW_PARAM_FORMAT, format.format);
      range(&params, SNDRV_PCM_HW_PARAM_CHANNELS, 2, 2);
      range(&params, SNDRV_PCM_HW_PARAM_RATE, pt::kSampleRate, pt::kSampleRate);
      range(&params, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, kPeriodMin, cap / 2);
      range(&params, SNDRV_PCM_HW_PARAM_BUFFER_SIZE, 2 * kPeriodMin, cap);
      if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &params) == 0) {
        bytesPerSample_ = format.bytes;
        found = true;
      }
    }
  }
  if (!found) {
    close(fd);
    return false;
  }
  const unsigned buffer = valueOf(params, SNDRV_PCM_HW_PARAM_BUFFER_SIZE);
  const unsigned period = valueOf(params, SNDRV_PCM_HW_PARAM_PERIOD_SIZE);

  snd_pcm_sw_params sw{};
  sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
  sw.period_step = 1;
  sw.avail_min = period;
  // Start once half the buffer is there, stop (and count a dropout) when it runs dry.
  sw.start_threshold = buffer / 2;
  sw.stop_threshold = buffer;
  if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0 || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
    close(fd);
    return false;
  }

  char card_dir[64];
  std::snprintf(card_dir, sizeof(card_dir), "/proc/asound/card%d/id", card);
  std::string name = firstLine(card_dir);
  char line[80];
  std::snprintf(line, sizeof(line), "%.12s %d bit, %u ms", name.empty() ? "card" : name.c_str(),
                bytesPerSample_ * 8, (buffer * 1000 + pt::kSampleRate / 2) / pt::kSampleRate);
  *what = line;
  dropouts_ = 0;
  fd_ = fd;
  return true;
}

bool Pcm::Open(const std::string &device, std::string *what) {
  Close();
  if (aborted_) {
    return false;
  }
  int card = -1, dev = 0;
  if (!device.empty()) {
    return std::sscanf(device.c_str(), "hw:%d,%d", &card, &dev) >= 1 && openCard(card, dev, what);
  }
  // USB cards only: on this device that is the DAC, the rest is HDMI.
  for (card = 0; card < 32; card++) {
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/asound/card%d/usbid", card);
    if (access(path, F_OK) == 0 && openCard(card, 0, what)) {
      return true;
    }
  }
  return false;
}

bool Pcm::Write(const int16_t *stereo, int frames) {
  const int fd = fd_;
  if (fd < 0) {
    return false;
  }
  const void *data = stereo;
  if (bytesPerSample_ != 2) {
    // 16 bit into the top of a wider sample, little endian.
    const size_t samples = static_cast<size_t>(frames) * 2;
    converted_.assign(samples * bytesPerSample_, 0);
    for (size_t i = 0; i < samples; i++) {
      uint8_t *out = converted_.data() + i * bytesPerSample_ + (bytesPerSample_ - 2);
      out[0] = static_cast<uint8_t>(stereo[i] & 0xFF);
      out[1] = static_cast<uint8_t>((stereo[i] >> 8) & 0xFF);
    }
    data = converted_.data();
  }
  const size_t frameBytes = static_cast<size_t>(bytesPerSample_) * 2;
  int left = frames;
  while (left > 0) {
    snd_xferi transfer{};
    transfer.buf = const_cast<char *>(static_cast<const char *>(data)) +
                   static_cast<size_t>(frames - left) * frameBytes;
    transfer.frames = static_cast<snd_pcm_uframes_t>(left);
    if (aborted_) {
      break;
    }
    if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &transfer) == 0) {
      left -= static_cast<int>(transfer.result);
      continue;
    }
    if (errno == EINTR) {
      continue;
    }
    if ((errno == EPIPE || errno == ESTRPIPE) && !aborted_) {
      // Ran dry (or the card slept): start over from here.
      dropouts_++;
      if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) == 0) {
        continue;
      }
    }
    break; // unplugged, or stopped from Abort()
  }
  if (left > 0) {
    Close();
    return false;
  }
  return true;
}

void Pcm::Abort() {
  aborted_ = true;
  const int fd = fd_;
  if (fd >= 0) {
    ioctl(fd, SNDRV_PCM_IOCTL_DROP);
  }
}

void Pcm::Close() {
  const int fd = fd_.exchange(-1);
  if (fd >= 0) {
    ioctl(fd, SNDRV_PCM_IOCTL_DROP);
    close(fd);
  }
}

} // namespace cb
