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

class FakeDisplay : public DisplayDriver {
public:
  static const int CHAR_W = 6;

  FakeDisplay(int w = 128, int h = 64) : DisplayDriver(w, h) {}

  bool isOn() override { return true; }
  void turnOn() override {}
  void turnOff() override {}
  void clear() override {}
  void startFrame(Color = DARK) override { drawn.clear(); }
  void setTextSize(int) override {}
  void setColor(Color c) override { color = c; }
  void setCursor(int x, int y) override { cursor_x = x; cursor_y = y; }
  void print(const char* str) override { drawn += str; }
  void fillRect(int, int, int, int) override {}
  void drawRect(int, int, int, int) override {}
  void drawXbm(int, int, const uint8_t*, int, int) override {}
  uint16_t getTextWidth(const char* str) override { return (uint16_t)(strlen(str) * CHAR_W); }
  void endFrame() override {}

  std::string drawn;
  Color color = DARK;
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
