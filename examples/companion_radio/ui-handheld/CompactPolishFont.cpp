/**
** The original 3x5 font is licensed under the 3-clause BSD license:
**
** Copyright 1999 Brian J. Swetland
** Copyright 1999 Vassilii Khachaturov
** Portions (of vt100.c/vt100.h) copyright Dan Marks
**
** All rights reserved.
**
** Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions
** are met:
** 1. Redistributions of source code must retain the above copyright
**    notice, this list of conditions, and the following disclaimer.
** 2. Redistributions in binary form must reproduce the above copyright
**    notice, this list of conditions, and the following disclaimer in the
**    documentation and/or other materials provided with the distribution.
** 3. The name of the authors may not be used to endorse or promote products
**    derived from this software without specific prior written permission.
**
** THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
** IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
** OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
** IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
** INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
** NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
** THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
**
** Modifications to Tom Thumb for improved readability are from Robey Pointer,
** see: http://robey.lag.net/2010/01/23/tiny-monospace-font.html
**
** Feb 21, 2016: Conversion from Linux BDF --> Adafruit GFX font,
** William Skellenger (williamj@skellenger.net)
**
** Jan 09, 2020: Bitmaps compressed (no row padding), Andreas Merkle.
**
** (Reproduced here per the license's redistribution requirement -- this
** file's codepoints 0x20-0x7E below are Adafruit GFX's TomThumb, copied
** byte-for-byte from Fonts/TomThumb.h. See CompactPolishFont.h for how this
** file is used.)
*/

// CompactPolishFont: TomThumb-sized GFXfont with 18 Polish diacritic letters
// appended, for PolishSSD1306Display::setCompactFont() on this board (see
// plans/message-header-redesign.md). Mirrors PolishFont5x7's architecture
// (closed single-byte codepage 0x80-0x91, 0x7F repurposed as an
// unrenderable-character placeholder) at TomThumb's smaller, variable-width
// scale instead of PolishFont5x7's fixed 5x8 cell.
//
// Glyph provenance -- exactly two sources, clearly separated:
//   0x20-0x7E : copied byte-for-byte from Adafruit GFX Fonts/TomThumb.h
//               (TomThumbBitmaps[]/TomThumbGlyphs[], non-extended range;
//               license above applies to this range).
//   0x7F,
//   0x80-0x91 : locally authored for this file. 0x7F is a solid-block
//               unrenderable-character placeholder (same codepoint
//               PolishFont5x7 repurposes for this). 0x80-0x91 are the same
//               18 Polish letters as PolishFont5x7, hand-authored at this
//               font's smaller scale:
//   0x80 a-ogonek   0x81 A-ogonek   0x82 c-acute   0x83 C-acute
//   0x84 e-ogonek   0x85 E-ogonek   0x86 l-stroke  0x87 L-stroke
//   0x88 n-acute    0x89 N-acute    0x8A s-acute   0x8B S-acute
//   0x8C z-acute    0x8D Z-acute    0x8E z-dot     0x8F Z-dot
//   0x90 o-acute    0x91 O-acute
//
// First-draft flag: hand-authored at 3px-wide/5-6px-tall, smaller than
// PolishFont5x7's 5x7 -- diacritic marks (ogonek, acute, stroke, dot) are
// harder to render distinctly at this size, some letters may be hard to
// tell apart from their unaccented base until reviewed on real hardware
// (same caveat PolishFont5x7 shipped with).
//
// Codepoints 0x80-0x91 are NOT Unicode/UTF-8 -- same closed single-byte
// system as PolishFont5x7. PolishSSD1306Display::translateUTF8ToBlocks()
// decodes real UTF-8 into these codepoints before printing; this font only
// maps codepage bytes to glyphs, it does not decode UTF-8 itself.
//
// Defined in exactly one translation unit (this .cpp) -- CompactPolishFont.h
// exposes only `extern const GFXfont CompactPolishFont;`. Unlike
// PolishFont5x7/stock TomThumb (both currently emitted from two translation
// units each, since they're defined directly in headers included from both
// target.cpp and the shared main.cpp), this file's data is included nowhere
// else, so it can only ever be emitted once. See
// plans/message-header-redesign.md Step 3 for why this matters.

#include "CompactPolishFont.h"

namespace {

// clang-format off
// constexpr (not just const): the validators below read these arrays
// through constexpr functions at compile time (static_assert) -- GCC 7's
// -std=gnu++11 (this board's actual build standard) requires the array
// itself be declared constexpr for that to be a valid constant expression,
// not merely const-with-a-constant-initializer.
constexpr uint8_t CompactPolishFontBitmaps[] PROGMEM = {
    0x00,              /* 0x20 space */
    0xE8,              /* 0x21 exclam */
    0xB4,              /* 0x22 quotedbl */
    0xBE, 0xFA,        /* 0x23 numbersign */
    0x79, 0xE4,        /* 0x24 dollar */
    0x85, 0x42,        /* 0x25 percent */
    0xDB, 0xD6,        /* 0x26 ampersand */
    0xC0,              /* 0x27 quotesingle */
    0x6A, 0x40,        /* 0x28 parenleft */
    0x95, 0x80,        /* 0x29 parenright */
    0xAA, 0x80,        /* 0x2A asterisk */
    0x5D, 0x00,        /* 0x2B plus */
    0x60,              /* 0x2C comma */
    0xE0,              /* 0x2D hyphen */
    0x80,              /* 0x2E period */
    0x25, 0x48,        /* 0x2F slash */
    0x76, 0xDC,        /* 0x30 zero */
    0x75, 0x40,        /* 0x31 one */
    0xC5, 0x4E,        /* 0x32 two */
    0xC5, 0x1C,        /* 0x33 three */
    0xB7, 0x92,        /* 0x34 four */
    0xF3, 0x1C,        /* 0x35 five */
    0x73, 0xDE,        /* 0x36 six */
    0xE5, 0x48,        /* 0x37 seven */
    0xF7, 0xDE,        /* 0x38 eight */
    0xF7, 0x9C,        /* 0x39 nine */
    0xA0,              /* 0x3A colon */
    0x46,              /* 0x3B semicolon */
    0x2A, 0x22,        /* 0x3C less */
    0xE3, 0x80,        /* 0x3D equal */
    0x88, 0xA8,        /* 0x3E greater */
    0xE5, 0x04,        /* 0x3F question */
    0x57, 0xC6,        /* 0x40 at */
    0x57, 0xDA,        /* 0x41 A */
    0xD7, 0x5C,        /* 0x42 B */
    0x72, 0x46,        /* 0x43 C */
    0xD6, 0xDC,        /* 0x44 D */
    0xF3, 0xCE,        /* 0x45 E */
    0xF3, 0xC8,        /* 0x46 F */
    0x73, 0xD6,        /* 0x47 G */
    0xB7, 0xDA,        /* 0x48 H */
    0xE9, 0x2E,        /* 0x49 I */
    0x24, 0xD4,        /* 0x4A J */
    0xB7, 0x5A,        /* 0x4B K */
    0x92, 0x4E,        /* 0x4C L */
    0xBF, 0xDA,        /* 0x4D M */
    0xBF, 0xFA,        /* 0x4E N */
    0x56, 0xD4,        /* 0x4F O */
    0xD7, 0x48,        /* 0x50 P */
    0x56, 0xF6,        /* 0x51 Q */
    0xD7, 0xEA,        /* 0x52 R */
    0x71, 0x1C,        /* 0x53 S */
    0xE9, 0x24,        /* 0x54 T */
    0xB6, 0xD6,        /* 0x55 U */
    0xB6, 0xA4,        /* 0x56 V */
    0xB7, 0xFA,        /* 0x57 W */
    0xB5, 0x5A,        /* 0x58 X */
    0xB5, 0x24,        /* 0x59 Y */
    0xE5, 0x4E,        /* 0x5A Z */
    0xF2, 0x4E,        /* 0x5B bracketleft */
    0x88, 0x80,        /* 0x5C backslash */
    0xE4, 0x9E,        /* 0x5D bracketright */
    0x54,              /* 0x5E asciicircum */
    0xE0,              /* 0x5F underscore */
    0x90,              /* 0x60 grave */
    0xCE, 0xF0,        /* 0x61 a */
    0x9A, 0xDC,        /* 0x62 b */
    0x72, 0x30,        /* 0x63 c */
    0x2E, 0xD6,        /* 0x64 d */
    0x77, 0x30,        /* 0x65 e */
    0x2B, 0xA4,        /* 0x66 f */
    0x77, 0x94,        /* 0x67 g */
    0x9A, 0xDA,        /* 0x68 h */
    0xB8,              /* 0x69 i */
    0x20, 0x9A, 0x80,  /* 0x6A j */
    0x97, 0x6A,        /* 0x6B k */
    0xC9, 0x2E,        /* 0x6C l */
    0xFF, 0xD0,        /* 0x6D m */
    0xD6, 0xD0,        /* 0x6E n */
    0x56, 0xA0,        /* 0x6F o */
    0xD6, 0xE8,        /* 0x70 p */
    0x76, 0xB2,        /* 0x71 q */
    0x72, 0x40,        /* 0x72 r */
    0x79, 0xE0,        /* 0x73 s */
    0x5D, 0x26,        /* 0x74 t */
    0xB6, 0xB0,        /* 0x75 u */
    0xB7, 0xA0,        /* 0x76 v */
    0xBF, 0xF0,        /* 0x77 w */
    0xA9, 0x50,        /* 0x78 x */
    0xB5, 0x94,        /* 0x79 y */
    0xEF, 0x70,        /* 0x7A z */
    0x6A, 0x26,        /* 0x7B braceleft */
    0xD8,              /* 0x7C bar */
    0xC8, 0xAC,        /* 0x7D braceright */
    0x78,              /* 0x7E asciitilde */
    // ---- locally authored below (first draft, see comment above) ----
    0xFF, 0xFE,        /* 0x7F block (unrenderable-character placeholder) */
    0xCE, 0xF2,        /* 0x80 a-ogonek */
    0x57, 0xDA, 0x40,  /* 0x81 A-ogonek */
    0x2E, 0x46,        /* 0x82 c-acute */
    0x2E, 0x48, 0xC0,  /* 0x83 C-acute */
    0x77, 0x32,        /* 0x84 e-ogonek */
    0xF3, 0xCE, 0x40,  /* 0x85 E-ogonek */
    0xCB, 0xAE,        /* 0x86 l-stroke */
    0x93, 0xCE,        /* 0x87 L-stroke */
    0x3A, 0xDA,        /* 0x88 n-acute */
    0x37, 0xFF, 0x40,  /* 0x89 N-acute */
    0x2F, 0x3C,        /* 0x8A s-acute */
    0x2E, 0x23, 0x80,  /* 0x8B S-acute */
    0x3D, 0xEE,        /* 0x8C z-acute */
    0x3C, 0xA9, 0xC0,  /* 0x8D Z-acute */
    0x5D, 0xEE,        /* 0x8E z-dot */
    0x5C, 0xA9, 0xC0,  /* 0x8F Z-dot */
    0x2A, 0xD4,        /* 0x90 o-acute */
    0x2A, 0xDA, 0x80,  /* 0x91 O-acute */
};

/* {offset, width, height, xAdvance, xOffset, yOffset} */
constexpr GFXglyph CompactPolishFontGlyphs[] PROGMEM = {
    {0, 1, 1, 2, 0, -5},   /* 0x20 space */
    {1, 1, 5, 2, 0, -5},   /* 0x21 exclam */
    {2, 3, 2, 4, 0, -5},   /* 0x22 quotedbl */
    {3, 3, 5, 4, 0, -5},   /* 0x23 numbersign */
    {5, 3, 5, 4, 0, -5},   /* 0x24 dollar */
    {7, 3, 5, 4, 0, -5},   /* 0x25 percent */
    {9, 3, 5, 4, 0, -5},   /* 0x26 ampersand */
    {11, 1, 2, 2, 0, -5},  /* 0x27 quotesingle */
    {12, 2, 5, 3, 0, -5},  /* 0x28 parenleft */
    {14, 2, 5, 3, 0, -5},  /* 0x29 parenright */
    {16, 3, 3, 4, 0, -5},  /* 0x2A asterisk */
    {18, 3, 3, 4, 0, -4},  /* 0x2B plus */
    {20, 2, 2, 3, 0, -2},  /* 0x2C comma */
    {21, 3, 1, 4, 0, -3},  /* 0x2D hyphen */
    {22, 1, 1, 2, 0, -1},  /* 0x2E period */
    {23, 3, 5, 4, 0, -5},  /* 0x2F slash */
    {25, 3, 5, 4, 0, -5},  /* 0x30 zero */
    {27, 2, 5, 3, 0, -5},  /* 0x31 one */
    {29, 3, 5, 4, 0, -5},  /* 0x32 two */
    {31, 3, 5, 4, 0, -5},  /* 0x33 three */
    {33, 3, 5, 4, 0, -5},  /* 0x34 four */
    {35, 3, 5, 4, 0, -5},  /* 0x35 five */
    {37, 3, 5, 4, 0, -5},  /* 0x36 six */
    {39, 3, 5, 4, 0, -5},  /* 0x37 seven */
    {41, 3, 5, 4, 0, -5},  /* 0x38 eight */
    {43, 3, 5, 4, 0, -5},  /* 0x39 nine */
    {45, 1, 3, 2, 0, -4},  /* 0x3A colon */
    {46, 2, 4, 3, 0, -4},  /* 0x3B semicolon */
    {47, 3, 5, 4, 0, -5},  /* 0x3C less */
    {49, 3, 3, 4, 0, -4},  /* 0x3D equal */
    {51, 3, 5, 4, 0, -5},  /* 0x3E greater */
    {53, 3, 5, 4, 0, -5},  /* 0x3F question */
    {55, 3, 5, 4, 0, -5},  /* 0x40 at */
    {57, 3, 5, 4, 0, -5},  /* 0x41 A */
    {59, 3, 5, 4, 0, -5},  /* 0x42 B */
    {61, 3, 5, 4, 0, -5},  /* 0x43 C */
    {63, 3, 5, 4, 0, -5},  /* 0x44 D */
    {65, 3, 5, 4, 0, -5},  /* 0x45 E */
    {67, 3, 5, 4, 0, -5},  /* 0x46 F */
    {69, 3, 5, 4, 0, -5},  /* 0x47 G */
    {71, 3, 5, 4, 0, -5},  /* 0x48 H */
    {73, 3, 5, 4, 0, -5},  /* 0x49 I */
    {75, 3, 5, 4, 0, -5},  /* 0x4A J */
    {77, 3, 5, 4, 0, -5},  /* 0x4B K */
    {79, 3, 5, 4, 0, -5},  /* 0x4C L */
    {81, 3, 5, 4, 0, -5},  /* 0x4D M */
    {83, 3, 5, 4, 0, -5},  /* 0x4E N */
    {85, 3, 5, 4, 0, -5},  /* 0x4F O */
    {87, 3, 5, 4, 0, -5},  /* 0x50 P */
    {89, 3, 5, 4, 0, -5},  /* 0x51 Q */
    {91, 3, 5, 4, 0, -5},  /* 0x52 R */
    {93, 3, 5, 4, 0, -5},  /* 0x53 S */
    {95, 3, 5, 4, 0, -5},  /* 0x54 T */
    {97, 3, 5, 4, 0, -5},  /* 0x55 U */
    {99, 3, 5, 4, 0, -5},  /* 0x56 V */
    {101, 3, 5, 4, 0, -5}, /* 0x57 W */
    {103, 3, 5, 4, 0, -5}, /* 0x58 X */
    {105, 3, 5, 4, 0, -5}, /* 0x59 Y */
    {107, 3, 5, 4, 0, -5}, /* 0x5A Z */
    {109, 3, 5, 4, 0, -5}, /* 0x5B bracketleft */
    {111, 3, 3, 4, 0, -4}, /* 0x5C backslash */
    {113, 3, 5, 4, 0, -5}, /* 0x5D bracketright */
    {115, 3, 2, 4, 0, -5}, /* 0x5E asciicircum */
    {116, 3, 1, 4, 0, -1}, /* 0x5F underscore */
    {117, 2, 2, 3, 0, -5}, /* 0x60 grave */
    {118, 3, 4, 4, 0, -4}, /* 0x61 a */
    {120, 3, 5, 4, 0, -5}, /* 0x62 b */
    {122, 3, 4, 4, 0, -4}, /* 0x63 c */
    {124, 3, 5, 4, 0, -5}, /* 0x64 d */
    {126, 3, 4, 4, 0, -4}, /* 0x65 e */
    {128, 3, 5, 4, 0, -5}, /* 0x66 f */
    {130, 3, 5, 4, 0, -4}, /* 0x67 g */
    {132, 3, 5, 4, 0, -5}, /* 0x68 h */
    {134, 1, 5, 2, 0, -5}, /* 0x69 i */
    {135, 3, 6, 4, 0, -5}, /* 0x6A j */
    {138, 3, 5, 4, 0, -5}, /* 0x6B k */
    {140, 3, 5, 4, 0, -5}, /* 0x6C l */
    {142, 3, 4, 4, 0, -4}, /* 0x6D m */
    {144, 3, 4, 4, 0, -4}, /* 0x6E n */
    {146, 3, 4, 4, 0, -4}, /* 0x6F o */
    {148, 3, 5, 4, 0, -4}, /* 0x70 p */
    {150, 3, 5, 4, 0, -4}, /* 0x71 q */
    {152, 3, 4, 4, 0, -4}, /* 0x72 r */
    {154, 3, 4, 4, 0, -4}, /* 0x73 s */
    {156, 3, 5, 4, 0, -5}, /* 0x74 t */
    {158, 3, 4, 4, 0, -4}, /* 0x75 u */
    {160, 3, 4, 4, 0, -4}, /* 0x76 v */
    {162, 3, 4, 4, 0, -4}, /* 0x77 w */
    {164, 3, 4, 4, 0, -4}, /* 0x78 x */
    {166, 3, 5, 4, 0, -4}, /* 0x79 y */
    {168, 3, 4, 4, 0, -4}, /* 0x7A z */
    {170, 3, 5, 4, 0, -5}, /* 0x7B braceleft */
    {172, 1, 5, 2, 0, -5}, /* 0x7C bar */
    {173, 3, 5, 4, 0, -5}, /* 0x7D braceright */
    {175, 3, 2, 4, 0, -5}, /* 0x7E asciitilde */
    // ---- locally authored below (first draft, see comment above) ----
    {176, 3, 5, 4, 0, -5}, /* 0x7F block */
    {178, 3, 5, 4, 0, -4}, /* 0x80 a-ogonek */
    {180, 3, 6, 4, 0, -5}, /* 0x81 A-ogonek */
    {183, 3, 5, 4, 0, -5}, /* 0x82 c-acute */
    {185, 3, 6, 4, 0, -6}, /* 0x83 C-acute */
    {188, 3, 5, 4, 0, -4}, /* 0x84 e-ogonek */
    {190, 3, 6, 4, 0, -5}, /* 0x85 E-ogonek */
    {193, 3, 5, 4, 0, -5}, /* 0x86 l-stroke */
    {195, 3, 5, 4, 0, -5}, /* 0x87 L-stroke */
    {197, 3, 5, 4, 0, -5}, /* 0x88 n-acute */
    {199, 3, 6, 4, 0, -6}, /* 0x89 N-acute */
    {202, 3, 5, 4, 0, -5}, /* 0x8A s-acute */
    {204, 3, 6, 4, 0, -6}, /* 0x8B S-acute */
    {207, 3, 5, 4, 0, -5}, /* 0x8C z-acute */
    {209, 3, 6, 4, 0, -6}, /* 0x8D Z-acute */
    {212, 3, 5, 4, 0, -5}, /* 0x8E z-dot */
    {214, 3, 6, 4, 0, -6}, /* 0x8F Z-dot */
    {217, 3, 5, 4, 0, -5}, /* 0x90 o-acute */
    {219, 3, 6, 4, 0, -6}, /* 0x91 O-acute */
};
// clang-format on

// ---- Compile-time size check (Step 3): must be exactly 0x91-0x20+1 = 114
// entries. Enforced by both hardware builds (_ble/_usb compile this .cpp);
// NOT reachable from `pio test -e native`, which compiles only
// src/Utils.cpp against googletest with no Adafruit GFX dependency at all
// (platformio.ini:158-171) and can't see this file. A missing glyph entry
// would silently shift every later codepoint to the wrong bitmap while
// still producing a valid build -- this catches that class of bug at
// compile time in the real firmware build.
constexpr int kGlyphCount = sizeof(CompactPolishFontGlyphs) / sizeof(CompactPolishFontGlyphs[0]);
static_assert(kGlyphCount == 0x91 - 0x20 + 1,
              "CompactPolishFontGlyphs must have exactly 114 entries (0x20-0x91)");

// ---- Automated bitmap-table validator (Step 3) ----
// Structural correctness only (offsets/spans tile the bitmap array exactly)
// -- does NOT prove a glyph looks like the intended letter; see
// plans/message-header-redesign.md Appendix A for the separate temporary
// atlas screen used to eyeball actual shapes on hardware.
//
// Written as single-return-statement recursion, not a for-loop: this board's
// actual build uses `-std=gnu++11` (verified via `pio run -v`, despite
// env:native using c++17 -- the two are not the same toolchain invocation),
// and strict C++11 constexpr functions must be exactly one return statement.
constexpr int glyphByteSpan(int width, int height) {
  return (width * height + 7) / 8;
}

constexpr bool glyphOffsetOk(const GFXglyph* g, int i, int count, int bitmapBytes) {
  return (i > 0 && g[i].bitmapOffset < g[i - 1].bitmapOffset)
           ? false
           : (i + 1 < count)
               ? (g[i + 1].bitmapOffset >= g[i].bitmapOffset + glyphByteSpan(g[i].width, g[i].height))
               : (g[i].bitmapOffset + glyphByteSpan(g[i].width, g[i].height) == bitmapBytes);
}

constexpr bool bitmapTableIsStructurallyValidFrom(const GFXglyph* g, int i, int count, int bitmapBytes) {
  return (i >= count)
           ? true
           : glyphOffsetOk(g, i, count, bitmapBytes)
               ? bitmapTableIsStructurallyValidFrom(g, i + 1, count, bitmapBytes)
               : false;
}

constexpr bool bitmapTableIsStructurallyValid(const GFXglyph* g, int count, int bitmapBytes) {
  return bitmapTableIsStructurallyValidFrom(g, 0, count, bitmapBytes);
}

static_assert(bitmapTableIsStructurallyValid(CompactPolishFontGlyphs, kGlyphCount,
                                              sizeof(CompactPolishFontBitmaps)),
              "CompactPolishFontGlyphs bitmap offsets/spans don't exactly tile "
              "CompactPolishFontBitmaps -- check for a wrong offset, an overlapping "
              "bitmap, an out-of-range glyph, or a trailing overrun/underrun");

// Independent, hand-transcribed expected-metrics table for the 19
// hand-authored glyphs (0x7F, 0x80-0x91) -- deliberately a separate
// transcription, not generated from CompactPolishFontGlyphs above, so a
// hand-transcription slip made once when authoring the real table isn't
// silently mirrored into whatever would "catch" it (see
// plans/message-header-redesign.md Step 3, "checked against an independent
// source of truth"). bitmapOffset is intentionally excluded here (it's
// already fully covered by the structural validator above, and depends on
// where the copied ASCII range ends, not on this glyph's own identity).
struct ExpectedGlyph {
  uint16_t codepoint;
  uint8_t width, height, xAdvance;
  int8_t xOffset, yOffset;
};

constexpr ExpectedGlyph kExpectedHandAuthored[] = {
  {0x7F, 3, 5, 4, 0, -5}, // block
  {0x80, 3, 5, 4, 0, -4}, // a-ogonek
  {0x81, 3, 6, 4, 0, -5}, // A-ogonek
  {0x82, 3, 5, 4, 0, -5}, // c-acute
  {0x83, 3, 6, 4, 0, -6}, // C-acute
  {0x84, 3, 5, 4, 0, -4}, // e-ogonek
  {0x85, 3, 6, 4, 0, -5}, // E-ogonek
  {0x86, 3, 5, 4, 0, -5}, // l-stroke
  {0x87, 3, 5, 4, 0, -5}, // L-stroke
  {0x88, 3, 5, 4, 0, -5}, // n-acute
  {0x89, 3, 6, 4, 0, -6}, // N-acute
  {0x8A, 3, 5, 4, 0, -5}, // s-acute
  {0x8B, 3, 6, 4, 0, -6}, // S-acute
  {0x8C, 3, 5, 4, 0, -5}, // z-acute
  {0x8D, 3, 6, 4, 0, -6}, // Z-acute
  {0x8E, 3, 5, 4, 0, -5}, // z-dot
  {0x8F, 3, 6, 4, 0, -6}, // Z-dot
  {0x90, 3, 5, 4, 0, -5}, // o-acute
  {0x91, 3, 6, 4, 0, -6}, // O-acute
};
constexpr int kExpectedHandAuthoredCount = sizeof(kExpectedHandAuthored) / sizeof(kExpectedHandAuthored[0]);

// Same single-return-statement/recursion constraint as the validator above
// (strict C++11 constexpr, this board's actual build standard).
constexpr bool oneHandAuthoredGlyphMatches(const GFXglyph* g, int firstCodepoint, int i) {
  return g[kExpectedHandAuthored[i].codepoint - firstCodepoint].width == kExpectedHandAuthored[i].width
      && g[kExpectedHandAuthored[i].codepoint - firstCodepoint].height == kExpectedHandAuthored[i].height
      && g[kExpectedHandAuthored[i].codepoint - firstCodepoint].xAdvance == kExpectedHandAuthored[i].xAdvance
      && g[kExpectedHandAuthored[i].codepoint - firstCodepoint].xOffset == kExpectedHandAuthored[i].xOffset
      && g[kExpectedHandAuthored[i].codepoint - firstCodepoint].yOffset == kExpectedHandAuthored[i].yOffset;
}

constexpr bool handAuthoredMetricsMatchExpectedFrom(const GFXglyph* g, int firstCodepoint, int i) {
  return (i >= kExpectedHandAuthoredCount)
           ? true
           : oneHandAuthoredGlyphMatches(g, firstCodepoint, i)
               ? handAuthoredMetricsMatchExpectedFrom(g, firstCodepoint, i + 1)
               : false;
}

constexpr bool handAuthoredMetricsMatchExpected(const GFXglyph* g, int firstCodepoint) {
  return handAuthoredMetricsMatchExpectedFrom(g, firstCodepoint, 0);
}

static_assert(handAuthoredMetricsMatchExpected(CompactPolishFontGlyphs, 0x20),
              "one of the 19 hand-authored glyphs (0x7F, 0x80-0x91) doesn't match its "
              "documented metric contract in kExpectedHandAuthored -- check for a "
              "hand-transcription typo in one of the two tables");

} // namespace

const GFXfont CompactPolishFont PROGMEM = {
  (uint8_t*)CompactPolishFontBitmaps,
  (GFXglyph*)CompactPolishFontGlyphs,
  0x20, 0x91, 6
};
