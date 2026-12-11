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
// The firmware draws a 33 x 24 grid of characters plus rectangles and bitmaps
// addressed in the Advance's 720 x 720 pixels. The ColorBerry panel is
// 400 x 240 with one bit per colour channel, and the tracker can be shown at
// two widths, so nothing is drawn straight to the panel. Two things are kept
// in the Advance's own terms and the panel picture is composed from them:
//   - the character grid. At half width a cell is 6 x 10 and uses a 6 x 10
//     font; at full width a cell is 12 x 10 and uses an 8 x 8 font, because
//     stretching the narrow glyphs to fill it looks distorted. Glyphs neither
//     font has (the firmware's own symbols) are scaled down from the device's;
//   - a 720 x 720 plane of everything that is not text. A cell drawn as text
//     clears its part of the plane, as it would overwrite those pixels on the
//     device, so text and graphics keep the order the firmware drew them in.
// Only what changed is composed again, and the caller is told which panel
// rows that touched: the panel is slow to refresh, a row costs real time.
// Theme colours are mapped to the nearest of the panel's eight.

#include "CbDisplay.h"

#include "display.h"

#include "Adapters/adv/display/font.h"
#include "font6x10.h"
#include "font8x8_basic.h"

#include <cstring>

namespace {

constexpr int kW = kCbWidth, kH = kCbHeight;

color_t screenBgColor = COLOR_BG;
color_t screenFgColor = COLOR_NORMAL;
int cursorX = 0;
int cursorY = 0;
uint8_t screen[TEXT_HEIGHT * TEXT_WIDTH] = {0};
uint8_t colors[TEXT_HEIGHT * TEXT_WIDTH] = {0};
bool inverted[TEXT_HEIGHT * TEXT_WIDTH] = {false}; // drawn with display_putc(c, true)
bool changed[TEXT_HEIGHT * TEXT_WIDTH] = {false};

// Everything that is not text, in Advance pixels: 0 = nothing here, otherwise
// 1 + panel colour (bit 0 blue, 1 green, 2 red). kLine marks the set pixels of
// a bitmap, which must survive scaling even when one pixel wide.
constexpr uint8_t kLine = 0x80;
// A thin shape drawn over pixels that were already lines (a marker across a
// waveform): among the lines of one block, these are the ones kept.
constexpr uint8_t kTop = 0x40;
constexpr uint8_t kColorMask = 0x0F;
uint8_t plane[DISPLAY_WIDTH * DISPLAY_HEIGHT];

uint32_t pane[kCbPaneW * kH];
uint32_t frame[kW * kH]; // 0x00RRGGBB
bool wide = false;
uint32_t generation = 0;

// What has to be composed again: single cells, the pane, or everything. Per
// cell and not as one rectangle, because what moves while a song plays (level
// meter, time counter, channel boxes) sits in opposite corners: their bounding
// box is the whole screen. cellGfx marks the cells the plane has anything in.
bool dirtyAll = true;
bool dirtyPane = true;
bool cellDirty[TEXT_HEIGHT * TEXT_WIDTH] = {false};
bool cellGfx[TEXT_HEIGHT * TEXT_WIDTH] = {false};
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

// Glyphs above ASCII (the firmware's own symbols), scaled from the device font.
uint8_t extraGlyphs[FONT_CHAR_COUNT][kGlyphH];
bool extraReady = false;

inline void touchAll() {
  dirtyAll = true;
  generation++;
}

inline void touchPane() {
  dirtyPane = true;
  generation++;
}

// Graphics were drawn into this rectangle of the plane (Advance pixels).
inline void touchGraphics(int x0, int y0, int x1, int y1) {
  int cx0 = (x0 - DISPLAY_OFFSET) / CHAR_WIDTH, cx1 = (x1 - 1 - DISPLAY_OFFSET) / CHAR_WIDTH;
  const int cy0 = y0 / CHAR_HEIGHT;
  int cy1 = (y1 - 1) / CHAR_HEIGHT;
  cx0 = cx0 < 0 ? 0 : cx0;
  cx1 = cx1 >= TEXT_WIDTH ? TEXT_WIDTH - 1 : cx1;
  cy1 = cy1 >= TEXT_HEIGHT ? TEXT_HEIGHT - 1 : cy1;
  for (int cy = cy0; cy <= cy1; cy++) {
    for (int cx = cx0; cx <= cx1; cx++) {
      cellDirty[cy * TEXT_WIDTH + cx] = true;
      cellGfx[cy * TEXT_WIDTH + cx] = true;
    }
  }
  anyCellDirty = true;
  generation++;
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

void prepareExtraGlyphs() {
  for (int g = 0; g < FONT_CHAR_COUNT; g++) {
    for (int y = 0; y < kGlyphH; y++) {
      uint8_t bits = 0;
      for (int x = 0; x < kGlyphW; x++) {
        // Average the block of the 22 x 30 glyph this pixel stands for.
        const int x0 = x * FONT_CHAR_WIDTH / kGlyphW, x1 = (x + 1) * FONT_CHAR_WIDTH / kGlyphW;
        const int y0 = y * FONT_CHAR_HEIGHT / kGlyphH, y1 = (y + 1) * FONT_CHAR_HEIGHT / kGlyphH;
        int sum = 0, n = 0;
        for (int sy = y0; sy < y1; sy++) {
          for (int sx = x0; sx < x1; sx++) {
            sum += FONT[g][sy][sx];
            n++;
          }
        }
        if (n > 0 && sum / n > 80) {
          bits |= static_cast<uint8_t>(0x20 >> x);
        }
      }
      extraGlyphs[g][y] = bits;
    }
  }
  extraReady = true;
}

// Is pixel (col, row) of the cell lit for this character?
inline bool glyphPixel(uint8_t index, int col, int row, int cellW) {
  if (cellW == kGlyphW) {
    const uint8_t *rows = index < 95 ? kFont6x10[index]
                                     : extraGlyphs[index < FONT_CHAR_COUNT ? index : 0];
    return rows[row] & (0x20 >> col);
  }
  if (index < 95) {
    // 8 x 8 glyph in the 12 x 10 cell; its bit 0 is the leftmost pixel.
    return row >= 1 && row < 9 && col >= 2 && col < 10 &&
           (font8x8_basic[index + 32][row - 1] & (1 << (col - 2)));
  }
  // The firmware's symbols exist only in the small size: doubled across.
  return extraGlyphs[index < FONT_CHAR_COUNT ? index : 0][row] & (0x20 >> (col / 2));
}

// A cell drawn as text takes its rectangle back from the graphics plane.
void claimCell(int x, int y) {
  const int left = x * CHAR_WIDTH + DISPLAY_OFFSET, top = y * CHAR_HEIGHT;
  // Most cells never had graphics over them: nothing to take back then. The
  // firmware redraws many cells every frame, so this is the common path.
  if (cellGfx[y * TEXT_WIDTH + x] && left < DISPLAY_WIDTH) {
    const int n = left + CHAR_WIDTH <= DISPLAY_WIDTH ? CHAR_WIDTH : DISPLAY_WIDTH - left;
    for (int row = 0; row < CHAR_HEIGHT; row++) {
      std::memset(plane + (top + row) * DISPLAY_WIDTH + left, 0, static_cast<size_t>(n));
    }
  }
  cellGfx[y * TEXT_WIDTH + x] = false;
  cellDirty[y * TEXT_WIDTH + x] = true;
  anyCellDirty = true;
  generation++;
}

// Compose one text cell and whatever graphics lie over it.
void composeCell(int cx, int cy) {
  const int cellW = wide ? 2 * kGlyphW : kGlyphW;
  const int idx = cy * TEXT_WIDTH + cx;
  uint8_t fgc = toPanel(palette[colors[idx] >> 4]);
  uint8_t bgc = toPanel(palette[colors[idx] & 0xF]);
  if (fgc == bgc) {
    // Two theme colours the panel cannot tell apart. Plain text keeps its
    // background and gets a colour that shows on it. An inverted cell (cursor,
    // selection) whose two colours do differ in the theme gets the opposite
    // pair, so that it still stands out from its neighbours.
    const bool differ = palette[colors[idx] >> 4] != palette[colors[idx] & 0xF];
    if (inverted[idx] && differ) {
      bgc = fgc == 0 ? 7 : 0;
    } else {
      fgc = bgc == 0 ? 7 : 0;
    }
  }
  const uint32_t fg = panelRgb(fgc), bg = panelRgb(bgc);
  for (int row = 0; row < kGlyphH; row++) {
    uint32_t *dest = frame + (cy * kGlyphH + row) * kW + cx * cellW;
    for (int col = 0; col < cellW; col++) {
      dest[col] = glyphPixel(screen[idx], col, row, cellW) ? fg : bg;
    }
  }
  statCells++;
  if (!cellGfx[idx]) {
    return;
  }
  statGfxCells++;
  // Graphics on top, where the plane holds any.
  for (int py = cy * kGlyphH; py < (cy + 1) * kGlyphH; py++) {
    const int sy0 = py * CHAR_HEIGHT / kGlyphH, sy1 = (py + 1) * CHAR_HEIGHT / kGlyphH;
    for (int px = cx * cellW; px < (cx + 1) * cellW; px++) {
      const int sx0 = px * CHAR_WIDTH / cellW + DISPLAY_OFFSET;
      const int sx1 = (px + 1) * CHAR_WIDTH / cellW + DISPLAY_OFFSET;
      if (sx0 >= DISPLAY_WIDTH) {
        break;
      }
      // The middle of the block decides, unless the block holds a line: then
      // the line does, and a line drawn across other lines before those.
      const int mx = (sx0 + sx1) / 2 < DISPLAY_WIDTH ? (sx0 + sx1) / 2 : DISPLAY_WIDTH - 1;
      uint8_t pick = plane[((sy0 + sy1) / 2) * DISPLAY_WIDTH + mx];
      for (int sy = sy0; sy < sy1; sy++) {
        const uint8_t *src = plane + sy * DISPLAY_WIDTH;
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

void compose() {
  if (!extraReady) {
    prepareExtraGlyphs();
  }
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

void display_set_font_index(uint8_t) {}

void display_set_cursor(uint8_t x, uint8_t y) {
  cursorX = x;
  cursorY = y;
}

void display_putc(char c, bool invert) {
  if (cursorX < 0 || cursorX >= TEXT_WIDTH || cursorY < 0 || cursorY >= TEXT_HEIGHT) {
    return;
  }
  const int idx = cursorY * TEXT_WIDTH + cursorX;
  const uint8_t uc = static_cast<uint8_t>(c);
  if (uc >= 32) {
    screen[idx] = uc - 32;
    changed[idx] = true;
    inverted[idx] = invert;
    if (invert) {
      colors[idx] = ((screenBgColor & 0xF) << 4) | (screenFgColor & 0xF);
    } else {
      colors[idx] = ((screenFgColor & 0xF) << 4) | (screenBgColor & 0xF);
    }
  }
}

void display_print(const char *str, bool invert) {
  char c;
  while ((c = *str++)) {
    display_putc(c, invert);
  }
}

void display_set_foreground(color_t color) { screenFgColor = color; }

void display_set_background(color_t color) { screenBgColor = color; }

void display_clear(color_t color) {
  const int size = TEXT_WIDTH * TEXT_HEIGHT;
  std::memset(screen, 0, size);
  std::memset(colors, color, size);
  std::memset(inverted, 0, sizeof(inverted));
  std::memset(plane, 0, sizeof(plane));
  std::memset(cellGfx, 0, sizeof(cellGfx));
  std::memset(changed, 0, sizeof(changed));
  display_set_cursor(0, 0);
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
  for (int y = 0; y < TEXT_HEIGHT; y++) {
    for (int x = 0; x < TEXT_WIDTH; x++) {
      const int idx = y * TEXT_WIDTH + x;
      if (changed[idx]) {
        changed[idx] = false;
        claimCell(x, y);
      }
    }
  }
}

void display_draw_screen() { display_draw_region(0, 0, TEXT_WIDTH, TEXT_HEIGHT); }

void display_draw_region(uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
  for (int h = y; h < y + height && h < TEXT_HEIGHT; h++) {
    for (int w = x; w < x + width && w < TEXT_WIDTH; w++) {
      changed[h * TEXT_WIDTH + w] = false;
      claimCell(w, h);
    }
  }
}

void display_fill_rect(uint8_t color_index, uint16_t x, uint16_t y, uint16_t width,
                       uint16_t height) {
  if (width == 0 || height == 0 || x >= DISPLAY_WIDTH || y >= DISPLAY_HEIGHT) {
    return;
  }
  if (x + width > DISPLAY_WIDTH) {
    width = DISPLAY_WIDTH - x;
  }
  if (y + height > DISPLAY_HEIGHT) {
    height = DISPLAY_HEIGHT - y;
  }
  const uint8_t value = static_cast<uint8_t>(1 + toPanel(palette[color_index & 0xF]));
  // A thin shape (graph frame, marker, guide line) would fall between the
  // samples when the picture is scaled down: mark it to be kept, as bitmap
  // lines are. The background colour is left alone, it is what erases.
  const bool keep = (width < 4 || height < 3) && value != 1 + toPanel(palette[COLOR_BG]);
  for (int j = y; j < y + height; j++) {
    uint8_t *row = plane + j * DISPLAY_WIDTH + x;
    if (!keep) {
      std::memset(row, value, width);
      continue;
    }
    for (int i = 0; i < width; i++) {
      row[i] = static_cast<uint8_t>(value | kLine | ((row[i] & kLine) ? kTop : 0));
    }
  }
  touchGraphics(x, y, x + width, y + height);
}

void display_draw_mono_bitmap_rgb565(uint16_t x, uint16_t y, const uint8_t *bitmap,
                                     uint16_t width, uint16_t height, uint16_t row_bytes,
                                     uint16_t fg_color565, uint16_t bg_color565) {
  if (bitmap == nullptr || width == 0 || height == 0 || x >= DISPLAY_WIDTH || y >= DISPLAY_HEIGHT) {
    return;
  }
  uint8_t fg = toPanel(from565(fg_color565));
  const uint8_t bg = toPanel(from565(bg_color565));
  if (fg == bg) {
    fg = bg == 0 ? 7 : 0;
  }
  for (int row = 0; row < height; row++) {
    const int py = y + row;
    if (py >= DISPLAY_HEIGHT) {
      break;
    }
    for (int col = 0; col < width; col++) {
      const int px = x + col;
      if (px >= DISPLAY_WIDTH) {
        break;
      }
      const bool set = (bitmap[row * row_bytes + col / 8] & (0x80 >> (col % 8))) != 0;
      plane[py * DISPLAY_WIDTH + px] =
          set ? static_cast<uint8_t>(kLine | (1 + fg)) : static_cast<uint8_t>(1 + bg);
    }
  }
  touchGraphics(x, y, x + width < DISPLAY_WIDTH ? x + width : DISPLAY_WIDTH,
                y + height < DISPLAY_HEIGHT ? y + height : DISPLAY_HEIGHT);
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
