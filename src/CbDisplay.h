// SPDX-License-Identifier: GPL-3.0-only
//
// What the ColorBerry host program sees of its display layer.

#pragma once

#include <cstdint>

constexpr int kCbWidth = 400;
constexpr int kCbHeight = 240;

// The pane to the right of the tracker when the tracker is at half width:
// 194 x 240 pixels, or 32 x 24 characters of 6 x 10.
constexpr int kCbPaneX = 206;
constexpr int kCbPaneW = kCbWidth - kCbPaneX;
constexpr int kCbPaneCols = 32;
constexpr int kCbPaneRows = 24;

// The whole panel, kCbWidth x kCbHeight pixels, 0x00RRGGBB, already reduced to
// the panel's eight colours. Composed on demand: call it after the engine's UI
// frame, from the same thread.
const uint32_t *cb_frame();

// The same picture, plus the panel rows [*row0, *row1) that changed since the
// previous call of this function (row0 >= row1: none). The panel is slow, so
// only those rows should be sent to it.
const uint32_t *cb_frame_update(int *row0, int *row1);

// Counts every change to the picture, by the tracker or to the pane.
uint32_t cb_generation();

// Work done since the previous call: composes, cells composed, of those with
// graphics, full recomposes, pane copies. For looking at where time goes.
void cb_stats(int out[5]);

// Wide: the tracker takes the whole panel with double-width characters and
// the pane is hidden. Narrow (the default): tracker on the left, pane on the right.
void cb_set_wide(bool wide);
bool cb_wide();

// Drawing into the pane, in its own coordinates.
void cb_pane_clear();
void cb_pane_text(int col, int row, const char *text, uint32_t fg = 0xFFFFFF,
                  uint32_t bg = 0x000000);
void cb_pane_fill(int x, int y, int w, int h, uint32_t color);
