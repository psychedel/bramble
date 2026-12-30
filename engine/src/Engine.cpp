// SPDX-License-Identifier: GPL-3.0-only
#include "ptcore/Engine.h"

#include "HostAudio.h"
#include "HostFileSystem.h"
#include "HostMidi.h"
#include "HostSystem.h"
#include "HostTimer.h"
#include "HostWindow.h"
#include "HostDisplay.h"
#include "platform.h"

#include "Adapters/adv/system/advSamplePool.h"
#include "Application/AppWindow.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Model/Config.h"
#include "Application/Model/Project.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Persistency/PersistencyService.h"
#include "Application/Player/Player.h"
#include "Application/Views/ModalDialogs/KeyboardModalView.h"
#include "Application/Views/ViewData.h"
#include "Services/Midi/MidiService.h"
#include "System/FileSystem/FileSystem.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>

namespace pt {

namespace {

HostAudio *gAudio = nullptr;
HostMidiService *gMidi = nullptr;
HostFileSystem *gFileSystem = nullptr;
AppWindow *gWindow = nullptr;

// The device runs its UI and audio as cooperative tasks that never interleave
// mid-operation. Host threads do, so every entry point takes this one lock.
std::recursive_mutex gLock;
using Guard = std::lock_guard<std::recursive_mutex>;

// Key repeat timings of the device (advEventManager.cpp).
constexpr uint32_t kKeyRepeatMs = 25;
constexpr uint32_t kKeyDelayMs = 500;
constexpr uint32_t kKeyKillMs = 5;
constexpr uint16_t kArrowButtons =
    kButtonLeft | kButtonRight | kButtonUp | kButtonDown;

void setError(std::string *error, const char *message) {
  if (error) {
    *error = message;
  }
}

Player *loadedPlayer() {
  Player *player = Player::GetExistingInstance();
  if (player == nullptr || player->GetProject() == nullptr ||
      player->GetViewData() == nullptr) {
    return nullptr;
  }
  return player;
}

// Power lost while the autosave was written leaves it empty or cut short, and
// the firmware then opens the project no more. It opens what was saved last if
// there is no autosave; what is left of this one stays beside it.
void putBrokenAutosaveAside(const std::string &project) {
  const auto folder = gFileSystem->Root() / "projects" / project;
  const auto file = folder / "autosave.dat";
  std::error_code ec;
  if (!std::filesystem::exists(file, ec) ||
      !std::filesystem::exists(folder / PROJECT_DATA_FILE, ec)) {
    return;
  }
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  const std::streamoff size = in.tellg();
  const std::streamoff tail = size < 64 ? size : 64;
  std::string end(static_cast<size_t>(tail < 0 ? 0 : tail), '\0');
  in.seekg(size - tail);
  in.read(end.data(), tail);
  if (end.find("</PICOTRACKER>") != std::string::npos ||
      end.find("<PICOTRACKER/>") != std::string::npos) {
    return;
  }
  in.close();
  std::filesystem::rename(file, folder / "bramble.autosave-broken", ec);
  std::fprintf(stderr, "the autosave of %s is broken: opening what was saved last\n", project.c_str());
}

} // namespace

Engine &Engine::Instance() {
  static Engine engine;
  return engine;
}

bool Engine::Boot(const BootOptions &options, std::string *error) {
  if (booted_) {
    setError(error, "engine already booted");
    return false;
  }

  std::error_code ec;
  if (!std::filesystem::is_directory(options.sdRoot, ec)) {
    setError(error, "sdRoot is not a directory");
    return false;
  }

  // Same order as advSystem::Boot(): MIDI has to exist before audio because
  // constructing the audio service reads the config, which applies MIDI
  // settings.
  HostSystem::SeedRandom(options.randomSeed);
  HostSystem::SetIdentitySeed(options.deviceIdentitySeed);
  System::Install(new HostSystem());
  I_GUIWindowFactory::Install(new HostGUIFactory());
  TimerService::Install(new HostTimerService());

  gFileSystem = new HostFileSystem(options.sdRoot);
  gFileSystem->SetReadOnly(options.readOnly);
  FileSystem::Install(gFileSystem);

  gMidi = new HostMidiService();
  MidiService::Install(gMidi);

  AudioSettings hint;
  hint.bufferSize_ = 1024;
  hint.preBufferCount_ = 8;
  gAudio = new HostAudio(hint);
  Audio::Install(gAudio);

  SamplePool::Install(new advSamplePool());

  // Application::Init(). The device also creates its standard folders here;
  // do the same unless the card is to be left untouched.
  PersistencyService::GetInstance();
  if (!options.readOnly) {
    for (const char *dir : {PROJECTS_DIR, SAMPLES_LIB_DIR, INSTRUMENTS_DIR,
                            RENDERS_DIR, THEMES_DIR, RECORDINGS_DIR}) {
      if (!gFileSystem->exists(dir)) {
        gFileSystem->makeDir(dir);
      }
    }
  }
  gAudio->Init();

  booted_ = true;
  if (!options.readOnly) {
    // All of them now: the tracker's own project browser loads without asking here.
    for (const std::string &project : ListProjects()) {
      putBrokenAutosaveAside(project);
    }
  }
  return true;
}

std::vector<std::string> Engine::ListProjects() {
  std::vector<std::string> names;
  if (!booted_) {
    return names;
  }
  std::error_code ec;
  const auto projects = gFileSystem->Root() / "projects";
  for (const auto &entry : std::filesystem::directory_iterator(projects, ec)) {
    if (!entry.is_directory(ec)) {
      continue;
    }
    // Same test as the device's project browser.
    if (std::filesystem::exists(entry.path() / PROJECT_DATA_FILE, ec)) {
      names.push_back(entry.path().filename().string());
    }
  }
  return names;
}

bool Engine::LoadProject(const std::string &name, std::string *error) {
  Guard guard(gLock);
  if (!booted_) {
    setError(error, "engine not booted");
    return false;
  }
  if (name.empty() || name.size() > MAX_PROJECT_NAME_LENGTH) {
    setError(error, "project name must be 1..16 characters");
    return false;
  }
  if (!PersistencyService::GetInstance()->Exists(name.c_str())) {
    setError(error, "no such project");
    return false;
  }

  projectLoaded_ = false;

  if (!windowCreated_) {
    // The device creates its window with the project to open and loads it on
    // the first UI frame; do the same.
    GUICreateWindowParams params;
    params.title = "picoTracker";
    gWindow = AppWindow::Create(params, name.c_str());
    windowCreated_ = true;
    HostWindow::Instance()->ClockTick();
    if (loadedPlayer() == nullptr) {
      setError(error, "failed to load project data");
      return false;
    }
  } else {
    if (Player *player = loadedPlayer()) {
      player->Stop();
    }
    std::snprintf(gWindow->projectName_, sizeof(gWindow->projectName_), "%s",
                  name.c_str());
    gWindow->originalProjectName_ = name.c_str();
    if (gWindow->LoadProject(name.c_str()) != AppWindow::LOAD_OK) {
      setError(error, "failed to load project data");
      return false;
    }
  }

  projectName_ = name;
  projectLoaded_ = true;
  return true;
}

std::string Engine::ProjectName() const {
  Guard guard(gLock);
  // The firmware's window keeps the name of what it has open.
  if (projectLoaded_ && gWindow != nullptr && gWindow->projectName_[0] != 0) {
    return gWindow->projectName_;
  }
  return projectName_;
}

int Engine::Tempo() const {
  Guard guard(gLock);
  Player *player = projectLoaded_ ? loadedPlayer() : nullptr;
  return player ? player->GetProject()->GetTempo() : 0;
}

void Engine::PlaySong(int songRow, bool stopAtEnd) {
  Guard guard(gLock);
  Player *player = projectLoaded_ ? loadedPlayer() : nullptr;
  if (player == nullptr) {
    return;
  }
  if (player->IsRunning()) {
    player->Stop();
  }
  if (songRow < 0) {
    songRow = 0;
  }
  if (songRow >= kSongRows) {
    songRow = kSongRows - 1;
  }
  // The player starts from the song cursor, as on the device.
  ViewData *viewData = player->GetViewData();
  viewData->songX_ = 0;
  viewData->songY_ = 0;
  viewData->songOffset_ = songRow;
  viewData->UpdateSongCursor(0, 0);
  player->SetSequencerMode(SM_SONG);
  player->Start(PM_SONG, false, MSM_AUDIO, stopAtEnd);
}

void Engine::Stop() {
  Guard guard(gLock);
  if (Player *player = projectLoaded_ ? loadedPlayer() : nullptr) {
    player->Stop();
  }
}

bool Engine::IsRunning() const {
  Guard guard(gLock);
  Player *player = projectLoaded_ ? loadedPlayer() : nullptr;
  return player && player->IsRunning();
}

bool Engine::HasTail() const {
  Guard guard(gLock);
  Player *player = projectLoaded_ ? loadedPlayer() : nullptr;
  return player && player->IsTailPlaying();
}

PlayPosition Engine::Position() const {
  Guard guard(gLock);
  PlayPosition position;
  for (int i = 0; i < kSongChannels; i++) {
    position.songRow[i] = position.chain[i] = position.phrase[i] = -1;
    position.phraseStep[i] = 0;
  }
  Player *player = projectLoaded_ ? loadedPlayer() : nullptr;
  if (player == nullptr) {
    return position;
  }
  position.playing = player->IsRunning();
  const ViewData *viewData = player->GetViewData();
  for (int i = 0; i < kSongChannels; i++) {
    if (!player->IsChannelPlaying(i)) {
      continue;
    }
    position.songRow[i] = viewData->songPlayPos_[i];
    if (viewData->currentPlayChain_[i] != 0xFF) {
      position.chain[i] = viewData->currentPlayChain_[i];
    }
    if (viewData->currentPlayPhrase_[i] != 0xFF) {
      position.phrase[i] = viewData->currentPlayPhrase_[i];
    }
    position.phraseStep[i] = viewData->phrasePlayPos_[i];
  }
  return position;
}

int Engine::RenderTick(const int16_t **frames, std::vector<MidiOut> *midi) {
  Guard guard(gLock);
  if (!projectLoaded_ || gAudio->Driver() == nullptr) {
    return 0;
  }
  const int count = gAudio->Driver()->RenderTick(frames);

  // On the device the audio task flushes MIDI right after queueing the
  // buffer, which is what keeps MIDI aligned with the audio.
  gMidi->Flush();
  auto &output = gMidi->Output();
  if (midi) {
    for (const HostMidiOutEvent &event : output) {
      MidiOut out{};
      out.port = event.port;
      out.length = event.length;
      out.data[0] = event.data[0];
      out.data[1] = event.data[1];
      out.data[2] = event.data[2];
      midi->push_back(out);
    }
  }
  output.clear();
  return count;
}

bool Engine::UiFrame() {
  Guard guard(gLock);
  if (!windowCreated_) {
    return false;
  }
  HostWindow::Instance()->ClockTick();
  const uint32_t generation = display_host_generation();
  const bool changed = generation != lastGeneration_;
  lastGeneration_ = generation;
  return changed;
}

// Port of advEventManager::ProcessInputEvent(): arrows auto-repeat while
// held, every other button reports only its edges.
void Engine::SetButtons(uint16_t held) {
  Guard guard(gLock);
  if (!windowCreated_) {
    return;
  }
  const uint16_t sendMask = static_cast<uint16_t>((held ^ buttonMask_) |
                                                  (held & kArrowButtons));
  const uint32_t now = millis();
  bool gotEvent = false;
  if (held == buttonMask_) {
    if (buttonRepeating_ && (now - buttonTime_) > kKeyRepeatMs) {
      gotEvent = sendMask != 0;
    }
    if (!buttonRepeating_ && (now - buttonTime_) > kKeyDelayMs) {
      gotEvent = sendMask != 0;
      if (gotEvent) {
        buttonRepeating_ = true;
      }
    }
  } else if ((now - buttonTime_) > kKeyKillMs) {
    gotEvent = sendMask != 0;
    if (gotEvent) {
      buttonRepeating_ = false;
    }
  }
  if (gotEvent) {
    buttonTime_ = millis();
    buttonMask_ = held;
    HostWindow::Instance()->ButtonChange(sendMask, held);
  }
}

void Engine::KeyDown(int key) {
  Guard guard(gLock);
  if (windowCreated_) {
    HostWindow::Instance()->KeyDown(key);
  }
}

bool Engine::EnteringName() const {
  Guard guard(gLock);
  return windowCreated_ && KeyboardModalView::IsOpen();
}

void Engine::KeyUp(int key) {
  Guard guard(gLock);
  if (windowCreated_) {
    HostWindow::Instance()->KeyUp(key);
  }
}

const uint32_t *Engine::Framebuffer() const {
  return display_host_framebuffer();
}

} // namespace pt

namespace pt {

// Mirrors Application::initProject(): reopen the project named in /.current,
// otherwise start on the untitled project, creating it when it is missing.
bool Engine::OpenDefaultProject(std::string *error) {
  if (!booted_) {
    if (error) {
      *error = "engine not booted";
    }
    return false;
  }
  PersistencyService *persist = PersistencyService::GetInstance();
  char name[MAX_PROJECT_NAME_LENGTH + 1] = {};
  if (persist->LoadCurrentProjectName(name) == PERSIST_LOAD_FAILED) {
    std::strcpy(name, UNNAMED_PROJECT_NAME);
  }
  if (!persist->Exists(name)) {
    std::strcpy(name, UNNAMED_PROJECT_NAME);
    if (persist->CreateProject() != PERSIST_SAVED) {
      if (error) {
        *error = "cannot create a new project (folder is read-only?)";
      }
      return false;
    }
  }
  return LoadProject(name, error);
}

// What the device does when it is switched off: stop everything and write
// autosave.dat, leaving the last explicit save alone.
void Engine::Shutdown() {
  Guard guard(gLock);
  if (windowCreated_ && gWindow != nullptr) {
    gWindow->PowerDown();
  }
}

} // namespace pt
