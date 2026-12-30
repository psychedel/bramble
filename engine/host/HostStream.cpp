// SPDX-License-Identifier: GPL-3.0-only
//
// Reads for the instruments that stream samples from the card, in place of the
// firmware's Application/Instruments/SampleStreamService.cpp. Its version for
// computers reads on the spot, which would be in the sound thread; here, as on
// the device, a thread of its own reads and the sound thread only asks.

#include "Application/Instruments/SampleStreamService.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/I_File.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

namespace {

struct Request {
  std::string path;
  uint32_t offset = 0;
  void *destination = nullptr;
  uint32_t bytes = 0; // 0: close the file at path, or all of them
  std::atomic<uint8_t> *state = nullptr;
  std::atomic<uint16_t> *pending = nullptr;
};

struct OpenFile {
  std::string path;
  FileHandle file;
  uint64_t used = 0;
};

// Never destroyed: the thread runs until the program ends.
struct Reader {
  std::mutex mutex;
  std::condition_variable wake;
  std::array<Request, 16> queue; // as many as the device lets wait
  size_t first = 0, waiting = 0;
  bool accepting = true;
  std::array<OpenFile, 8> files;
  uint64_t uses = 0;
};

Reader &reader() {
  static Reader *r = new Reader();
  return *r;
}

bool fill(Reader &r, const Request &q) {
  OpenFile *slot = &r.files[0];
  for (OpenFile &f : r.files) {
    if (f.file && f.path == q.path) {
      slot = &f;
      break;
    }
    if (f.used < slot->used) {
      slot = &f;
    }
  }
  if (!slot->file || slot->path != q.path) {
    slot->file = FileSystem::GetInstance()->Open(q.path.c_str(), "r");
    slot->path = q.path;
  }
  slot->used = ++r.uses;
  if (slot->file && slot->file->Seek64(q.offset, SEEK_SET) &&
      slot->file->Read(q.destination, static_cast<int>(q.bytes)) == static_cast<int>(q.bytes)) {
    return true;
  }
  slot->file.reset();
  slot->used = 0;
  return false;
}

void run() {
  Reader &r = reader();
  for (;;) {
    Request q;
    {
      std::unique_lock<std::mutex> lock(r.mutex);
      r.wake.wait(lock, [&] { return r.waiting > 0; });
      q = std::move(r.queue[r.first]);
      r.first = (r.first + 1) % r.queue.size();
      r.waiting--;
    }
    bool done = true;
    if (q.bytes > 0) {
      done = fill(r, q);
    } else {
      for (OpenFile &f : r.files) {
        if (q.path.empty() || f.path == q.path) {
          f.file.reset();
          f.used = 0;
        }
      }
    }
    q.state->store(done ? 2 : 3, std::memory_order_release);
    q.pending->fetch_sub(1, std::memory_order_release);
  }
}

// One more request, if there is room.
bool ask(Request q, bool closing) {
  Reader &r = reader();
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    if (r.waiting == r.queue.size() || (!r.accepting && !closing)) {
      return false;
    }
    q.state->store(1, std::memory_order_relaxed);
    q.pending->fetch_add(1, std::memory_order_relaxed);
    r.queue[(r.first + r.waiting) % r.queue.size()] = std::move(q);
    r.waiting++;
  }
  r.wake.notify_one();
  return true;
}

// Close the file at path, or all of them, once what was asked before is read.
void close(const char *path) {
  std::atomic<uint8_t> state{0};
  std::atomic<uint16_t> pending{0};
  Request q;
  q.path = path ? path : "";
  q.state = &state;
  q.pending = &pending;
  while (!ask(q, true)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  SampleStreamService::Wait(pending);
}

} // namespace

bool SampleStreamService::Start() {
  static const bool started = [] {
    std::thread(run).detach();
    return true;
  }();
  return started;
}

bool SampleStreamService::Flush() {
  Start();
  {
    std::lock_guard<std::mutex> lock(reader().mutex);
    reader().accepting = false;
  }
  close(nullptr);
  return true;
}

void SampleStreamService::Resume() {
  std::lock_guard<std::mutex> lock(reader().mutex);
  reader().accepting = true;
}

bool SampleStreamService::Read(const char *path, uint32_t offset, void *destination, uint32_t bytes,
                               std::atomic<uint8_t> &state, std::atomic<uint16_t> &pending) {
  if (path == nullptr || destination == nullptr || bytes == 0) {
    return false;
  }
  Start();
  return ask({path, offset, destination, bytes, &state, &pending}, false);
}

void SampleStreamService::Wait(std::atomic<uint16_t> &pending) {
  while (pending.load(std::memory_order_acquire) != 0) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

void SampleStreamService::Release(std::atomic<uint16_t> &pending, const char *path) {
  Wait(pending);
  Start();
  close(path);
}
