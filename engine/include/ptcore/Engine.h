// SPDX-License-Identifier: GPL-3.0-only
//
// ptcore: the picoTracker Advance firmware running on a computer.
//
// This header is the only thing a program using the engine includes. It deliberately exposes no firmware types, so the
// host side does not need the firmware's include paths or build flags.
//
// Threading: every call takes one internal lock, so RenderTick() may run on
// an audio thread while the UI calls (UiFrame, SetButtons) run on another.
// Read Framebuffer() from the thread that calls UiFrame(). Boot() must finish
// before any other thread touches the engine.

#ifndef PTCORE_ENGINE_H
#define PTCORE_ENGINE_H

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace pt {

constexpr int kSampleRate = 44100; // fixed by the firmware's DSP
constexpr int kSongChannels = 8;
constexpr int kSongRows = 256;
constexpr int kTicksPerBeat = 24; // one rendered tick == one MIDI clock pulse
constexpr int kTicksPerStep = 6;  // default groove; a step is a 1/16 note
constexpr int kMaxTickFrames = 1875;

constexpr int kScreenWidth = 720; // the Advance's LCD, in pixels
constexpr int kScreenHeight = 720;
constexpr int kUiFrameRateHz = 30;

// The device's buttons. Combine with | for SetButtons().
enum Button : uint16_t {
  kButtonLeft = 1 << 0,
  kButtonDown = 1 << 1,
  kButtonRight = 1 << 2,
  kButtonUp = 1 << 3,
  kButtonAlt = 1 << 4,
  kButtonEdit = 1 << 5,
  kButtonEnter = 1 << 6,
  kButtonNav = 1 << 7,
  kButtonPlay = 1 << 8,
};

constexpr int kKeyBackspace = 8;
constexpr int kKeyDelete = 46;

struct MidiOut {
  uint8_t port;   // 0 = TRS out, 1 = USB out (as configured on the device)
  uint8_t length; // 1..3
  uint8_t data[3];
};

struct BootOptions {
  // Folder laid out like the device's SD card (contains "projects/").
  std::filesystem::path sdRoot;

  // When true nothing is ever written below sdRoot: no saves, no autosave, no
  // default config. Use it to look at a card without touching it.
  bool readOnly = true;

  // Seed for the CHN/RND commands. The device seeds from hardware entropy and
  // therefore never plays those the same way twice; a fixed seed makes host
  // renders repeatable.
  uint32_t randomSeed = 1;

  // StarLoom's "signature" depends on the unit's chip ID. 0 is a neutral
  // default; set a specific unit's seed to match that unit.
  uint32_t deviceIdentitySeed = 0;
};

struct PlayPosition {
  bool playing = false;
  int songRow[kSongChannels];   // -1 when the channel is idle
  int chain[kSongChannels];     // 0..0xFE, -1 when idle
  int phrase[kSongChannels];    // 0..0xFE, -1 when idle
  int phraseStep[kSongChannels];
};

// The firmware is built from process-wide singletons, so there can be exactly
// one Engine per process.
class Engine {
public:
  static Engine &Instance();

  Engine(const Engine &) = delete;
  Engine &operator=(const Engine &) = delete;

  // Installs the host adapter and the firmware services. Call once.
  bool Boot(const BootOptions &options, std::string *error = nullptr);
  bool IsBooted() const { return booted_; }

  // Names of the folders under /projects that hold an Advance project.
  std::vector<std::string> ListProjects();

  // Loads /projects/<name> exactly as the device would (autosave.dat wins
  // over ptsav.dat when both exist).
  bool LoadProject(const std::string &name, std::string *error = nullptr);
  // What the device does at power-on: reopen the last project, or start on
  // the untitled one (created if needed, which requires readOnly == false).
  bool OpenDefaultProject(std::string *error = nullptr);

  // What the device does at power-off: stop playback and write autosave.dat.
  void Shutdown();

  // Name the engine was asked to load. The user can switch projects from the
  // tracker's own Project screen afterwards.
  // The project that is open now: it follows a project opened, renamed or
  // saved under a new name from the tracker's own screens.
  std::string ProjectName() const;

  int Tempo() const;

  // --- transport -----------------------------------------------------------

  // Song playback from `songRow`. With stopAtEnd the sequencer stops when the
  // song runs out instead of looping, which is what a render wants.
  void PlaySong(int songRow = 0, bool stopAtEnd = true);
  void Stop();
  bool IsRunning() const;
  // True while voices or effect tails are still sounding after a stop.
  bool HasTail() const;

  PlayPosition Position() const;

  // --- audio ---------------------------------------------------------------

  // Renders one sequencer tick (1/24 beat) and returns its frame count.
  // `frames` receives interleaved stereo 16-bit PCM at kSampleRate, valid
  // until the next call. MIDI produced during the tick is appended to
  // `midi` when it is not null.
  int RenderTick(const int16_t **frames, std::vector<MidiOut> *midi = nullptr);

  // --- the tracker's own screen ---------------------------------------------

  // Runs one UI frame; call at kUiFrameRateHz. Returns true when the picture
  // changed since the previous call.
  bool UiFrame();

  // Reports which buttons are held right now. Call whenever that changes and
  // at least 20 times a second while any is held: the firmware's key repeat
  // (500 ms delay, then every 25 ms for the arrows) is driven from here.
  void SetButtons(uint16_t held);

  // A typed key, on top of the buttons: an uppercase ASCII character
  // (piano keys in note columns, 0-9/A-F in hex fields, - and = for the
  // keyboard octave) or kKeyDelete / kKeyBackspace. What it does depends on
  // the field under the cursor; keys a screen has no use for are ignored.
  void KeyDown(int key);
  // A name is being entered: letters, digits, space and backspace go into it.
  bool EnteringName() const;
  // The same key let go. A note typed in a note column sounds until then, so
  // every KeyDown needs its KeyUp.
  void KeyUp(int key);

  // The picture as the display implementation keeps it; in Bramble use
  // cb_frame() from src/CbDisplay.h instead, which says size and format.
  const uint32_t *Framebuffer() const;

private:
  Engine() = default;

  bool booted_ = false;
  bool projectLoaded_ = false;
  bool windowCreated_ = false;
  std::string projectName_;

  uint16_t buttonMask_ = 0;
  uint32_t buttonTime_ = 0;
  bool buttonRepeating_ = false;
  uint32_t lastGeneration_ = 0;
};

} // namespace pt

#endif
