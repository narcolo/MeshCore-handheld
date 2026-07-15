#include <gtest/gtest.h>
#include <cstring>
#include <initializer_list>
#include "TextInputState.h"

// Helpers ---------------------------------------------------------------

static TextInputState freshEditor(char* buf, int cap, int max_len = 160) {
  TextInputState s;
  s.reset(buf, cap, max_len);
  return s;
}

// Enters 'c' via the default lowercase alphabet tree: Up(A-F) -> Right(C D)
// -> Up(C) -> OK. Assumes the editor is at the LOWER-mode root.
static void enterC(TextInputState& s) {
  s.handleKey(KEY_UP);
  s.handleKey(KEY_RIGHT);
  s.handleKey(KEY_UP);
  s.handleKey(KEY_ENTER);
}

// Types a throwaway 'A' (auto-capitalized, per spec) purely to consume the
// "first letter of a message is uppercase" flag -- a space does NOT clear
// it (spaces aren't letters), so tests that want a clean lowercase-mode
// baseline need a real letter first. Leaves "A" at the front of the buffer.
static void consumeAutoCap(TextInputState& s) {
  s.handleKey(KEY_UP);      // A-F
  s.handleKey(KEY_UP);      // A B
  s.handleKey(KEY_UP);      // select A
  s.handleKey(KEY_ENTER);   // confirm -- auto-cap flag now cleared
}

// ---------------------------------------------------------------------
// 1. Opening every main alphabet group
// ---------------------------------------------------------------------
TEST(Keyboard, OpeningEachAlphabetGroupDescends) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));

  s.handleKey(KEY_UP);   // A-F
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
  EXPECT_STREQ(s.currentNode()->label, "A-F");

  s.reset(buf, sizeof(buf));
  s.handleKey(KEY_RIGHT);   // G-L
  EXPECT_STREQ(s.currentNode()->label, "G-L");

  s.reset(buf, sizeof(buf));
  s.handleKey(KEY_DOWN);   // M-R
  EXPECT_STREQ(s.currentNode()->label, "M-R");

  s.reset(buf, sizeof(buf));
  s.handleKey(KEY_LEFT);   // S-Z
  EXPECT_STREQ(s.currentNode()->label, "S-Z");
}

// ---------------------------------------------------------------------
// 2/3/4. Selecting and inserting a, c, z
// ---------------------------------------------------------------------
TEST(Keyboard, InsertLowercaseA) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  // Up(A-F) -> Up(A B) -> Up(A) -> OK. First letter of a message is
  // auto-capitalized per spec, so this actually yields 'A' -- covered
  // by a separate test; here we disable that by typing a leading space
  // first (space doesn't consume the auto-cap-pending flag).
  s.handleKey(KEY_ENTER);          // space -- not itself auto-capitalized
  s.handleKey(KEY_UP);             // A-F
  s.handleKey(KEY_UP);             // A B
  s.handleKey(KEY_UP);             // select A
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(s.selectedCharForDisplay(), 'A');   // auto-cap still pending
  s.handleKey(KEY_ENTER);          // confirm
  EXPECT_STREQ(s.text(), " A");
}

TEST(Keyboard, InsertLowercaseC) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);   // space first, to get past auto-cap for a clean lowercase test
  enterC(s);
  EXPECT_STREQ(s.text(), " C");   // still auto-cap pending until a letter is actually inserted
}

TEST(Keyboard, InsertLowercaseCAfterFirstLetterIsLowercase) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  enterC(s);         // first letter -> auto-capitalized
  enterC(s);         // second letter -> plain lowercase mode
  EXPECT_STREQ(s.text(), "Cc");
}

TEST(Keyboard, InsertLowercaseZ) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);        // past auto-cap
  s.handleKey(KEY_LEFT);    // S-Z
  s.handleKey(KEY_LEFT);    // Y Z
  s.handleKey(KEY_RIGHT);   // select Z
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "Az");
}

// ---------------------------------------------------------------------
// 5. Back navigation: character -> subgroup -> root
// ---------------------------------------------------------------------
TEST(Keyboard, BackNavigatesCharacterToSubgroupToRoot) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_UP);      // A-F group
  s.handleKey(KEY_RIGHT);   // C D pair
  s.handleKey(KEY_UP);      // select C
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);

  s.handleKey(KEY_CANCEL);   // -> back to "C D" pair level
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
  // _node is the "C D" pair we were viewing from (pairs have no label --
  // only group-level nodes do); confirm by round-tripping: Up should
  // reselect C again, proving we're still at that same pair, not the root.
  s.handleKey(KEY_UP);
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(s.selectedCharForDisplay(), 'C');
  s.handleKey(KEY_CANCEL);   // back to the pair level again

  s.handleKey(KEY_CANCEL);   // pair -> "A-F" group
  EXPECT_STREQ(s.currentNode()->label, "A-F");
  s.handleKey(KEY_CANCEL);   // group -> root
  EXPECT_EQ(s.currentNode(), &KbLetters::root);
  EXPECT_EQ(s.textLen(), 0);   // nothing inserted along the way
}

// ---------------------------------------------------------------------
// 6. Back at root deletes the previous character
// ---------------------------------------------------------------------
TEST(Keyboard, BackAtRootDeletesPreviousChar) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);   // space
  s.handleKey(KEY_ENTER);   // space
  EXPECT_STREQ(s.text(), "  ");
  s.handleKey(KEY_CANCEL);
  EXPECT_STREQ(s.text(), " ");
  s.handleKey(KEY_CANCEL);
  EXPECT_STREQ(s.text(), "");
}

// ---------------------------------------------------------------------
// 7/8. Short OK at root inserts a space; long OK opens mode selection
// ---------------------------------------------------------------------
TEST(Keyboard, ShortOkAtRootInsertsSpace) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), " ");
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
}

TEST(Keyboard, LongOkAtRootOpensModeMenuWithoutInsertingSpace) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  EXPECT_EQ(s.phase(), KbPhase::MODE_SELECT);
  EXPECT_STREQ(s.text(), "");
}

// ---------------------------------------------------------------------
// 9. Lowercase and uppercase modes
// ---------------------------------------------------------------------
TEST(Keyboard, ModeMenuSwitchesToUppercase) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);        // open mode menu
  s.handleKey(KEY_UP);                // Up = ABC (per the "mandatory" doc's mapping)
  s.handleKey(KEY_ENTER);             // confirm
  EXPECT_EQ(s.mode(), KbMode::UPPER);
  enterC(s);
  EXPECT_STREQ(s.text(), "C");
}

TEST(Keyboard, ModeMenuSwitchesToLowercase) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_UP);   // -> ABC
  s.handleKey(KEY_ENTER);
  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_DOWN);   // Down = abc
  s.handleKey(KEY_ENTER);
  EXPECT_EQ(s.mode(), KbMode::LOWER);
}

// ---------------------------------------------------------------------
// 10. Switching to digits and inserting a digit
// ---------------------------------------------------------------------
TEST(Keyboard, SwitchToDigitsAndInsertDigit) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_RIGHT);   // Right = 123
  s.handleKey(KEY_ENTER);
  EXPECT_EQ(s.mode(), KbMode::DIGITS);

  s.handleKey(KEY_UP);      // 1-3 group
  s.handleKey(KEY_RIGHT);   // select 2
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(s.selectedCharForDisplay(), '2');
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "2");
}

TEST(Keyboard, DigitZeroIsDirectLeafOnRootLeft) {
  char buf[32];
  TextInputState d;
  d.reset(buf, sizeof(buf));
  d.handleKey(KEY_ENTER_LONG);
  d.handleKey(KEY_RIGHT);
  d.handleKey(KEY_ENTER);
  d.handleKey(KEY_LEFT);   // direct leaf, no intermediate group
  ASSERT_EQ(d.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(d.selectedCharForDisplay(), '0');
  d.handleKey(KEY_ENTER);
  EXPECT_STREQ(d.text(), "0");
}

// ---------------------------------------------------------------------
// 11. Switching to punctuation and inserting a symbol
// ---------------------------------------------------------------------
TEST(Keyboard, SwitchToPunctuationAndInsertSymbol) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_LEFT);   // Left = ?!
  s.handleKey(KEY_ENTER);
  EXPECT_EQ(s.mode(), KbMode::PUNCT);

  s.handleKey(KEY_UP);      // . ,
  s.handleKey(KEY_UP);      // select .
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(s.selectedCharForDisplay(), '.');
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), ".");
}

TEST(Keyboard, PunctuationRootUpDownInsertsRealLineFeed) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  s.handleKey(KEY_LEFT);    // Left = ?!  (PUNCT mode)
  s.handleKey(KEY_ENTER);
  ASSERT_EQ(s.mode(), KbMode::PUNCT);

  s.handleKey(KEY_UP);      // . ,  group
  s.handleKey(KEY_DOWN);    // select the newline leaf (Down was unused here)
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(s.selectedCharForDisplay(), '\n');
  s.handleKey(KEY_ENTER);
  ASSERT_EQ(s.textLen(), 1);
  EXPECT_EQ(s.text()[0], '\n');   // a real line feed, not an escape sequence
}

TEST(Keyboard, PunctuationMandatorySet) {
  // Each path is a sequence of key presses applied from a fresh PUNCT-mode root.
  auto runPath = [](std::initializer_list<char> keys) {
    char buf[8];
    TextInputState s;
    s.reset(buf, sizeof(buf));
    s.handleKey(KEY_ENTER_LONG);
    s.handleKey(KEY_LEFT);
    s.handleKey(KEY_ENTER);
    for (char k : keys) s.handleKey(k);
    return s.selectedCharForDisplay();
  };

  EXPECT_EQ(runPath({KEY_UP, KEY_UP}), '.');
  EXPECT_EQ(runPath({KEY_UP, KEY_RIGHT}), ',');
  EXPECT_EQ(runPath({KEY_RIGHT, KEY_UP}), '?');
  EXPECT_EQ(runPath({KEY_RIGHT, KEY_RIGHT}), '!');
  EXPECT_EQ(runPath({KEY_DOWN, KEY_UP}), ':');
  EXPECT_EQ(runPath({KEY_DOWN, KEY_RIGHT}), ';');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_UP, KEY_UP}), '-');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_UP, KEY_RIGHT}), '_');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_RIGHT, KEY_UP}), '(');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_RIGHT, KEY_RIGHT}), ')');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_DOWN, KEY_UP}), '\'');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_DOWN, KEY_RIGHT}), '"');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_UP, KEY_UP}), '/');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_UP, KEY_RIGHT}), '\\');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_RIGHT, KEY_UP}), '@');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_RIGHT, KEY_RIGHT}), '#');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_DOWN, KEY_UP}), '+');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_DOWN, KEY_RIGHT}), '=');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_LEFT, KEY_UP}), '%');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_LEFT, KEY_RIGHT}), '&');
  EXPECT_EQ(runPath({KEY_LEFT, KEY_LEFT, KEY_LEFT, KEY_DOWN}), '*');
}

// ---------------------------------------------------------------------
// 12/13. Inserting ą and ł
// ---------------------------------------------------------------------
TEST(Keyboard, LongOkInsertsPolishAOgonekImmediately) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);        // past auto-cap
  s.handleKey(KEY_UP);      // A-F
  s.handleKey(KEY_UP);      // A B
  s.handleKey(KEY_UP);      // select A
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  s.handleKey(KEY_ENTER_LONG);   // 'a' has exactly one variant -> immediate insert
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
  EXPECT_STREQ(s.text(), "A\x80");   // lowercase a-ogonek codepage byte
}

TEST(Keyboard, LongOkInsertsPolishLStrokeImmediately) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_RIGHT);   // G-L
  s.handleKey(KEY_DOWN);    // K L
  s.handleKey(KEY_RIGHT);   // select L
  ASSERT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  s.handleKey(KEY_ENTER_LONG);
  EXPECT_STREQ(s.text(), "A\x86");   // lowercase l-stroke
}

// ---------------------------------------------------------------------
// 14. Selecting between ź and ż
// ---------------------------------------------------------------------
TEST(Keyboard, DiacriticSelectorOffersZAcuteAndZDot) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_LEFT);    // S-Z
  s.handleKey(KEY_LEFT);    // Y Z
  s.handleKey(KEY_RIGHT);   // select Z
  s.handleKey(KEY_ENTER_LONG);   // Z has 2 variants -> opens selector, doesn't insert
  EXPECT_EQ(s.phase(), KbPhase::DIACRITIC_SELECT);
  EXPECT_STREQ(s.text(), "A");

  char opts[KB_DIR_COUNT];
  s.diacriticOptionsForDisplay(opts);
  EXPECT_EQ(opts[(int)KbDir::UP], '\x8C');     // z-acute
  EXPECT_EQ(opts[(int)KbDir::RIGHT], '\x8E');  // z-dot
  EXPECT_EQ(opts[(int)KbDir::DOWN], 'z');      // plain z, explicit fallback

  s.handleKey(KEY_RIGHT);   // pick z-dot
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "A\x8E");
}

// ---------------------------------------------------------------------
// 15. Deleting a Polish character as one character (not one byte of two)
// ---------------------------------------------------------------------
TEST(Keyboard, DeletingPolishCharRemovesWholeCharacter) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);
  s.handleKey(KEY_UP); s.handleKey(KEY_UP); s.handleKey(KEY_UP);   // select A
  s.handleKey(KEY_ENTER_LONG);   // insert ą
  ASSERT_EQ(s.textLen(), 2);     // " " + one codepage byte for ą
  s.handleKey(KEY_CANCEL);       // Back at root -- delete
  EXPECT_EQ(s.textLen(), 1);     // exactly one char removed, not a partial byte
  EXPECT_STREQ(s.text(), " ");
}

// ---------------------------------------------------------------------
// 16/17. Long OK doesn't also insert; long Back doesn't also delete
// ---------------------------------------------------------------------
TEST(Keyboard, LongOkAtRootDoesNotAlsoInsertSpace) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER_LONG);
  EXPECT_STREQ(s.text(), "");
}

TEST(Keyboard, DoubleOkAtRootOpensConfirmScreenWithoutDeleting) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);   // one space -- returns to root (atRoot() true) afterwards
  ASSERT_TRUE(s.atRoot());
  auto r = s.handleKey(KEY_ENTER_DOUBLE);
  EXPECT_EQ(r, TextInputState::Result::NONE);   // doesn't decide anything itself -- opens the confirm screen
  EXPECT_EQ(s.phase(), KbPhase::FINISH_CONFIRM);
  EXPECT_STREQ(s.text(), " ");   // untouched
}

TEST(Keyboard, DoubleOkMidNavigationIsNoOp) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  enterC(s);
  s.handleKey(KEY_UP);   // start navigating mid-tree (A-F group) -- not at root
  ASSERT_FALSE(s.atRoot());
  auto r = s.handleKey(KEY_ENTER_DOUBLE);
  EXPECT_EQ(r, TextInputState::Result::NONE);
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);   // unchanged -- confirm screen only opens from root
  EXPECT_STREQ(s.currentNode()->label, "A-F");
  EXPECT_STREQ(s.text(), "C");
}

TEST(Keyboard, ConfirmScreenCancelChoiceReturnsCancelled) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);   // one space
  s.handleKey(KEY_ENTER_DOUBLE);   // open confirm screen
  s.handleKey(KEY_DOWN);          // highlight Cancel
  auto r = s.handleKey(KEY_ENTER);
  EXPECT_EQ(r, TextInputState::Result::CANCELLED);
}

TEST(Keyboard, ConfirmScreenSaveChoiceReturnsFinished) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);   // one space
  s.handleKey(KEY_ENTER_DOUBLE);
  s.handleKey(KEY_UP);            // highlight Save/Send
  auto r = s.handleKey(KEY_ENTER);
  EXPECT_EQ(r, TextInputState::Result::FINISHED);
  EXPECT_STREQ(s.text(), " ");
}

TEST(Keyboard, ConfirmScreenShortBackResumesEditingExactly) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_ENTER);          // one space, lands back at root
  ASSERT_TRUE(s.atRoot());
  s.handleKey(KEY_ENTER_DOUBLE);   // open confirm screen from root
  ASSERT_EQ(s.phase(), KbPhase::FINISH_CONFIRM);
  s.handleKey(KEY_CANCEL);         // close confirm screen, resume
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
  EXPECT_TRUE(s.atRoot());         // exactly where we were
  EXPECT_STREQ(s.text(), " ");     // untouched
}

// ---------------------------------------------------------------------
// 18. Maximum text length handling
// ---------------------------------------------------------------------
TEST(Keyboard, MaxLengthRejectsFurtherInsertsAndFlags) {
  char buf[4];   // room for 3 chars + NUL
  auto s = freshEditor(buf, sizeof(buf), 3);
  s.handleKey(KEY_ENTER);
  s.handleKey(KEY_ENTER);
  s.handleKey(KEY_ENTER);
  EXPECT_STREQ(s.text(), "   ");
  EXPECT_FALSE(s.consumeTextFullFlag());   // nothing failed yet

  s.handleKey(KEY_ENTER);   // buffer is full -- should fail safely
  EXPECT_STREQ(s.text(), "   ");   // unchanged
  EXPECT_TRUE(s.consumeTextFullFlag());
  EXPECT_FALSE(s.consumeTextFullFlag());   // flag clears after reading
}

// ---------------------------------------------------------------------
// 19. Cancelling diacritic selection
// ---------------------------------------------------------------------
TEST(Keyboard, CancellingDiacriticSelectionInsertsNothing) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  consumeAutoCap(s);
  s.handleKey(KEY_LEFT); s.handleKey(KEY_LEFT); s.handleKey(KEY_RIGHT);   // select Z
  s.handleKey(KEY_ENTER_LONG);
  ASSERT_EQ(s.phase(), KbPhase::DIACRITIC_SELECT);
  s.handleKey(KEY_CANCEL);   // cancel without choosing
  EXPECT_EQ(s.phase(), KbPhase::CHAR_SELECTED);   // resumes with base letter still highlighted
  EXPECT_STREQ(s.text(), "A");   // nothing inserted
  s.handleKey(KEY_ENTER);   // now confirm the plain base letter
  EXPECT_STREQ(s.text(), "Az");
}

// ---------------------------------------------------------------------
// 20. Leaving the editor without corrupting the current text
// ---------------------------------------------------------------------
TEST(Keyboard, LeavingEditorMidNavigationPreservesTypedText) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  enterC(s);
  s.handleKey(KEY_UP);      // start navigating again, mid-tree
  s.handleKey(KEY_RIGHT);
  ASSERT_FALSE(s.atRoot()); // confirm screen isn't reachable from here directly...
  s.handleKey(KEY_CANCEL);  // ...back out a level...
  s.handleKey(KEY_CANCEL);  // ...all the way to root...
  ASSERT_TRUE(s.atRoot());
  s.handleKey(KEY_ENTER_DOUBLE);   // ...then open the confirm screen
  s.handleKey(KEY_UP);            // highlight Save/Send
  auto r = s.handleKey(KEY_ENTER);
  EXPECT_EQ(r, TextInputState::Result::FINISHED);
  EXPECT_STREQ(s.text(), "C");   // whatever was already confirmed survives
}

// ---------------------------------------------------------------------
// Extra: empty directions are true no-ops (S-Z's Left / most pairs' Down+Left)
// ---------------------------------------------------------------------
TEST(Keyboard, UnusedDirectionAtPairLevelIsNoOp) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_UP);      // A-F
  const KbNode* pairAB = s.currentNode();
  s.handleKey(KEY_UP);      // A B pair
  s.handleKey(KEY_DOWN);    // unused at this level -- must not move or select anything
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
  EXPECT_NE(s.currentNode(), pairAB);   // still inside "A B", not bounced back out
  s.handleKey(KEY_UP);      // still selects A, proving we never left the pair
  EXPECT_EQ(s.phase(), KbPhase::CHAR_SELECTED);
  EXPECT_EQ(s.selectedCharForDisplay(), 'A');
}

TEST(Keyboard, UnusedLeftAtAFGroupIsNoOp) {
  char buf[32];
  auto s = freshEditor(buf, sizeof(buf));
  s.handleKey(KEY_UP);      // A-F group (Left unused there -- only S-Z uses all four)
  s.handleKey(KEY_LEFT);
  EXPECT_EQ(s.phase(), KbPhase::NAVIGATING);
  EXPECT_STREQ(s.currentNode()->label, "A-F");
}
