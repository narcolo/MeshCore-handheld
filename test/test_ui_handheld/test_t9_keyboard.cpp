#include <gtest/gtest.h>
#include <cstring>
#include "T9InputState.h"

// Helpers ---------------------------------------------------------------

static T9InputState freshEditor(char* buf, int cap, int max_len = 160) {
  T9InputState s;
  s.reset(buf, cap, max_len);
  return s;
}

// Types a throwaway 'Q' (the grid's (0,0) cell, auto-capitalized per spec)
// purely to consume the "first letter of a message is uppercase" flag --
// mirrors test_keyboard.cpp's consumeAutoCap(). Leaves "Q" at the front of
// the buffer. Assumes the editor is fresh (row 0, col 0).
static void consumeAutoCap(T9InputState& s) {
  s.handleKey(KEY_ENTER);   // (0,0) = 'Q' -- auto-cap flag now cleared, mode back to LOWER
}

// ---------------------------------------------------------------------
// 1. Grid navigation: row clamps (no wrap), column wraps
// ---------------------------------------------------------------------
TEST(T9Keyboard, RowMovementClampsAtTopAndBottom) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  EXPECT_EQ(s.gridRow(), 0);
  s.handleKey(KEY_UP);            // already at row 0 -- must not wrap to row 3
  EXPECT_EQ(s.gridRow(), 0);

  for (int i = 0; i < T9_ROWS + 2; i++) s.handleKey(KEY_DOWN);
  EXPECT_EQ(s.gridRow(), T9_ROWS - 1);   // clamped at the bottom, not wrapped back to 0
}

TEST(T9Keyboard, ColumnMovementWraps) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  EXPECT_EQ(s.gridCol(), 0);
  s.handleKey(KEY_LEFT);          // wraps left, past column 0
  EXPECT_EQ(s.gridCol(), T9_COLS - 1);
  s.handleKey(KEY_RIGHT);         // wraps back
  EXPECT_EQ(s.gridCol(), 0);

  for (int i = 0; i < T9_COLS; i++) s.handleKey(KEY_RIGHT);
  EXPECT_EQ(s.gridCol(), 0);      // a full lap lands back on the start column
}

// ---------------------------------------------------------------------
// 2. Inserting a letter, first-letter auto-capitalization
// ---------------------------------------------------------------------
TEST(T9Keyboard, FirstLetterIsAutoCapitalized) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  // (0,0) = 'Q'; mode defaults to LOWER, but auto-cap-pending forces the
  // first letter uppercase regardless -- same rule as the hierarchical editor.
  EXPECT_EQ(s.cellChar(0, 0), 'Q');
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "Q");
}

TEST(T9Keyboard, SecondLetterIsLowercaseAfterAutoCapConsumed) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);        // "Q"
  s.handleKey(KEY_RIGHT);   // (0,1) = 'W'
  EXPECT_EQ(s.cellChar(0, 1), 'w');   // lowercase now, mode reverted to LOWER
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "Qw");
}

TEST(T9Keyboard, SpaceDoesNotConsumeAutoCapPending) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN);      // row 3
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT);   // (3,3) = space
  EXPECT_EQ(s.cellChar(3, 3), ' ');
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), " ");
  // a real letter typed next should STILL be auto-capitalized
  s.handleKey(KEY_UP); s.handleKey(KEY_UP); s.handleKey(KEY_UP);   // back to row 0, same column
  EXPECT_EQ(s.cellChar(0, 3), 'R');   // shown uppercase -- auto-cap still pending
}

// ---------------------------------------------------------------------
// 3. Unused grid cells are true no-ops
// ---------------------------------------------------------------------
TEST(T9Keyboard, UnusedCellIsNoOp) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN);   // row 3
  EXPECT_EQ(s.cellChar(3, 0), 0);   // row 3, col 0 is unused in the letters grid
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "");       // nothing inserted
}

// ---------------------------------------------------------------------
// 4. Backspace: a dedicated grid cell (no longer tied to Cancel -- see
//    T9InputState.h's top comment for why), at the same coordinate in
//    every keyboard mode.
// ---------------------------------------------------------------------
TEST(T9Keyboard, BackspaceCellDeletesLastCharacter) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);        // "Q"
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_ENTER);   // "Qw"
  EXPECT_STREQ(s.text(), "Qw");

  for (int i = 0; i < 7; i++) s.handleKey(KEY_RIGHT);   // (0,1) -> (0,8)
  ASSERT_TRUE(s.cellIsBackspace(0, 8));
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "Q");
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "");
  s.handleKey(KEY_ENTER);   // empty buffer -- must not underflow
  EXPECT_STREQ(s.text(), "");
}

TEST(T9Keyboard, BackspaceAndSpaceAreAtTheSameCoordinateInEveryMode) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));

  auto switchMode = [&](char dir) {
    s.handleKey(KEY_ENTER_LONG);
    s.handleKey(dir);
    s.handleKey(KEY_ENTER);
  };

  EXPECT_TRUE(s.cellIsBackspace(0, 8));    // LOWER (default)
  EXPECT_EQ(s.cellChar(3, 3), ' ');

  switchMode(KEY_UP);                      // UPPER
  EXPECT_TRUE(s.cellIsBackspace(0, 8));
  EXPECT_EQ(s.cellChar(3, 3), ' ');

  switchMode(KEY_RIGHT);                   // DIGITS
  EXPECT_TRUE(s.cellIsBackspace(0, 8));
  EXPECT_EQ(s.cellChar(3, 3), ' ');

  switchMode(KEY_LEFT);                    // PUNCT
  EXPECT_TRUE(s.cellIsBackspace(0, 8));
  EXPECT_EQ(s.cellChar(3, 3), ' ');
}

// ---------------------------------------------------------------------
// 5. Mode switching via long-press (on a cell with no diacritic entry)
// ---------------------------------------------------------------------
TEST(T9Keyboard, LongPressOnPlainLetterOpensModeMenu) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  // (0,0) = 'Q', which has no Polish variant -- long-press must open the
  // mode menu, not the diacritic selector.
  s.handleKey(KEY_ENTER_LONG);
  EXPECT_EQ(s.phase(), T9Phase::MODE_SELECT);
  EXPECT_STREQ(s.text(), "");   // long-press never also inserts
}

TEST(T9Keyboard, ModeMenuSwitchesToUppercaseThenDigitsThenPunct) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_UP);      // Up = ABC, same mapping as the hierarchical editor
  s.handleKey(KEY_ENTER);
  EXPECT_EQ(s.mode(), KbMode::UPPER);
  EXPECT_EQ(s.phase(), T9Phase::NAVIGATING);

  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_RIGHT);   // Right = 123
  s.handleKey(KEY_ENTER);
  EXPECT_EQ(s.mode(), KbMode::DIGITS);
  EXPECT_EQ(s.cellChar(0, 0), '1');

  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_LEFT);    // Left = ?!
  s.handleKey(KEY_ENTER);
  EXPECT_EQ(s.mode(), KbMode::PUNCT);
  EXPECT_EQ(s.cellChar(0, 0), '.');
}

TEST(T9Keyboard, ModeMenuCancelLeavesModeUnchanged) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  ASSERT_EQ(s.phase(), T9Phase::MODE_SELECT);
  s.handleKey(KEY_CANCEL);
  EXPECT_EQ(s.phase(), T9Phase::NAVIGATING);
  EXPECT_EQ(s.mode(), KbMode::LOWER);   // unchanged
}

// ---------------------------------------------------------------------
// 6. Diacritic cycling: direction convention (Up/Left=prev, Down/Right=next)
// ---------------------------------------------------------------------
TEST(T9Keyboard, CellHasAccentMarksExactlyThePolishVariantLetters) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  // 'Q' at (0,0) -- no Polish variant.
  EXPECT_FALSE(s.cellHasAccent(0, 0));
  // 'A' at (1,2) -- has one.
  EXPECT_TRUE(s.cellHasAccent(1, 2));
  // Backspace at (0,8) and an unused cell (3,0) -- neither should ever be marked.
  EXPECT_FALSE(s.cellHasAccent(0, 8));
  EXPECT_FALSE(s.cellHasAccent(3, 0));
}

// Single-variant letters (A/C/E/L/N/O/S) must insert their accent
// IMMEDIATELY on long-press, with no picker step -- exactly matching
// TextInputState's own CHAR_SELECTED long-press shortcut for the same
// case (see its "de->variant_count == 1" branch). Making these go through
// a cycle-then-OK detour instead would be a real behavioral mismatch from
// the hierarchical editor, not just a cosmetic one -- this was caught by
// on-hardware testing (long-press appeared to silently insert the plain
// letter, because nothing told the user a picker had opened and was
// waiting on a direction key first).
TEST(T9Keyboard, LongPressOnSingleVariantLetterInsertsAccentImmediately) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);          // "Q", mode back to LOWER, auto-cap consumed
  s.handleKey(KEY_DOWN);      // row 1
  s.handleKey(KEY_RIGHT);     // (1,1) = 'P'
  s.handleKey(KEY_RIGHT);     // (1,2) = 'A' -- exactly one Polish variant
  ASSERT_EQ(s.cellChar(1, 2), 'a');
  s.handleKey(KEY_ENTER_LONG);
  EXPECT_EQ(s.phase(), T9Phase::NAVIGATING);   // no picker opened
  EXPECT_STREQ(s.text(), "Q\x80");             // a-ogonek inserted right away
}

// Multi-variant letters (only Z, today) still need an actual pick, so
// that's the one case a cycling picker is warranted for.
TEST(T9Keyboard, DiacriticCyclingWrapsBothWays) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN);    // row 2: J K L Z X C V B
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT);   // (2,3) = 'Z'
  ASSERT_EQ(s.cellChar(2, 3), 'z');
  s.handleKey(KEY_ENTER_LONG);
  ASSERT_EQ(s.phase(), T9Phase::DIACRITIC_SELECT);
  EXPECT_EQ(s.diacriticHighlighted(), 'z');        // idx 0: base

  s.handleKey(KEY_DOWN);                           // idx 1: z-acute
  EXPECT_EQ(s.diacriticHighlighted(), '\x8C');
  s.handleKey(KEY_DOWN);                           // idx 2: z-dot
  EXPECT_EQ(s.diacriticHighlighted(), '\x8E');
  s.handleKey(KEY_DOWN);                           // wraps back to idx 0
  EXPECT_EQ(s.diacriticHighlighted(), 'z');
  s.handleKey(KEY_UP);                             // Up also wraps, the other direction
  EXPECT_EQ(s.diacriticHighlighted(), '\x8E');
}

TEST(T9Keyboard, DiacriticSelectorOffersZAcuteAndZDot) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN);    // row 2: J K L Z X C V B
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT);   // (2,3) = 'Z'
  ASSERT_EQ(s.cellChar(2, 3), 'z');
  s.handleKey(KEY_ENTER_LONG);
  ASSERT_EQ(s.phase(), T9Phase::DIACRITIC_SELECT);
  EXPECT_EQ(s.diacriticHighlighted(), 'z');
  s.handleKey(KEY_DOWN);
  EXPECT_EQ(s.diacriticHighlighted(), '\x8C');   // z-acute
  s.handleKey(KEY_DOWN);
  EXPECT_EQ(s.diacriticHighlighted(), '\x8E');   // z-dot
  s.handleKey(KEY_ENTER);   // confirm z-dot
  EXPECT_STREQ(s.text(), "Q\x8E");
}

TEST(T9Keyboard, CancellingDiacriticSelectionInsertsNothingAndKeepsCursor) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_DOWN); s.handleKey(KEY_DOWN);    // row 2
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT); s.handleKey(KEY_RIGHT);   // 'Z' at (2,3)
  s.handleKey(KEY_ENTER_LONG);
  ASSERT_EQ(s.phase(), T9Phase::DIACRITIC_SELECT);
  s.handleKey(KEY_CANCEL);
  EXPECT_EQ(s.phase(), T9Phase::NAVIGATING);
  EXPECT_STREQ(s.text(), "Q");        // nothing inserted
  EXPECT_EQ(s.gridRow(), 2);          // cursor is exactly where it was
  EXPECT_EQ(s.gridCol(), 3);
}

// ---------------------------------------------------------------------
// 7. Finish-confirm (double-click OK), only armed at NAVIGATING
// ---------------------------------------------------------------------
TEST(T9Keyboard, DoubleOkAtNavigatingOpensConfirmScreenWithoutChangingText) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);   // "Q"
  auto r = s.handleKey(KEY_ENTER_DOUBLE);
  EXPECT_EQ(r, T9InputState::Result::NONE);
  EXPECT_EQ(s.phase(), T9Phase::FINISH_CONFIRM);
  EXPECT_STREQ(s.text(), "Q");
}

// Cancel/Back at NAVIGATING has no level above it to pop to, so it opens
// the exact same save-or-discard prompt double-OK does, rather than
// deleting text -- see T9InputState.h's top comment.
TEST(T9Keyboard, CancelAtNavigatingOpensConfirmScreenLikeDoubleOk) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);   // "Q"
  auto r = s.handleKey(KEY_CANCEL);
  EXPECT_EQ(r, T9InputState::Result::NONE);
  EXPECT_EQ(s.phase(), T9Phase::FINISH_CONFIRM);
  EXPECT_STREQ(s.text(), "Q");   // Back never deletes text directly anymore
}

TEST(T9Keyboard, DoubleOkInsideModeMenuIsNoOp) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);   // MODE_SELECT
  ASSERT_EQ(s.phase(), T9Phase::MODE_SELECT);
  auto r = s.handleKey(KEY_ENTER_DOUBLE);
  EXPECT_EQ(r, T9InputState::Result::NONE);
  EXPECT_EQ(s.phase(), T9Phase::MODE_SELECT);   // unchanged, not overridden by FINISH_CONFIRM
}

TEST(T9Keyboard, ConfirmScreenCancelChoiceReturnsCancelled) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_ENTER_DOUBLE);
  s.handleKey(KEY_DOWN);          // highlight Cancel
  auto r = s.handleKey(KEY_ENTER);
  EXPECT_EQ(r, T9InputState::Result::CANCELLED);
}

TEST(T9Keyboard, ConfirmScreenSaveChoiceReturnsFinished) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_ENTER_DOUBLE);
  s.handleKey(KEY_UP);            // highlight Save/Send
  auto r = s.handleKey(KEY_ENTER);
  EXPECT_EQ(r, T9InputState::Result::FINISHED);
  EXPECT_STREQ(s.text(), "Q");
}

TEST(T9Keyboard, ConfirmScreenShortBackResumesEditingExactly) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_DOWN); s.handleKey(KEY_RIGHT);   // move cursor somewhere specific
  s.handleKey(KEY_ENTER_DOUBLE);
  ASSERT_EQ(s.phase(), T9Phase::FINISH_CONFIRM);
  s.handleKey(KEY_CANCEL);
  EXPECT_EQ(s.phase(), T9Phase::NAVIGATING);
  EXPECT_EQ(s.gridRow(), 1);   // cursor position untouched
  EXPECT_EQ(s.gridCol(), 1);
  EXPECT_STREQ(s.text(), "Q");
}

// ---------------------------------------------------------------------
// 8. Maximum text length handling
// ---------------------------------------------------------------------
TEST(T9Keyboard, MaxLengthRejectsFurtherInsertsAndFlags) {
  char buf[4];   // room for 3 chars + NUL
  auto s = freshEditor(buf, sizeof(buf), 3);
  s.handleKey(KEY_ENTER);   // 'Q'
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_ENTER);   // 'w'
  s.handleKey(KEY_RIGHT); s.handleKey(KEY_ENTER);   // 'e'
  EXPECT_STREQ(s.text(), "Qwe");
  EXPECT_FALSE(s.consumeTextFullFlag());   // nothing failed yet

  s.handleKey(KEY_RIGHT);
  s.handleKey(KEY_ENTER);   // buffer is full -- should fail safely
  EXPECT_STREQ(s.text(), "Qwe");   // unchanged
  EXPECT_TRUE(s.consumeTextFullFlag());
  EXPECT_FALSE(s.consumeTextFullFlag());   // flag clears after reading
}
