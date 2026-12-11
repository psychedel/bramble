/*
 * SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-only
 *
 * Copyright (c) 2024 xiphonics, inc.
 *
 * Adapted from the picoTracker firmware (sources/Adapters/adv/gui/advGUIWindowImp.cpp).
 *
 * Inherited BSD-licensed material remains BSD-3-Clause.
 * New original contributions by xiphonics, inc. are GPL-3.0-only, as are the
 * changes made for Bramble. See NOTICE.md.
 */
//
// Host counterpart of Adapters/adv/gui/advGUIWindowImp.cpp.

#include "HostWindow.h"

#include "Application/Model/Config.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "System/RemoteUI/RemoteUIProtocol.h"
#include "System/System/System.h"
#include "UIFramework/SimpleBaseClasses/GUIWindow.h"
#include "display.h"

HostWindow *HostWindow::instance_ = nullptr;

HostWindow::HostWindow(GUICreateWindowParams &) {
  instance_ = this;
  Config *config = Config::GetInstance();
  if (Variable *font = config->FindVariable(FourCC::VarUIFont)) {
    display_set_font_index(static_cast<uint8_t>(font->GetInt()));
  }
}

void HostWindow::DrawChar(const char c, const GUIPoint &pos,
                          const GUITextProperties &p) {
  // The UI addresses text in units of 8, a leftover from 8x8 pixel fonts.
  display_set_cursor(static_cast<uint8_t>(pos._x / 8),
                     static_cast<uint8_t>(pos._y / 8));
  display_putc(c, p.invert_);
}

void HostWindow::DrawString(const char *string, const GUIPoint &pos,
                            const GUITextProperties &p, bool) {
  display_set_cursor(static_cast<uint8_t>(pos._x),
                     static_cast<uint8_t>(pos._y));
  display_print(string, p.invert_);
}

void HostWindow::DrawRect(GUIRect &r) {
  display_fill_rect(lastColorIndex_, r.Left(), r.Top(), r.Width(), r.Height());
}

void HostWindow::Clear(GUIColor &c, bool) {
  display_set_palette_color(c._paletteIndex, to_rgb565(c));
  const color_t background = static_cast<color_t>(c._paletteIndex);
  display_set_background(background);
  display_clear(background);
}

void HostWindow::SetColor(GUIColor &c) {
  display_set_palette_color(c._paletteIndex, to_rgb565(c));
  lastColorIndex_ = static_cast<uint8_t>(c._paletteIndex);
  display_set_foreground(static_cast<color_t>(c._paletteIndex));
}

void HostWindow::Flush() { display_draw_changed(); }

// On the device this posts a FLUSH event to the UI task. The host handles it
// at the next ClockTick, which runs on the same thread as everything else.
void HostWindow::Invalidate() { invalidated_ = true; }

GUIRect HostWindow::GetRect() { return GUIRect(0, 0, 320, 240); }

void HostWindow::ClockTick() {
  if (_window == nullptr) {
    return;
  }
  if (invalidated_) {
    invalidated_ = false;
    _window->Update(false);
  }
  _window->ClockTick();
}

void HostWindow::ButtonChange(uint16_t changeMask, uint16_t buttonMask) {
  if (_window == nullptr) {
    return;
  }
  const unsigned long now = System::GetInstance()->GetClock();
  uint16_t bit = 1;
  for (uint32_t i = 0; i < sizeof(eventMappingPico) / sizeof(eventMappingPico[0]);
       i++) {
    if (changeMask & bit) {
      const GUIEventType type =
          (buttonMask & bit) ? ET_PADBUTTONDOWN : ET_PADBUTTONUP;
      GUIEvent event(eventMappingPico[i], type, now, 0, 0, 0);
      _window->DispatchEvent(event);
    }
    bit = static_cast<uint16_t>(bit << 1);
  }
}

void HostWindow::KeyDown(int key) {
  if (_window == nullptr) {
    return;
  }
  GUIEvent event(static_cast<long>(key), ET_KEYDOWN,
                 static_cast<long>(System::GetInstance()->GetClock()), 0, 0,
                 0);
  _window->DispatchEvent(event);
}

void HostWindow::KeyUp(int key) {
  if (_window == nullptr) {
    return;
  }
  GUIEvent event(static_cast<long>(key), ET_KEYUP,
                 static_cast<long>(System::GetInstance()->GetClock()), 0, 0,
                 0);
  _window->DispatchEvent(event);
}

I_GUIWindowImp &HostGUIFactory::CreateWindowImp(GUICreateWindowParams &p) {
  static HostWindow window(p);
  return window;
}

EventManager *HostGUIFactory::GetEventManager() {
  static HostEventManager manager;
  return &manager;
}
