// SPDX-License-Identifier: GPL-3.0-only
#ifndef PT_HOST_WINDOW_H
#define PT_HOST_WINDOW_H

#include "UIFramework/Interfaces/I_GUIWindowFactory.h"
#include "UIFramework/Interfaces/I_GUIWindowImp.h"
#include "UIFramework/SimpleBaseClasses/EventManager.h"

#include <cstdint>

// The device's window implementation, minus the hardware: text and rectangles
// go to the display implementation (src/CbDisplay.cpp), and button changes are handed
// in by whoever owns the real window.
class HostWindow : public I_GUIWindowImp {
public:
  explicit HostWindow(GUICreateWindowParams &params);

  void SetColor(GUIColor &) override;
  void DrawRect(GUIRect &) override;
  void DrawChar(const char c, const GUIPoint &pos,
                const GUITextProperties &) override;
  void DrawString(const char *string, const GUIPoint &pos,
                  const GUITextProperties &, bool overlay = false) override;
  GUIRect GetRect() override;
  void Invalidate() override;
  void Flush() override;
  void Lock() override {}
  void Unlock() override {}
  void Clear(GUIColor &, bool overlay = false) override;
  void ClearTextRect(GUIRect &) override {}
  void PushEvent(GUIEvent &) override {}

  static HostWindow *Instance() { return instance_; }

  // One 30 Hz UI frame: animation, pending redraws, project loads.
  void ClockTick();

  // Reports the buttons that changed and the full set now held, using the
  // firmware's button bits (KEY_LEFT = bit 0 ... KEY_PLAY = bit 8).
  void ButtonChange(uint16_t changeMask, uint16_t buttonMask);

  // A typed key: an uppercase ASCII character or a GUIEventKeyType code.
  void KeyDown(int key);
  void KeyUp(int key);

private:
  static HostWindow *instance_;
  uint8_t lastColorIndex_ = 255;
  bool invalidated_ = false;
};

class HostEventManager : public EventManager {
public:
  int MainLoop() override { return 0; }
  void PostQuitMessage() override {}
  int GetKeyCode(const char *) override { return -1; }
};

class HostGUIFactory : public I_GUIWindowFactory {
public:
  I_GUIWindowImp &CreateWindowImp(GUICreateWindowParams &) override;
  EventManager *GetEventManager() override;
};

#endif
