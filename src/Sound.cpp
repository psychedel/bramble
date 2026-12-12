// SPDX-License-Identifier: GPL-3.0-only
//
#include "Sound.h"

#include "App.h"
#include "Pcm.h"
#include "ptcore/Engine.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#include <fcntl.h>
#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

namespace cb {

namespace {

std::atomic<int> gCpuPermille{0};
std::atomic<bool> gAlive{false};
std::atomic<bool> gDone{false};
std::atomic<bool> gRealtime{false};
std::atomic<int> gPlayerPid{-1}; // the player's process group, while it runs
Pcm gPcm;

std::mutex gWhatLock;
std::string gWhat;

void setWhat(const std::string &what) {
  std::lock_guard<std::mutex> guard(gWhatLock);
  gWhat = what;
}

struct ScopeData {
  std::mutex lock;
  std::vector<int16_t> mono;
  int peakLeft = 0, peakRight = 0;
} gScope;

void feedScope(const int16_t *pcm, int frames) {
  std::lock_guard<std::mutex> guard(gScope.lock);
  gScope.mono.resize(static_cast<size_t>(frames));
  int left = 0, right = 0;
  for (int i = 0; i < frames; i++) {
    const int l = pcm[2 * i], r = pcm[2 * i + 1];
    gScope.mono[static_cast<size_t>(i)] = static_cast<int16_t>((l + r) / 2);
    left = std::abs(l) > left ? std::abs(l) : left;
    right = std::abs(r) > right ? std::abs(r) : right;
  }
  gScope.peakLeft = left;
  gScope.peakRight = right;
}

// Start a player program with a pipe that holds no more than a few
// milliseconds, so that what is rendered is heard right away.
int startPlayer(const std::string &command, pid_t *pid) {
  int fds[2];
  if (pipe(fds) < 0) {
    return -1;
  }
  *pid = fork();
  if (*pid < 0) {
    close(fds[0]);
    close(fds[1]);
    return -1;
  }
  if (*pid == 0) {
    // A group of its own, so that a stuck player can be ended whole on exit.
    setpgid(0, 0);
    dup2(fds[0], STDIN_FILENO);
    close(fds[0]);
    close(fds[1]);
    execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char *>(nullptr));
    _exit(127);
  }
  setpgid(*pid, *pid);
  close(fds[0]);
  if (fcntl(fds[1], F_SETPIPE_SZ, 4096) < 0) {
    std::fprintf(stderr, "bramble: the pipe to the player stays large, sound will lag\n");
  }
  return fds[1];
}

// All of it went into the pipe; false when the player is gone.
bool writeAll(int fd, const int16_t *pcm, int frames) {
  const char *data = reinterpret_cast<const char *>(pcm);
  size_t left = static_cast<size_t>(frames) * 4;
  while (left > 0) {
    const ssize_t n = write(fd, data, left);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      return false;
    }
    data += n;
    left -= static_cast<size_t>(n);
  }
  return true;
}

} // namespace

void soundThread(std::string target) {
  using namespace std::chrono_literals;
  enum class To { Card, Nowhere, File, Player };
  const To to = (target.empty() || target == "auto" || target.rfind("hw:", 0) == 0) ? To::Card
                : target == "none"                                                   ? To::Nowhere
                : target.rfind("file:", 0) == 0                                      ? To::File
                                                                                     : To::Player;
  const std::string card = to == To::Card && target.rfind("hw:", 0) == 0 ? target : "";

  int file = -1, pipeOut = -1;
  pid_t pid = -1;
  if (to == To::File) {
    file = open(target.c_str() + 5, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (file < 0) {
      std::fprintf(stderr, "bramble: cannot write %s\n", target.c_str() + 5);
    }
    setWhat("to a file");
  }

  // Sound comes first: ask for real-time priority, carry on without it. Asked
  // for before a player starts, so that the player gets it too.
  sched_param param{};
  param.sched_priority = 20;
  gRealtime = sched_setscheduler(0, SCHED_FIFO, &param) == 0;
  if (!gRealtime) {
    // Usually the rtprio limit: see the README. Sound still plays, but other
    // programs can then make it stutter.
    std::fprintf(stderr, "bramble: no real-time priority for sound\n");
  }

  if (to == To::Player) {
    pipeOut = startPlayer(target, &pid);
    gPlayerPid = pid;
    setWhat("through a player");
  }
  gAlive = pipeOut >= 0 || file >= 0;

  pt::Engine &engine = pt::Engine::Instance();
  double renderSeconds = 0, audioSeconds = 0;
  auto next = Clock::now();
  auto nextOpen = Clock::now();
  bool announced = false;
  while (gRunning) {
    const int16_t *pcm = nullptr;
    const auto t0 = Clock::now();
    const int frames = engine.RenderTick(&pcm);
    renderSeconds += std::chrono::duration<double>(Clock::now() - t0).count();
    audioSeconds += static_cast<double>(frames) / pt::kSampleRate;
    if (audioSeconds >= 1.0) {
      gCpuPermille = static_cast<int>(1000.0 * renderSeconds / audioSeconds);
      renderSeconds = audioSeconds = 0;
    }
    if (frames <= 0) {
      // Nothing to render (no project): do not spin.
      std::this_thread::sleep_for(5ms);
      next = Clock::now();
      continue;
    }
    feedScope(pcm, frames);

    bool taken = false;
    if (to == To::Card) {
      // No card (yet, or any more): look again once a second.
      if (!gPcm.IsOpen() && Clock::now() >= nextOpen) {
        nextOpen = Clock::now() + 1s;
        std::string what;
        if (gPcm.Open(card, &what)) {
          std::fprintf(stderr, "bramble: sound to %s\n", what.c_str());
          setWhat(what);
          gAlive = true;
        } else if (!announced) {
          std::fprintf(stderr, "bramble: no sound card, waiting for one\n");
        }
        announced = true;
      }
      if (gPcm.IsOpen()) {
        taken = gPcm.Write(pcm, frames);
        if (!taken && gRunning) {
          std::fprintf(stderr, "bramble: the sound card went away\n");
          gAlive = false;
          nextOpen = Clock::now() + 1s;
        }
      }
    } else if (pipeOut >= 0) {
      taken = writeAll(pipeOut, pcm, frames);
      if (!taken) {
        // The player went away: keep the tracker running.
        close(pipeOut);
        pipeOut = -1;
        gAlive = false;
      }
    }
    if (taken) {
      next = Clock::now();
      continue;
    }
    if (file >= 0) {
      (void)!write(file, pcm, static_cast<size_t>(frames) * 4);
    }
    // Nobody is pulling the sound: keep time with the clock instead.
    next += std::chrono::microseconds(static_cast<long long>(frames) * 1000000 / pt::kSampleRate);
    if (next < Clock::now() - 200ms) {
      next = Clock::now();
    }
    std::this_thread::sleep_until(next);
  }
  gPcm.Close();
  if (file >= 0) {
    close(file);
  }
  if (pipeOut >= 0) {
    close(pipeOut);
  }
  if (pid > 0) {
    int status = 0;
    waitpid(pid, &status, 0);
  }
  gPlayerPid = -1;
  gDone = true;
}

bool soundDone() { return gDone; }

void soundAbort() {
  const int player = gPlayerPid;
  if (player > 0) {
    kill(-player, SIGKILL);
  }
  gPcm.Abort();
}

SoundStatus soundStatus() {
  SoundStatus status;
  status.alive = gAlive;
  status.cpuPermille = gCpuPermille;
  status.dropouts = gPcm.Dropouts();
  status.realtime = gRealtime;
  std::lock_guard<std::mutex> guard(gWhatLock);
  status.what = gWhat;
  return status;
}

void scopeSnapshot(std::vector<int16_t> *mono, int *peakLeft, int *peakRight) {
  std::lock_guard<std::mutex> guard(gScope.lock);
  *mono = gScope.mono;
  *peakLeft = gScope.peakLeft;
  *peakRight = gScope.peakRight;
}

} // namespace cb
