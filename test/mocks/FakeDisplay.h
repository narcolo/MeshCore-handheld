#pragma once

// Minimal DisplayDriver stand-in for native testing of ui-handheld widgets.
// Records printed text as one flat string per frame so tests can assert on
// what would have been drawn, without needing real hardware or a real font
// renderer. getTextWidth() assumes a fixed-width font (6px/char, matching
// the actual SSD1306 5x7 font at text size 1) since that assumption is
// already baked into the widgets under test (see Widgets.h's own comments).

#include <string>
#include <cstring>
#include "helpers/ui/DisplayDriver.h"

// No real DisplayDriver.cpp (SSD1306Display.cpp etc.) is linked into the
// native test build, so UIColor's static members -- declared but not
// defined in DisplayDriver.h -- need a definition somewhere. `inline` (C++17)
// lets this header supply one without violating the one-definition rule
// across the multiple test .cpp files that include it.
inline ColorVal UIColor::window_bkg = 0;
inline ColorVal UIColor::title_bkg = 1;
inline ColorVal UIColor::title_txt = 2;
inline ColorVal UIColor::primary_txt = 3;
inline ColorVal UIColor::secondary_txt = 4;
inline ColorVal UIColor::warning_txt = 5;
inline ColorVal UIColor::popup_bkg = 6;
inline ColorVal UIColor::popup_txt = 7;
inline ColorVal UIColor::corp_blue = 8;

class FakeDisplay : public DisplayDriver {
public:
  static const int CHAR_W = 6;

  FakeDisplay(int w = 128, int h = 64) : DisplayDriver(w, h) {}

  bool isOn() override { return true; }
  void turnOn() override {}
  void turnOff() override {}
  void clear() override {}
  void startFrame(ColorVal = 0) override { drawn.clear(); }
  void setTextSize(int) override {}
  void setColor(ColorVal c) override { color = c; }
  void setCursor(int x, int y) override { cursor_x = x; cursor_y = y; }
  void print(const char* str) override { drawn += str; }
  void fillRect(int, int, int, int) override {}
  void drawRect(int, int, int, int) override {}
  void drawXbm(int, int, const uint8_t*, int, int) override {}
  uint16_t getTextWidth(const char* str) override { return (uint16_t)(strlen(str) * CHAR_W); }
  void endFrame() override {}

  std::string drawn;
  ColorVal color = 0;
  int cursor_x = 0, cursor_y = 0;
};

// Simulates a custom GFXfont's getTextWidth() behavior specifically: it
// measures the tight ink bounding box (GLYPH_W, narrower than the actual
// per-character cursor step), not the fixed advance width (ADVANCE) used
// when characters are actually drawn one after another. This is the exact
// shape of the real PolishFont5x7 regression -- see Widgets.h's
// LabelValueRow comment on why char_w must be measured as "MM" minus "M".
class TightBBoxFakeDisplay : public FakeDisplay {
public:
  static const int GLYPH_W = 5;
  static const int ADVANCE = 6;

  uint16_t getTextWidth(const char* str) override {
    size_t n = strlen(str);
    if (n == 0) return 0;
    return (uint16_t)((n - 1) * ADVANCE + GLYPH_W);
  }
};
