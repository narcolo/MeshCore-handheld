#pragma once

#include <Adafruit_GFX.h>

// Compact, Polish-capable GFXfont -- TomThumb-sized replacement for stock
// Adafruit TomThumb, used by PolishSSD1306Display::setCompactFont() on this
// board. Declaration only: the bitmap array, glyph table, and this GFXfont
// object are defined exactly once, in CompactPolishFont.cpp -- not copied
// into multiple translation units the way PolishFont5x7/stock TomThumb
// currently are (see plans/message-header-redesign.md, Step 3).
extern const GFXfont CompactPolishFont;
