#include <gtest/gtest.h>
#include <cstring>
#include "Widgets.h"
#include "FakeDisplay.h"

// ---------------------------------------------------------------------------
// TextFieldWidget: the character-picker used by RenameNodeScreen.
// ---------------------------------------------------------------------------

TEST(TextFieldWidget, IgnoresKeysBeforeEditingExceptEnter) {
  char buf[8] = "ab";
  TextFieldWidget f("Name", buf, sizeof(buf));

  EXPECT_FALSE(f.handleInput(KEY_UP));
  EXPECT_FALSE(f.handleInput(KEY_LEFT));
  EXPECT_TRUE(f.handleInput(KEY_ENTER));  // this one arms edit mode
}

TEST(TextFieldWidget, EnterPadsToFullFieldWidth) {
  char buf[8] = "ab";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  EXPECT_STREQ("ab     ", buf);  // padded to bufSize-1 so every cursor cell has a char
}

TEST(TextFieldWidget, CancelRestoresExactPreEditSnapshot) {
  char buf[8] = "ab";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  f.handleInput(KEY_UP);      // mutate buf[0]
  f.handleInput(KEY_CANCEL);
  EXPECT_STREQ("ab", buf);
}

TEST(TextFieldWidget, EnterCommitsAndTrimsPadding) {
  char buf[8] = "ab";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  f.handleInput(KEY_ENTER);  // commit immediately, no edits
  EXPECT_STREQ("ab", buf);
}

TEST(TextFieldWidget, UpCyclesOutOfCharsetValueToCharsetStartPlusOne) {
  // 'a' (lowercase) isn't in the uppercase-only charset, so cycling from it
  // is treated as "not found" -> resets to charset[0]=' ', then +1 = 'A'.
  char buf[8] = "ab";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  f.handleInput(KEY_UP);
  EXPECT_EQ('A', buf[0]);
}

TEST(TextFieldWidget, RightStopsOneCellPastLastRealCharacter) {
  // Regression: RIGHT used to be able to walk the cursor through the entire
  // padded buffer (dozens of blank cells past the real name). It should stop
  // right after the last non-space character.
  char buf[10] = "AB";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  for (int i = 0; i < 10; i++) f.handleInput(KEY_RIGHT);  // spam far past 'B'
  f.handleInput(KEY_UP);  // mutate whatever cell the cursor landed on

  int changed = -1;
  for (int i = 0; i < 9; i++) {
    if (buf[i] != ' ' && i >= 2) changed = i;
  }
  EXPECT_EQ(2, changed) << "cursor should stop exactly one past 'B' (index 1 -> index 2)";
  EXPECT_EQ(' ', buf[3]) << "cursor should never reach further padding";
}

TEST(TextFieldWidget, RightLimitGrowsAsContentGrows) {
  char buf[10] = "AB";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  for (int i = 0; i < 10; i++) f.handleInput(KEY_RIGHT);  // stop at index 2
  f.handleInput(KEY_UP);                                  // type at index 2
  f.handleInput(KEY_RIGHT);                                // should now reach index 3
  f.handleInput(KEY_UP);
  EXPECT_NE(' ', buf[3]);
}

TEST(TextFieldWidget, ViewModeEllipsizesLongValueInsteadOfOverflowing) {
  char buf[64] = "This is a much longer node name than fits";
  TextFieldWidget f("Name", buf, sizeof(buf));

  FakeDisplay d;
  d.startFrame();
  f.render(d, 6, 14, 116, false);

  ASSERT_NE(d.drawn.find("Name"), std::string::npos);
  // must not have silently truncated by drawing the whole string off-screen --
  // total drawn width should fit inside the given row width
  EXPECT_LE((int)d.drawn.size() * FakeDisplay::CHAR_W, 116 + FakeDisplay::CHAR_W);
}

TEST(TextFieldWidget, CursorHighlightUsesAdvanceWidthNotInkWidth) {
  // Regression: on a real custom GFXfont (PolishFont5x7), getTextWidth()
  // measures ink width (5px), narrower than the actual per-character cursor
  // advance (6px) used when characters are drawn. Using ink width directly
  // for char_w computed visible_chars = 116/5 = 23 instead of the correct
  // 116/6 = 19 -- on real hardware this made the cursor highlight drift and
  // visually overlap a neighboring character as the cursor moved right.
  // TightBBoxFakeDisplay reproduces that exact ink-vs-advance discrepancy.
  //
  // A buffer long enough that the visible window (not the buffer length)
  // is the limiting factor makes 19 vs 23 an observable difference: the
  // main window-draw loop prints one char per iteration, plus one more for
  // the inverted cursor overlay, so drawn length == visible_chars + 1.
  char buf[40] = "This is a much longer node name field";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);  // cursor starts at 0, well inside either window size

  TightBBoxFakeDisplay d;
  d.startFrame();
  f.render(d, 6, 14, 116, true);

  EXPECT_EQ(20, (int)d.drawn.size())
      << "expected 19 visible chars (116/6, correct advance width) + 1 cursor "
         "overlay char = 20; got a different count, which means char_w is "
         "being computed from ink width again";
}

TEST(TextFieldWidget, EditModeScrollsToKeepCursorVisible) {
  char buf[64] = "This is a much longer node name than fits";
  TextFieldWidget f("Name", buf, sizeof(buf));
  f.handleInput(KEY_ENTER);
  for (int i = 0; i < 25; i++) f.handleInput(KEY_RIGHT);

  FakeDisplay d;
  d.startFrame();
  f.render(d, 6, 14, 116, true);

  EXPECT_NE(d.drawn.substr(0, 4), "This") << "window should have scrolled away from the buffer start";

  for (int i = 0; i < 40; i++) f.handleInput(KEY_LEFT);  // walk cursor back to 0
  d.startFrame();
  f.render(d, 6, 14, 116, true);
  EXPECT_EQ(d.drawn.substr(0, 4), "This") << "window should scroll back to the start when cursor returns there";
}

// ---------------------------------------------------------------------------
// ActionWidget: Save/Cancel-style buttons on a form.
// ---------------------------------------------------------------------------

TEST(ActionWidget, FiresCallbackOnlyOnEnter) {
  int calls = 0;
  ActionWidget save("Save", [](void* ctx) { (*(int*)ctx)++; }, &calls);

  save.handleInput(KEY_UP);
  save.handleInput(KEY_DOWN);
  EXPECT_EQ(0, calls);

  save.handleInput(KEY_ENTER);
  EXPECT_EQ(1, calls);
}

// ---------------------------------------------------------------------------
// FormScreen: regression coverage for the zero-focusable-widgets crash.
// ContactDetailScreen (three LabelWidget rows, nothing focusable) hit this
// exact shape on real hardware before the fix -- see meshcore-widget-init-
// order-bug in project memory for the full story.
// ---------------------------------------------------------------------------

TEST(FormScreen, AllNonFocusableWidgetsDoesNotCrash) {
  NavStack nav;
  LabelWidget l1("Type: chat"), l2("Path: flood"), l3("Last advert: 5m ago");
  Widget* widgets[] = { &l1, &l2, &l3 };
  FormScreen form(&nav, "Contact", widgets, 3);

  UIScreen* current = nullptr;
  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &form);

  // every key that a real device could deliver here, in the same order a
  // user pressing buttons would generate them. The critical assertion is
  // implicit: none of these crash. UP/DOWN legitimately return true (they
  // attempt a focus move, which is a safe no-op with nothing focusable);
  // ENTER has nothing to activate so falls through to false; CANCEL pops
  // the (empty) nav stack, false at root.
  EXPECT_TRUE(form.handleInput(KEY_UP));
  EXPECT_TRUE(form.handleInput(KEY_DOWN));
  EXPECT_FALSE(form.handleInput(KEY_ENTER));
  EXPECT_FALSE(form.handleInput(KEY_CANCEL));
}

TEST(FormScreen, FocusSkipsNonFocusableLabelRows) {
  NavStack nav;
  bool v1 = false, v2 = true;
  LabelWidget header("-- settings --");
  ToggleWidget t1("A", &v1);
  ToggleWidget t2("B", &v2);
  Widget* widgets[] = { &header, &t1, &t2 };
  FormScreen form(&nav, "Test", widgets, 3);

  UIScreen* current = nullptr;
  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &form);

  form.handleInput(KEY_ENTER);  // should hit t1, not the label
  EXPECT_TRUE(v1);

  form.handleInput(KEY_DOWN);   // move to t2
  form.handleInput(KEY_ENTER);
  EXPECT_FALSE(v2);
}

// ---------------------------------------------------------------------------
// TextFieldWidget charset modes: FULL (default, incl. Polish glyphs) vs.
// ASCII_ONLY (for fields whose bytes get treated as real UTF-8/ASCII
// elsewhere, e.g. a hashtag channel name that gets sha256()'d).
// ---------------------------------------------------------------------------

TEST(TextFieldWidgetCharset, AsciiOnlyCharsetContainsNoByteAbove0x7F) {
  char buf[8] = "";
  TextFieldWidget f("Tag", buf, sizeof(buf), Charset::ASCII_ONLY);
  f.handleInput(KEY_ENTER);
  // Cycle through the entire ASCII_ONLY charset via UP and confirm every
  // value ever written into the buffer stays within plain ASCII.
  const char* set = TextFieldWidget::asciiOnlyCharset();
  for (size_t i = 0; i < strlen(set); i++) {
    f.handleInput(KEY_UP);
    EXPECT_LT((unsigned char)buf[0], 0x80) << "index " << i << " produced byte 0x"
                                            << std::hex << (int)(unsigned char)buf[0];
  }
}

TEST(TextFieldWidgetCharset, DefaultModeStillUsesFullCharsetWithPolishGlyphs) {
  // Regression: the default constructor argument must keep RenameNodeScreen's
  // existing behavior (Polish glyphs reachable) unchanged.
  char buf[8] = "";
  TextFieldWidget f("Name", buf, sizeof(buf));  // no charset arg -> Charset::FULL
  f.handleInput(KEY_ENTER);
  bool sawHighByte = false;
  const char* set = TextFieldWidget::fullCharset();
  for (size_t i = 0; i < strlen(set); i++) {
    f.handleInput(KEY_UP);
    if ((unsigned char)buf[0] >= 0x80) sawHighByte = true;
  }
  EXPECT_TRUE(sawHighByte) << "FULL charset should still reach a Polish glyph byte";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
