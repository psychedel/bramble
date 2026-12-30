/*
 * SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-only
 *
 * Copyright (c) 2024 xiphonics, inc.
 *
 * Adapted from the picoTracker firmware (sources/Adapters/adv/display/display.c).
 *
 * Inherited BSD-licensed material remains BSD-3-Clause.
 * New original contributions by xiphonics, inc. are GPL-3.0-only, as are the
 * changes made for Bramble. See NOTICE.md.
 */
//
// ColorBerry version of the firmware's LCD driver (Adapters/adv/display/
// display.c): the engine links this file as its display.
//
// The firmware draws text into regions (each a grid of cells in one of three
// fonts, placed in the Advance's 720 x 720 pixels), rectangles and bitmaps,
// and up to two windows that lie over all of it. The ColorBerry panel is
// 400 x 240 with one bit per colour channel, and the tracker can be shown at
// two widths, so nothing is drawn straight to the panel. The screen and each
// window are kept in the Advance's own terms as a layer, and the panel picture
// is composed from them:
//   - the text cells. The firmware's normal font (22 x 30) becomes 6 x 10 at
//     half width and, at full width, an 8 x 8 font in a 12 x 10 cell, because
//     stretching the narrow glyphs distorts them; its small font (16 x 24)
//     becomes 4 x 6 or 8 x 8. Glyphs those fonts lack (the firmware's own
//     symbols) are scaled down from the device's;
//   - a 720 x 720 plane of everything that is not text. A cell drawn as text
//     clears its part of the plane, as it would overwrite those pixels on the
//     device, so text and graphics keep the order the firmware drew them in.
// A window that closes needs no repair of what it covered: that layer was kept
// up to date underneath all the time.
// Only what changed is composed again, and the caller is told which panel
// rows that touched: the panel is slow to refresh, a row costs real time.
// Theme colours are mapped to the nearest of the panel's eight.

#include "CbDisplay.h"

#include "Adapters/adv/display/display.h"
#include "HostDisplay.h"

#include "font4x6.h"
#include "font6x10.h"
#include "font8x8_basic.h"

#include <algorithm>
#include <cstring>

namespace {

constexpr int kW = kCbWidth, kH = kCbHeight;

color_t screenBgColor = COLOR_BG;
color_t screenFgColor = COLOR_NORMAL;
// What is not text, in a layer's plane: 0 = nothing here, otherwise
// 1 + panel colour (bit 0 blue, 1 green, 2 red). kLine marks the set pixels of
// a bitmap, which must survive scaling even when one pixel wide.
constexpr uint8_t kLine = 0x80;
// A thin shape drawn over pixels that were already lines (a marker across a
// waveform): among the lines of one block, these are the ones kept.
constexpr uint8_t kTop = 0x40;
constexpr uint8_t kColorMask = 0x0F;

// The picture is composed in blocks of the normal cell's size.
constexpr int kBlocks = TEXT_HEIGHT * TEXT_WIDTH;
constexpr int kCapacity = TEXT_REGION_CAPACITY;

struct Layer {
  TextRegionLayout text = {};        // a window has one region of 32 x 24 cells
  GraphicsRegion bounds = {0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT};
  uint8_t chars[kCapacity] = {0};    // character - 32
  uint8_t colors[kCapacity] = {0};
  bool inverted[kCapacity] = {false};
  bool drawn[kCapacity] = {false};   // a window's untouched cells show what is below
  uint8_t plane[DISPLAY_WIDTH * DISPLAY_HEIGHT] = {0};
  bool used[kBlocks] = {false};      // the blocks the plane has anything in
};
// The screen, and the windows over it from the bottom up.
Layer layers[1 + GRAPHICS_OVERLAY_LIMIT];
int depth = 0;            // open windows
uint8_t target = 0;       // the layer being drawn into; one above depth is not open yet
uint8_t overlayFont = TEXT_FONT_NORMAL;
int16_t overlayX = DISPLAY_OFFSET, overlayY = 0;
DisplayOverlayObserver observer = nullptr;
bool changed[kCapacity] = {false};
// Rectangles the screen's graphs own: a text cell that touches one is not drawn.
GraphicsRegion graphs[GRAPHICS_REGION_LIMIT];
uint8_t graphCount = 0;
uint32_t graphRevision = 0;
uint8_t clearColor = COLOR_BG;

uint32_t pane[kCbPaneW * kH];
uint32_t frame[kW * kH]; // 0x00RRGGBB
bool wide = false;
uint32_t generation = 0;

// What has to be composed again: single cells, the pane, or everything. Per
// cell and not as one rectangle, because what moves while a song plays (level
// meter, time counter, channel boxes) sits in opposite corners: their bounding
// box is the whole screen.
bool dirtyAll = true;
bool dirtyPane = true;
bool cellDirty[kBlocks] = {false};
bool anyCellDirty = false;
// Work counters since the last cb_stats() call, to see where time goes.
int statCells = 0, statGfxCells = 0, statAll = 0, statPane = 0, statComposes = 0;
// Which panel rows changed since the caller last asked.
int changedRow0 = 0, changedRow1 = kH;

// The firmware's default palette, as 0x00RRGGBB; redefined from the theme.
uint32_t palette[16] = {
    0x000000, 0x92CC65, 0xB2922E, 0xC7C571, 0x9CF173, 0xA39424,
    0xECC346, 0xF7F70D, 0xFFFFFF, 0x199026, 0x2AA149, 0x448243,
    0xA69664, 0x0002B0, 0x35961E, 0xB66DFD,
};

inline void touchAll() {
  dirtyAll = true;
  generation++;
}

inline void touchPane() {
  dirtyPane = true;
  generation++;
}

// The blocks a rectangle in Advance pixels lies on: [x0, x1) x [y0, y1).
struct Blocks { int x0, y0, x1, y1; };
inline Blocks blocksOf(int x, int y, int w, int h) {
  auto column = [](int v) { return v < DISPLAY_OFFSET ? 0 : (v - DISPLAY_OFFSET) / CHAR_WIDTH; };
  return {column(x), std::max(0, y / CHAR_HEIGHT),
          std::min(TEXT_WIDTH, column(x + w - 1) + 1),
          std::min(TEXT_HEIGHT, (y + h - 1) / CHAR_HEIGHT + 1)};
}

inline void touch(int x, int y, int w, int h) {
  const Blocks b = blocksOf(x, y, w, h);
  for (int cy = b.y0; cy < b.y1; cy++) {
    for (int cx = b.x0; cx < b.x1; cx++) {
      cellDirty[cy * TEXT_WIDTH + cx] = true;
    }
  }
  anyCellDirty = true;
  generation++;
}

// Graphics were drawn into this rectangle of a layer's plane.
inline void touchGraphics(Layer &layer, int x, int y, int w, int h) {
  const Blocks b = blocksOf(x, y, w, h);
  for (int cy = b.y0; cy < b.y1; cy++) {
    for (int cx = b.x0; cx < b.x1; cx++) {
      layer.used[cy * TEXT_WIDTH + cx] = true;
    }
  }
  touch(x, y, w, h);
}

inline bool meet(const GraphicsRegion &a, const GraphicsRegion &b) {
  return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

// Where graphics may go now: the target layer cut to its bounds, or nowhere.
Layer *drawingLayer(int &x0, int &y0, int &x1, int &y1) {
  if (target > depth) {
    return nullptr;
  }
  Layer &layer = layers[target];
  x0 = std::max<int>(x0, layer.bounds.x);
  y0 = std::max<int>(y0, layer.bounds.y);
  x1 = std::min<int>(x1, layer.bounds.x + layer.bounds.width);
  y1 = std::min<int>(y1, layer.bounds.y + layer.bounds.height);
  return x0 < x1 && y0 < y1 ? &layer : nullptr;
}

inline void changedRows(int y0, int y1) {
  changedRow0 = y0 < changedRow0 ? y0 : changedRow0;
  changedRow1 = y1 > changedRow1 ? y1 : changedRow1;
}

// The panel shows each colour channel either on or off: 3 bits, red green blue.
uint8_t toPanel(uint32_t rgb) {
  const int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
  const int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
  if (mx < 40) {
    return 0;
  }
  const int t = mx / 2;
  return static_cast<uint8_t>((r > t ? 4 : 0) | (g > t ? 2 : 0) | (b > t ? 1 : 0));
}


inline uint32_t panelRgb(uint8_t c) {
  return ((c & 4) ? 0xFF0000u : 0u) | ((c & 2) ? 0x00FF00u : 0u) | ((c & 1) ? 0x0000FFu : 0u);
}

inline uint32_t from565(uint16_t c) {
  return ((((c >> 11) & 0x1Fu) << 3) << 16) | ((((c >> 5) & 0x3Fu) << 2) << 8) | ((c & 0x1Fu) << 3);
}

// Advance pixels to panel pixels. Across, 22 become the width of a normal cell;
// down, three become one.
inline int panelX(int x, int cellW) { return ((x - DISPLAY_OFFSET) * cellW + CHAR_WIDTH / 2) / CHAR_WIDTH; }
inline int panelY(int y) { return (y + 1) / 3; }

// Is pixel (col, row) of a w x h cell lit for this character?
bool glyphPixel(uint8_t font, uint8_t index, int col, int row, int w, int h) {
  const TextFontInfo *info = text_font(font);
  if (index >= info->count) {
    index = '?' - 32;
  }
  if (index < 95 && font != TEXT_FONT_TINY) {
    if (font == TEXT_FONT_NORMAL && w == kGlyphW) {
      return row < kGlyphH && (kFont6x10[index][row] & (0x20 >> col));
    }
    if (w >= 8) {
      // 8 x 8 glyph in the middle of the cell; its bit 0 is the leftmost pixel.
      const int x = col - (w - 8) / 2, y = row - (h - 8) / 2;
      return x >= 0 && x < 8 && y >= 0 && y < 8 && (font8x8_basic[index + 32][y] & (1 << x));
    }
    return col < 4 && row >= 1 && row < 7 && (kFont4x6[index][row - 1] & (0x8 >> col));
  }
  // Average the block of the device's glyph this pixel stands for.
  const uint8_t *glyph = info->pixels + index * info->width * info->height;
  const int x0 = col * info->width / w, x1 = std::max(x0 + 1, (col + 1) * info->width / w);
  const int y0 = row * info->height / h, y1 = std::max(y0 + 1, (row + 1) * info->height / h);
  int sum = 0;
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      sum += glyph[y * info->width + x];
    }
  }
  return sum / ((x1 - x0) * (y1 - y0)) > 80;
}

// A cell drawn as text takes its rectangle back from its layer's plane.
void claimCell(Layer &layer, const TextRegionInfo &r, int column, int row) {
  const int x = r.definition.x + column * r.glyph_width, y = r.definition.y + row * r.glyph_height;
  const Blocks b = blocksOf(x, y, r.glyph_width, r.glyph_height);
  // Most cells never had graphics over them: nothing to take back then. The
  // firmware redraws many cells every frame, so this is the common path.
  bool any = false;
  for (int cy = b.y0; cy < b.y1; cy++) {
    for (int cx = b.x0; cx < b.x1; cx++) {
      any = any || layer.used[cy * TEXT_WIDTH + cx];
    }
  }
  if (any) {
    const int x1 = std::min(DISPLAY_WIDTH, x + r.glyph_width);
    const int y1 = std::min(DISPLAY_HEIGHT, y + r.glyph_height);
    for (int py = std::max(0, y); py < y1 && x < x1; py++) {
      std::memset(layer.plane + py * DISPLAY_WIDTH + x, 0, static_cast<size_t>(x1 - x));
    }
    if (r.glyph_width == CHAR_WIDTH && r.glyph_height == CHAR_HEIGHT &&
        (x - DISPLAY_OFFSET) % CHAR_WIDTH == 0 && y % CHAR_HEIGHT == 0) {
      layer.used[b.y0 * TEXT_WIDTH + b.x0] = false; // the cell was all of the block
    }
  }
  touch(x, y, r.glyph_width, r.glyph_height);
}

// The two panel colours of a cell.
void cellColors(const Layer &layer, int index, uint8_t &fgc, uint8_t &bgc) {
  const uint32_t fg = palette[layer.colors[index] >> 4], bg = palette[layer.colors[index] & 0xF];
  fgc = toPanel(fg);
  bgc = toPanel(bg);
  if (fgc == bgc) {
    // Two theme colours the panel cannot tell apart. Plain text keeps its
    // background and gets a colour that shows on it. An inverted cell (cursor,
    // selection) whose two colours do differ in the theme gets the opposite
    // pair, so that it still stands out from its neighbours.
    if (layer.inverted[index] && fg != bg) {
      bgc = fgc == 0 ? 7 : 0;
    } else {
      fgc = bgc == 0 ? 7 : 0;
    }
  }
}

// A layer's text in one block of the panel. Cells of a region need not start
// where blocks do, so each is found by its own place on the panel.
void composeText(const Layer &layer, bool base, int left, int top, int cellW, const bool *open) {
  for (int i = 0; i < layer.text.count; i++) {
    const TextRegionInfo &r = layer.text.regions[i];
    const int gw = r.glyph_width, gh = r.glyph_height;
    const int rx = r.definition.x, ry = r.definition.y;
    const int x0 = std::max(left, panelX(rx, cellW));
    const int x1 = std::min(left + cellW, panelX(rx + r.columns * gw, cellW));
    const int y0 = std::max(top, panelY(ry));
    const int y1 = std::min(top + kGlyphH, panelY(ry + r.rows * gh));
    if (x0 >= x1 || y0 >= y1) {
      continue;
    }
    int row = std::max(0, (y0 * 3 - ry) / gh - 1);
    for (; row < r.rows && panelY(ry + row * gh) < y1; row++) {
      const int cy0 = panelY(ry + row * gh), cy1 = panelY(ry + (row + 1) * gh);
      int column = std::max(0, (x0 * CHAR_WIDTH / cellW + DISPLAY_OFFSET - rx) / gw - 1);
      for (; column < r.columns && panelX(rx + column * gw, cellW) < x1; column++) {
        const int cx0 = panelX(rx + column * gw, cellW), cx1 = panelX(rx + (column + 1) * gw, cellW);
        if (cy1 <= y0 || cx1 <= x0) {
          continue;
        }
        const int index = r.offset + row * r.columns + column;
        if (!layer.drawn[index]) {
          continue;
        }
        if (base) {
          const GraphicsRegion cell = {static_cast<int16_t>(rx + column * gw), static_cast<int16_t>(ry + row * gh),
                                       static_cast<int16_t>(gw), static_cast<int16_t>(gh)};
          if (std::any_of(graphs, graphs + graphCount, [&](const GraphicsRegion &g) { return meet(cell, g); })) {
            continue;
          }
        }
        uint8_t fgc, bgc;
        cellColors(layer, index, fgc, bgc);
        const uint32_t fg = panelRgb(fgc), bg = panelRgb(bgc);
        for (int py = std::max(y0, cy0); py < std::min(y1, cy1); py++) {
          for (int px = std::max(x0, cx0); px < std::min(x1, cx1); px++) {
            if (open == nullptr || open[(py - top) * cellW + px - left]) {
              frame[py * kW + px] = glyphPixel(r.definition.font, layer.chars[index], px - cx0, py - cy0,
                                               cx1 - cx0, cy1 - cy0) ? fg : bg;
            }
          }
        }
      }
    }
  }
}

// A layer's graphics in one block of the panel, where the plane holds any.
void composeGraphics(const Layer &layer, int left, int top, int cellW, const bool *open) {
  for (int py = top; py < top + kGlyphH; py++) {
    const int sy0 = py * CHAR_HEIGHT / kGlyphH, sy1 = (py + 1) * CHAR_HEIGHT / kGlyphH;
    for (int px = left; px < left + cellW; px++) {
      const int sx0 = px * CHAR_WIDTH / cellW + DISPLAY_OFFSET;
      const int sx1 = (px + 1) * CHAR_WIDTH / cellW + DISPLAY_OFFSET;
      if (sx0 >= DISPLAY_WIDTH) {
        break;
      }
      if (open != nullptr && !open[(py - top) * cellW + px - left]) {
        continue;
      }
      // The middle of the block decides, unless the block holds a line: then
      // the line does, and a line drawn across other lines before those.
      const int mx = (sx0 + sx1) / 2 < DISPLAY_WIDTH ? (sx0 + sx1) / 2 : DISPLAY_WIDTH - 1;
      uint8_t pick = layer.plane[((sy0 + sy1) / 2) * DISPLAY_WIDTH + mx];
      for (int sy = sy0; sy < sy1; sy++) {
        const uint8_t *src = layer.plane + sy * DISPLAY_WIDTH;
        for (int sx = sx0; sx < sx1 && sx < DISPLAY_WIDTH; sx++) {
          if ((src[sx] & (kLine | kTop)) > (pick & (kLine | kTop))) {
            pick = src[sx];
          }
        }
      }
      if (pick != 0) {
        frame[py * kW + px] = panelRgb(static_cast<uint8_t>((pick & kColorMask) - 1));
      }
    }
  }
}

// Compose one block: the screen, then whatever windows lie over it.
void composeCell(int cx, int cy) {
  const int cellW = wide ? 2 * kGlyphW : kGlyphW;
  const int left = cx * cellW, top = cy * kGlyphH, block = cy * TEXT_WIDTH + cx;
  const uint32_t clear = panelRgb(toPanel(palette[clearColor & 0xF]));
  for (int y = top; y < top + kGlyphH; y++) {
    std::fill_n(frame + y * kW + left, cellW, clear);
  }
  statCells++;
  composeText(layers[0], true, left, top, cellW, nullptr);
  if (layers[0].used[block]) {
    statGfxCells++;
    composeGraphics(layers[0], left, top, cellW, nullptr);
  }
  for (int i = 1; i <= depth; i++) {
    const GraphicsRegion &b = layers[i].bounds;
    const int x0 = panelX(b.x, cellW), x1 = panelX(b.x + b.width, cellW);
    const int y0 = panelY(b.y), y1 = panelY(b.y + b.height);
    if (x0 >= left + cellW || x1 <= left || y0 >= top + kGlyphH || y1 <= top) {
      continue;
    }
    bool open[2 * kGlyphW * kGlyphH];
    for (int y = 0; y < kGlyphH; y++) {
      for (int x = 0; x < cellW; x++) {
        open[y * cellW + x] = left + x >= x0 && left + x < x1 && top + y >= y0 && top + y < y1;
      }
    }
    composeText(layers[i], false, left, top, cellW, open);
    if (layers[i].used[block]) {
      composeGraphics(layers[i], left, top, cellW, open);
    }
  }
}

void compose() {
  const int cellW = wide ? 2 * kGlyphW : kGlyphW;
  const int trackerW = TEXT_WIDTH * cellW; // 198 or 396

  statComposes++;
  statAll += dirtyAll;
  statPane += dirtyPane;
  if (dirtyAll || anyCellDirty) {
    for (int cy = 0; cy < TEXT_HEIGHT; cy++) {
      bool rowChanged = false;
      for (int cx = 0; cx < TEXT_WIDTH; cx++) {
        const int idx = cy * TEXT_WIDTH + cx;
        if (dirtyAll || cellDirty[idx]) {
          cellDirty[idx] = false;
          composeCell(cx, cy);
          rowChanged = true;
        }
      }
      if (rowChanged) {
        changedRows(cy * kGlyphH, (cy + 1) * kGlyphH);
      }
    }
    anyCellDirty = false;
  }
  if (dirtyAll) {
    // Whatever is right of the tracker: nothing, or the gap and rule before the pane.
    for (int y = 0; y < kH; y++) {
      for (int x = trackerW; x < kW; x++) {
        frame[y * kW + x] = 0;
      }
      if (!wide) {
        frame[y * kW + kCbPaneX - 4] = 0x0000FF;
      }
    }
    dirtyPane = true;
  }
  if (dirtyPane && !wide) {
    // Only the rows that really differ go to the panel again.
    for (int y = 0; y < kH; y++) {
      uint32_t *dest = frame + y * kW + kCbPaneX;
      const uint32_t *src = pane + y * kCbPaneW;
      if (dirtyAll || std::memcmp(dest, src, sizeof(uint32_t) * kCbPaneW) != 0) {
        std::memcpy(dest, src, sizeof(uint32_t) * kCbPaneW);
        changedRows(y, y + 1);
      }
    }
  }
  dirtyAll = dirtyPane = false;
}

} // namespace

const uint32_t *cb_frame() {
  compose();
  return frame;
}

const uint32_t *cb_frame_update(int *row0, int *row1) {
  compose();
  *row0 = changedRow0;
  *row1 = changedRow1;
  changedRow0 = kH;
  changedRow1 = 0;
  return frame;
}

uint32_t cb_generation() { return generation; }

void cb_stats(int out[5]) {
  out[0] = statComposes; out[1] = statCells; out[2] = statGfxCells; out[3] = statAll; out[4] = statPane;
  statComposes = statCells = statGfxCells = statAll = statPane = 0;
}

void cb_set_wide(bool on) {
  if (wide != on) {
    wide = on;
    touchAll();
  }
}

bool cb_wide() { return wide; }

void cb_pane_clear() {
  std::memset(pane, 0, sizeof(pane));
  touchPane();
}

void cb_pane_text(int col, int row, const char *text, uint32_t fg, uint32_t bg) {
  if (row < 0 || row >= kCbPaneRows) {
    return;
  }
  for (; *text && col < kCbPaneCols; text++, col++) {
    if (col < 0) {
      continue;
    }
    const uint8_t c = static_cast<uint8_t>(*text);
    const uint8_t *rows = kFont6x10[(c >= 32 && c < 127) ? c - 32 : 0];
    const int left = col * kGlyphW, top = row * kGlyphH;
    for (int y = 0; y < kGlyphH; y++) {
      for (int x = 0; x < kGlyphW && left + x < kCbPaneW; x++) {
        pane[(top + y) * kCbPaneW + left + x] = (rows[y] & (0x20 >> x)) ? fg : bg;
      }
    }
  }
  touchPane();
}

void cb_pane_fill(int x, int y, int w, int h, uint32_t color) {
  for (int j = y < 0 ? 0 : y; j < y + h && j < kH; j++) {
    for (int i = x < 0 ? 0 : x; i < x + w && i < kCbPaneW; i++) {
      pane[j * kCbPaneW + i] = color;
    }
  }
  touchPane();
}

extern "C" {

uint32_t rgb565_to_abgr8888(uint16_t rgb565) {
  uint8_t r = ((rgb565 >> 11) & 0x1F) << 3;
  uint8_t g = ((rgb565 >> 5) & 0x3F) << 2;
  uint8_t b = (rgb565 & 0x1F) << 3;
  return 0xFF000000 | (b << 16) | (g << 8) | r;
}

bool display_configure_text_regions(const TextRegion *regions, uint8_t count) {
  TextRegionLayout next = {};
  if (!text_region_plan(&next, regions, count)) {
    return false;
  }
  Layer &screen = layers[0];
  // Do not disturb the text when a screen reapplies its current layout.
  if (std::memcmp(&screen.text, &next, sizeof(next)) == 0) {
    return true;
  }
  graphCount = 0;
  screen.text = next;
  std::memset(screen.chars, 0, sizeof(screen.chars));
  std::memset(screen.colors, 0, sizeof(screen.colors));
  std::memset(screen.inverted, 0, sizeof(screen.inverted));
  std::memset(screen.drawn, 0, sizeof(screen.drawn));
  std::memset(changed, 0, sizeof(changed));
  touchAll();
  return true;
}

const TextRegionLayout *display_text_layout(void) { return &layers[0].text; }

static void put(Layer &layer, int index, char c, bool invert) {
  layer.chars[index] = static_cast<uint8_t>(c) - 32;
  layer.inverted[index] = invert;
  layer.colors[index] = invert ? ((screenBgColor & 0xF) << 4) | (screenFgColor & 0xF)
                               : ((screenFgColor & 0xF) << 4) | (screenBgColor & 0xF);
  layer.drawn[index] = true;
}

void display_putc_region(uint8_t region, uint8_t column, uint8_t row, char c, bool invert) {
  Layer &screen = layers[0];
  if (region >= screen.text.count || static_cast<uint8_t>(c) < 32) {
    return;
  }
  const TextRegionInfo &r = screen.text.regions[region];
  if (column < r.columns && row < r.rows) {
    const int index = r.offset + row * r.columns + column;
    put(screen, index, c, invert);
    changed[index] = true;
  }
}

bool display_configure_graphics(GraphicsLayout config) {
  if (config.count > GRAPHICS_REGION_LIMIT || (config.count && !config.regions)) {
    return false;
  }
  for (int i = 0; i < config.count; i++) {
    const GraphicsRegion &r = config.regions[i];
    if (r.x < 0 || r.y < 0 || r.width <= 0 || r.height <= 0 || r.x + r.width > DISPLAY_WIDTH ||
        r.y + r.height > DISPLAY_HEIGHT) {
      return false;
    }
    for (int j = 0; j < i; j++) {
      if (meet(r, config.regions[j])) {
        return false;
      }
    }
  }
  if (graphCount == config.count &&
      (!config.count || !std::memcmp(graphs, config.regions, config.count * sizeof(GraphicsRegion)))) {
    return true;
  }
  // What the old graphs drew goes; the text they covered shows again by itself.
  for (int i = 0; i < graphCount; i++) {
    for (int y = graphs[i].y; y < graphs[i].y + graphs[i].height; y++) {
      std::memset(layers[0].plane + y * DISPLAY_WIDTH + graphs[i].x, 0, static_cast<size_t>(graphs[i].width));
    }
  }
  graphCount = config.count;
  std::copy_n(config.regions, config.count, graphs);
  graphRevision++;
  touchAll();
  return true;
}

GraphicsLayout display_graphics_layout(void) { return {graphs, graphCount}; }

uint32_t display_graphics_revision(void) { return graphRevision; }

bool display_push_overlay(GraphicsRegion bounds) {
  if (depth >= GRAPHICS_OVERLAY_LIMIT || bounds.x < 0 || bounds.y < 0 || bounds.width <= 0 ||
      bounds.height <= 0 || bounds.x + bounds.width > DISPLAY_WIDTH ||
      bounds.y + bounds.height > DISPLAY_HEIGHT) {
    return false;
  }
  Layer &layer = layers[++depth];
  layer.bounds = bounds;
  layer.text.count = 0;
  std::memset(layer.drawn, 0, sizeof(layer.drawn));
  std::memset(layer.plane, 0, sizeof(layer.plane));
  std::memset(layer.used, 0, sizeof(layer.used));
  if (observer) {
    observer(DISPLAY_OVERLAY_PUSH, bounds);
  }
  return true;
}

void display_pop_overlay(void) {
  if (depth == 0) {
    return;
  }
  const GraphicsRegion b = layers[depth--].bounds;
  target = 0;
  touch(b.x, b.y, b.width, b.height);
  if (observer) {
    observer(DISPLAY_OVERLAY_POP, b);
  }
}

void display_discard_overlays(void) {
  if (depth && observer) {
    observer(DISPLAY_OVERLAY_RESET, GraphicsRegion{0, 0, 0, 0});
  }
  if (depth) {
    touchAll();
  }
  depth = 0;
  target = 0;
}

void display_set_overlay_observer(DisplayOverlayObserver o) { observer = o; }

void display_select_target(uint8_t t) { target = t; }

uint8_t display_target(void) { return target; }

uint8_t display_overlay_depth(void) { return static_cast<uint8_t>(depth); }

void display_set_overlay_font(uint8_t font) {
  if (font < TEXT_FONT_COUNT) {
    overlayFont = font;
  }
}

uint8_t display_overlay_font(void) { return overlayFont; }

void display_set_overlay_origin(int16_t x, int16_t y) {
  overlayX = x;
  overlayY = y;
}

int16_t display_overlay_origin_x(void) { return overlayX; }

int16_t display_overlay_origin_y(void) { return overlayY; }

void display_draw_overlay_char(uint8_t x, uint8_t y, char c, bool invert) {
  if (target == 0 || target > depth || x >= 32 || y >= 24 || static_cast<uint8_t>(c) < 32) {
    return;
  }
  Layer &layer = layers[target];
  layer.text.count = 1;
  layer.text.regions[0] = text_overlay_region(overlayFont, static_cast<uint16_t>(overlayX), static_cast<uint16_t>(overlayY));
  put(layer, y * 32 + x, c, invert);
  claimCell(layer, layer.text.regions[0], x, y);
}

void display_set_foreground(color_t color) { screenFgColor = color; }

void display_set_background(color_t color) { screenBgColor = color; }

void display_clear(color_t color) {
  display_discard_overlays();
  Layer &screen = layers[0];
  std::memset(screen.chars, 0, sizeof(screen.chars));
  std::memset(screen.colors, color, sizeof(screen.colors));
  std::memset(screen.inverted, 0, sizeof(screen.inverted));
  std::memset(screen.drawn, 0, sizeof(screen.drawn));
  std::memset(screen.plane, 0, sizeof(screen.plane));
  std::memset(screen.used, 0, sizeof(screen.used));
  std::memset(changed, 0, sizeof(changed));
  clearColor = color;
  graphRevision++;
  touchAll();
}

void display_set_palette_color(int idx, uint16_t rgb565_color) {
  if (idx < 0 || idx >= 16) {
    return;
  }
  // The firmware sets its theme colours again on every frame while a song
  // plays: only a colour that really changed makes the picture stale.
  const uint32_t rgb = from565(rgb565_color);
  if (palette[idx] != rgb) {
    palette[idx] = rgb;
    touchAll();
  }
}

void display_draw_changed() {
  Layer &screen = layers[0];
  for (int i = 0; i < screen.text.count; i++) {
    const TextRegionInfo &r = screen.text.regions[i];
    for (int index = r.offset, y = 0; y < r.rows; y++) {
      for (int x = 0; x < r.columns; x++, index++) {
        if (changed[index]) {
          changed[index] = false;
          claimCell(screen, r, x, y);
        }
      }
    }
  }
}

void display_draw_screen() {
  std::fill_n(changed, layers[0].text.cells, true);
  display_draw_changed();
}

void display_fill_rect(uint8_t color_index, uint16_t x, uint16_t y, uint16_t width,
                       uint16_t height) {
  int x0 = x, y0 = y, x1 = std::min(DISPLAY_WIDTH, x + width), y1 = std::min(DISPLAY_HEIGHT, y + height);
  Layer *layer = drawingLayer(x0, y0, x1, y1);
  if (layer == nullptr) {
    return;
  }
  const uint8_t value = static_cast<uint8_t>(1 + toPanel(palette[color_index & 0xF]));
  // A thin shape (graph frame, marker, guide line) would fall between the
  // samples when the picture is scaled down: mark it to be kept, as bitmap
  // lines are. The background colour is left alone, it is what erases.
  const bool keep = (width < 4 || height < 3) && value != 1 + toPanel(palette[COLOR_BG]);
  for (int j = y0; j < y1; j++) {
    uint8_t *row = layer->plane + j * DISPLAY_WIDTH + x0;
    if (!keep) {
      std::memset(row, value, static_cast<size_t>(x1 - x0));
      continue;
    }
    for (int i = 0; i < x1 - x0; i++) {
      row[i] = static_cast<uint8_t>(value | kLine | ((row[i] & kLine) ? kTop : 0));
    }
  }
  touchGraphics(*layer, x0, y0, x1 - x0, y1 - y0);
}

void display_draw_mono_bitmap_rgb565(uint16_t x, uint16_t y, const uint8_t *bitmap,
                                     uint16_t width, uint16_t height, uint16_t row_bytes,
                                     uint16_t fg_color565, uint16_t bg_color565) {
  int x0 = x, y0 = y, x1 = std::min(DISPLAY_WIDTH, x + width), y1 = std::min(DISPLAY_HEIGHT, y + height);
  Layer *layer = bitmap == nullptr ? nullptr : drawingLayer(x0, y0, x1, y1);
  if (layer == nullptr) {
    return;
  }
  uint8_t fg = toPanel(from565(fg_color565));
  const uint8_t bg = toPanel(from565(bg_color565));
  if (fg == bg) {
    fg = bg == 0 ? 7 : 0;
  }
  for (int py = y0; py < y1; py++) {
    for (int px = x0; px < x1; px++) {
      const int row = py - y, col = px - x;
      const bool set = (bitmap[row * row_bytes + col / 8] & (0x80 >> (col % 8))) != 0;
      layer->plane[py * DISPLAY_WIDTH + px] =
          set ? static_cast<uint8_t>(kLine | (1 + fg)) : static_cast<uint8_t>(1 + bg);
    }
  }
  touchGraphics(*layer, x0, y0, x1 - x0, y1 - y0);
}

void display_draw_mono_bitmap(uint16_t x, uint16_t y, const uint8_t *bitmap, uint16_t width,
                              uint16_t height, uint16_t row_bytes, uint8_t fg_color_index,
                              uint8_t bg_color_index) {
  auto to565 = [](uint32_t rgb) -> uint16_t {
    return static_cast<uint16_t>((((rgb >> 19) & 0x1F) << 11) | (((rgb >> 10) & 0x3F) << 5) |
                                 ((rgb >> 3) & 0x1F));
  };
  display_draw_mono_bitmap_rgb565(x, y, bitmap, width, height, row_bytes,
                                  to565(palette[fg_color_index & 0xF]),
                                  to565(palette[bg_color_index & 0xF]));
}

// The engine only uses these to learn that the picture changed; the Advance
// sized framebuffer itself is not kept on the ColorBerry.
const uint32_t *display_host_framebuffer(void) { return cb_frame(); }

uint32_t display_host_generation(void) { return generation; }

} // extern "C"
