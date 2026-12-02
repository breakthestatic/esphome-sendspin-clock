// SPDX-License-Identifier: MIT
// sb_display.h - Squeezebox-style rendering for an ESPHome display lambda.
//
// Draws text with the two Squeezebox bitmap fonts through sb_font.h, magnified
// by an integer scale. Each source pixel becomes a (scale - dotgap) square
// with a dark gutter on its right and bottom edges, which mimics the dot
// structure of the original VFD.
//
// sb_font.h is NOT part of this repository. Generate it from the Squeezebox
// font bitmaps with tools/gen_font_header.py and put it next to your device
// YAML (see the README).
//
// The clock geometry (1px glyph gap, centering on the digit ink band, yoff
// clamp) follows the squeezelite-esp32 bigclock module.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <algorithm>

#include "esphome/components/display/display.h"
#include "esphome/core/hal.h"
#if !__has_include("sb_font.h")
#error "sb_font.h not found. Generate it with tools/gen_font_header.py and put it next to your device YAML. See the README."
#endif
#include "sb_font.h"

namespace sb_display {

using esphome::display::Display;
using sb_font::Font;

// Gap between clock digits in source pixels. The squeezelite build used 1.
static const int CLOCK_GLYPH_GAP = 1;

// Unicode code points that exist in the cp1252 bitmap (from LMS Fonts.pm).
struct Cp1252Map {
  uint32_t unicode;
  uint8_t index;
};
static const Cp1252Map CP1252[] = {
    {0x20AC, 0x80}, {0x201A, 0x82}, {0x0192, 0x83}, {0x201E, 0x84}, {0x2026, 0x85},
    {0x2020, 0x86}, {0x2021, 0x87}, {0x02C6, 0x88}, {0x2030, 0x89}, {0x0160, 0x8A},
    {0x2039, 0x8B}, {0x0152, 0x8C}, {0x017D, 0x8E}, {0x2018, 0x91}, {0x2019, 0x92},
    {0x201C, 0x93}, {0x201D, 0x94}, {0x2022, 0x95}, {0x2013, 0x96}, {0x2014, 0x97},
    {0x02DC, 0x98}, {0x2122, 0x99}, {0x0161, 0x9A}, {0x203A, 0x9B}, {0x0153, 0x9C},
    {0x017E, 0x9E}, {0x0178, 0x9F},
};

// Decode UTF-8 into glyph indices for the bitmap fonts. Characters the fonts
// can't show become '?'. Invalid UTF-8 bytes are treated as Latin-1.
inline std::vector<uint8_t> to_glyphs(const std::string &s) {
  std::vector<uint8_t> out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    uint8_t c = static_cast<uint8_t>(s[i]);
    uint32_t cp;
    int extra;
    if (c < 0x80) {
      cp = c;
      extra = 0;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      extra = 3;
    } else {
      cp = c;
      extra = 0;
    }
    bool ok = i + extra < s.size() || extra == 0;
    for (int k = 1; ok && k <= extra; k++) {
      uint8_t cc = static_cast<uint8_t>(s[i + k]);
      if ((cc & 0xC0) != 0x80) {
        ok = false;
        break;
      }
      cp = (cp << 6) | (cc & 0x3F);
    }
    if (!ok) {
      cp = c;
      extra = 0;
    }
    i += 1 + extra;

    uint8_t idx = '?';
    if (cp >= 0x20 && cp < 0x7F) {
      idx = static_cast<uint8_t>(cp);
    } else if (cp >= 0xA0 && cp <= 0xFF) {
      idx = static_cast<uint8_t>(cp);
    } else if (cp >= 0x80) {
      for (const auto &m : CP1252) {
        if (m.unicode == cp) {
          idx = m.index;
          break;
        }
      }
    } else {
      continue;  // drop control characters
    }
    out.push_back(idx);
  }
  return out;
}

inline const sb_font::Glyph &glyph(const Font &f, uint8_t idx) {
  if (idx < f.first || idx > f.last)
    idx = '?';
  return f.glyphs[idx - f.first];
}

// Width in source pixels, with `gap` source pixels between glyphs.
inline int text_width(const Font &f, const std::vector<uint8_t> &g, int gap) {
  int w = 0;
  for (size_t i = 0; i < g.size(); i++) {
    if (i)
      w += gap;
    w += glyph(f, g[i]).width;
  }
  return w;
}

// Draw glyphs with the top-left of the font's ink band at (x0, y0) in panel
// pixels. Only rows [row_from, row_from + row_count) of the band are drawn.
// Blocks outside the panel, or outside the [clip_l, clip_r) window, are skipped.
inline void draw_glyphs(Display &it, const Font &f, const std::vector<uint8_t> &g, int x0,
                        int y0, int scale, int dotgap, int gap, int row_from, int row_count,
                        int clip_l, int clip_r) {
  const int pw = std::min(it.get_width(), clip_r);
  const int ph = it.get_height();
  int lit = scale - dotgap;
  if (lit < 1)
    lit = 1;
  int x = x0;
  for (size_t i = 0; i < g.size(); i++) {
    if (i)
      x += gap * scale;
    const auto &gl = glyph(f, g[i]);
    for (int col = 0; col < gl.width; col++) {
      const int px = x + col * scale;
      if (px + scale > pw)  // block would cross the right edge of the window
        return;
      if (px < clip_l)      // block starts left of the window
        continue;
      const uint32_t mask = f.cols[gl.offset + col];
      for (int r = row_from; r < row_from + row_count; r++) {
        if (!(mask & (1u << r)))
          continue;
        const int py = y0 + r * scale;
        if (py >= ph || py + scale <= 0)
          continue;
        it.filled_rectangle(px, py, lit, lit);
      }
    }
    x += gl.width * scale;
  }
}

// Full-height clock, centered on the digit ink band and nudged by yoff
// (negative = up). Same geometry as the squeezelite-esp32 bigclock.
inline void draw_clock(Display &it, const std::string &text, int scale, int dotgap, int yoff) {
  const Font &f = sb_font::SMALL;
  if (scale < 1)
    scale = 1;
  if (dotgap < 0)
    dotgap = 0;
  if (dotgap > scale - 1)
    dotgap = scale - 1;

  auto g = to_glyphs(text);
  const int pw = it.get_width();
  const int ph = it.get_height();
  const int w = text_width(f, g, CLOCK_GLYPH_GAP) * scale;
  const int ink_h = f.digit_h * scale;

  int x0 = (pw - w) / 2;
  if (x0 < 0)
    x0 = 0;
  // y0 is the top of the font band; the digit ink starts digit_top rows below.
  int y0 = (ph - ink_h) / 2 - f.digit_top * scale + yoff;
  const int y_min = -f.digit_top * scale;
  const int y_max = ph - ink_h - f.digit_top * scale;
  if (y0 > y_max)
    y0 = y_max;
  if (y0 < y_min)
    y0 = y_min;

  draw_glyphs(it, f, g, x0, y0, scale, dotgap, CLOCK_GLYPH_GAP, 0, f.height, 0, pw);
}

// One line of text, left-aligned at x = 0. If it is wider than the panel it
// scrolls left continuously (marquee), restarting `pause_ms` after each loop.
class ScrollLine {
 public:
  void draw(Display &it, const Font &f, const std::string &text, int y_cell, int scale,
            int dotgap, uint32_t px_per_sec, int x, int w_region) {
    if (text != this->text_) {
      this->text_ = text;
      this->glyphs_ = to_glyphs(text);
      this->start_ms_ = esphome::millis();
    }
    this->w_ = text_width(f, this->glyphs_, f.interspace) * scale;
    this->w_region_ = w_region;
    this->px_per_sec_ = px_per_sec;
    // y_cell is the row of the 32-row LMS cell; place the band where LMS would.
    const int y0 = (y_cell + f.cell_top) * scale;
    const int clip_l = x;
    const int clip_r = x + w_region;
    const int offset = this->offset_now_();
    this->drawn_offset_ = offset;

    if (this->scrolls_()) {
      const int spacing = w_region / 3;  // blank gap before the text repeats
      draw_glyphs(it, f, this->glyphs_, x - offset, y0, scale, dotgap, f.interspace, 0, f.height,
                  clip_l, clip_r);
      draw_glyphs(it, f, this->glyphs_, x - offset + this->w_ + spacing, y0, scale, dotgap,
                  f.interspace, 0, f.height, clip_l, clip_r);
      return;
    }
    draw_glyphs(it, f, this->glyphs_, x, y0, scale, dotgap, f.interspace, 0, f.height, clip_l,
                clip_r);
  }

  // True if a draw now would differ from the last one: new text, or the
  // scroll position has moved. Text that fits never needs a redraw.
  bool needs_redraw(const std::string &text) const {
    return text != this->text_ || this->offset_now_() != this->drawn_offset_;
  }
  bool text_changed(const std::string &text) const { return text != this->text_; }

 private:
  static const uint32_t PAUSE_MS = 2000;  // still time at the start of each loop

  bool scrolls_() const { return this->w_ > this->w_region_ && this->px_per_sec_ > 0; }
  int offset_now_() const {
    if (!this->scrolls_())
      return 0;
    const int spacing = this->w_region_ / 3;
    const uint32_t loop_px = static_cast<uint32_t>(this->w_ + spacing);
    const uint32_t loop_ms = PAUSE_MS + loop_px * 1000 / this->px_per_sec_;
    const uint32_t t = (esphome::millis() - this->start_ms_) % loop_ms;
    if (t <= PAUSE_MS)
      return 0;
    return static_cast<int>((t - PAUSE_MS) * this->px_per_sec_ / 1000);
  }

  std::string text_;
  std::vector<uint8_t> glyphs_;
  uint32_t start_ms_{0};
  int w_{0};
  int w_region_{0};
  uint32_t px_per_sec_{0};
  int drawn_offset_{-1};  // -1 = never drawn
};

// Squeezebox two-line now-playing layout, scaled 2x to fill 256x64:
// top line in standard.1 (artist), bottom line in standard.2 (title).
class NowPlaying {
 public:
  // Text is drawn inside [x, x + w_region); the default is the whole panel.
  void draw(Display &it, const std::string &top, const std::string &bottom, int dotgap,
            uint32_t px_per_sec, int x = 0, int w_region = -1) {
    const int scale = 2;
    if (w_region < 0)
      w_region = it.get_width() - x;
    if (dotgap > scale - 1)
      dotgap = scale - 1;
    this->top_.draw(it, sb_font::SMALL, top, 0, scale, dotgap, px_per_sec, x, w_region);
    this->bottom_.draw(it, sb_font::LARGE, bottom, 0, scale, dotgap, px_per_sec, x, w_region);
  }

  // True if either line has new text or has scrolled since the last draw.
  bool needs_redraw(const std::string &top, const std::string &bottom) const {
    return this->top_.needs_redraw(top) || this->bottom_.needs_redraw(bottom);
  }
  // True if either line has new text (as opposed to only having scrolled).
  bool text_changed(const std::string &top, const std::string &bottom) const {
    return this->top_.text_changed(top) || this->bottom_.text_changed(bottom);
  }

 private:
  ScrollLine top_;
  ScrollLine bottom_;
};

// The single now-playing screen, shared by the display lambda (draw) and the
// redraw timer (needs_redraw) so both see the same scroll state.
inline NowPlaying &now_playing() {
  static NowPlaying screen;
  return screen;
}

}  // namespace sb_display
