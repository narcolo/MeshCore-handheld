#pragma once

// Declarative data for the T9-style grid text editor -- the counterpart to
// KeyboardLayout.h's hierarchical tree, for the *other* editor
// (T9GridTextEditorScreen / T9InputState). Kept separate from
// T9InputState.h for the same reason KeyboardLayout.h is kept separate
// from TextInputState.h: "what the grid looks like" should never need a
// change to "what a button press does."
//
// Layout recovered from the alternative closed-source wio.bin firmware's
// on-screen keyboard during a static reverse-engineering pass (see
// reverse_wio/reports/text_input.md and
// reverse_wio/decompiled/interesting/t9_glyph_tables.txt in that
// analysis) -- a 4-row x 9-column grid in physical QWERTY key order. Only
// the *layout* is copied from that finding; the surrounding editing
// behavior (mode switching, backspace, accents, confirm/cancel) reuses
// this codebase's own existing key conventions instead of wio.bin's exact
// mechanism, which used dedicated blank grid cells for those and was
// never fully confirmed -- see T9InputState.h's top comment.
//
// Same internal character representation as KeyboardLayout.h: PolishFont5x7's
// single-byte codepage, not UTF-8. A cell value of 0 means "unused" -- not
// rendered, not selectable.

#include "KeyboardLayout.h"   // reuses KbPunct's leaf chars and KB_LANG_POLISH
#include <stdint.h>

static const int T9_ROWS = 4;
static const int T9_COLS = 9;
static const int T9_CELLS = T9_ROWS * T9_COLS;   // 36

namespace T9Grid {
  // Sentinel for the dedicated backspace cell -- not 0 ("unused, skip"),
  // not ' ' (a real, insertable character), and outside PolishFont5x7's
  // glyph range (0x20-0x91, see that file's header) so it can never
  // collide with a real letter/digit/punctuation mark. T9InputState
  // special-cases it in both handleKey() and cellChar()/cellIsBackspace();
  // the renderer draws it as "<-" rather than a literal glyph.
  static const char BACKSPACE = '\b';

  // Index 8 (the last cell of row 0) is always BACKSPACE, and index 30
  // (row 3, column 3 -- immediately after row 3's letters in LETTERS) is
  // always ' ' (space), in every table below, on purpose: one consistent
  // "top-right = delete, bottom row = space" muscle-memory pair across
  // every mode. Originally space lived at index 8 and backspace was bound
  // to KEY_CANCEL instead -- moved here because KEY_CANCEL's meaning then
  // depended on which phase you were in (delete at NAVIGATING, close-menu
  // everywhere else), which is exactly the kind of context-dependent
  // button behavior a dedicated, always-visible grid cell avoids. See
  // T9InputState.h's top comment for what KEY_CANCEL means now instead.

  // Canonical UPPERCASE ascii -- T9InputState applies the active case at
  // insert time (mirrors KeyboardLayout.h's KbLetters convention), so this
  // one grid is shared by both LOWER and UPPER modes, no duplication.
  static const char LETTERS[T9_CELLS] = {
    'Q','W','E','R','T','Y','U','I', BACKSPACE,
    'O','P','A','S','D','F','G','H',  0,
    'J','K','L','Z','X','C','V','B',  0,
     0 ,'N','M',' ', 0 , 0 , 0 , 0 , 0,
  };

  // Compact numeric pad, top-left aligned within the same 4x9 shape (every
  // mode uses one uniform grid size -- simpler state machine, and the
  // renderer already skips drawing 0 cells, so this just reads as a small
  // pad in the corner rather than a full-width grid).
  static const char DIGITS[T9_CELLS] = {
    '1','2','3', 0,0,0,0,0, BACKSPACE,
    '4','5','6', 0,0,0,0,0,0,
    '7','8','9', 0,0,0,0,0,0,
     0 ,'0', 0 ,' ',0,0,0,0,0,
  };

  // Same punctuation set as the hierarchical editor's KbPunct tree (not a
  // second, independently-maintained list) -- both editors offer identical
  // punctuation, just via a grid instead of a tree here.
  static const char PUNCT[T9_CELLS] = {
    KbPunct::cDot.leaf_char, KbPunct::cComma.leaf_char, KbPunct::cQ.leaf_char, KbPunct::cBang.leaf_char,
    KbPunct::cColon.leaf_char, KbPunct::cSemi.leaf_char, KbPunct::cDash.leaf_char, KbPunct::cUnder.leaf_char, BACKSPACE,
    KbPunct::cLParen.leaf_char, KbPunct::cRParen.leaf_char, KbPunct::cSQuote.leaf_char, KbPunct::cDQuote.leaf_char,
    KbPunct::cSlash.leaf_char, KbPunct::cBSlash.leaf_char, KbPunct::cAt.leaf_char, KbPunct::cHash.leaf_char, 0,
    KbPunct::cPlus.leaf_char, KbPunct::cEquals.leaf_char, KbPunct::cPercent.leaf_char, KbPunct::cAmp.leaf_char,
    KbPunct::cStar.leaf_char, KbPunct::cNewline.leaf_char, 0, 0, 0,
     0, 0, 0,' ', 0, 0, 0, 0, 0,
  };
}
