#include <gtest/gtest.h>
#include "Nav.h"
#include "Widgets.h"

// ---------------------------------------------------------------------------
// NavStack: bounded push/pop screen stack.
// ---------------------------------------------------------------------------

TEST(NavStack, BeginSetsRootAtDepthOne) {
  NavStack nav;
  UIScreen* current = nullptr;
  LabelWidget label("root");
  Widget* widgets[] = { &label };
  FormScreen root(&nav, "Root", widgets, 1);

  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &root);

  EXPECT_EQ(1, nav.depth());
  EXPECT_EQ(&root, current);
}

TEST(NavStack, PushAndPopRoundTrip) {
  NavStack nav;
  UIScreen* current = nullptr;
  LabelWidget l1("a"), l2("b");
  Widget* w1[] = { &l1 };
  Widget* w2[] = { &l2 };
  FormScreen root(&nav, "Root", w1, 1);
  FormScreen child(&nav, "Child", w2, 1);

  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &root);
  nav.push(&child);
  EXPECT_EQ(2, nav.depth());
  EXPECT_EQ(&child, current);

  EXPECT_TRUE(nav.pop());
  EXPECT_EQ(1, nav.depth());
  EXPECT_EQ(&root, current);

  EXPECT_FALSE(nav.pop()) << "popping at root should be a no-op, not underflow";
  EXPECT_EQ(1, nav.depth());
}

TEST(NavStack, ResetToRootCollapsesTheWholeStack) {
  NavStack nav;
  UIScreen* current = nullptr;
  LabelWidget l1("a"), l2("b"), l3("c");
  Widget* w1[] = { &l1 };
  Widget* w2[] = { &l2 };
  Widget* w3[] = { &l3 };
  FormScreen root(&nav, "Root", w1, 1);
  FormScreen mid(&nav, "Mid", w2, 1);
  FormScreen leaf(&nav, "Leaf", w3, 1);

  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &root);
  nav.push(&mid);
  nav.push(&leaf);
  ASSERT_EQ(3, nav.depth());

  nav.resetToRoot();
  EXPECT_EQ(1, nav.depth());
  EXPECT_EQ(&root, current);
}

// ---------------------------------------------------------------------------
// ListMenuScreen: data-driven menu, the generalized replacement for the old
// hardcoded MenuScreen switch-statement.
// ---------------------------------------------------------------------------

TEST(ListMenuScreen, EnterPushesTargetScreen) {
  NavStack nav;
  UIScreen* current = nullptr;
  LabelWidget label("child content");
  Widget* widgets[] = { &label };
  FormScreen child(&nav, "Child", widgets, 1);

  MenuItem items[] = { { "Go", &child, nullptr, nullptr } };
  ListMenuScreen menu(&nav, "Menu", items, 1);

  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &menu);
  menu.handleInput(KEY_ENTER);

  EXPECT_EQ(2, nav.depth());
  EXPECT_EQ(&child, current);
}

TEST(ListMenuScreen, EnterRunsOnEnterInsteadOfPushingWhenBothSet) {
  // Mirrors root_items[0] in the real firmware: "Messages" has onEnter set
  // and target left null -- onEnter must win, not silently no-op.
  int calls = 0;
  MenuItem items[] = {
    { "Action", nullptr, [](void* ctx) { (*(int*)ctx)++; }, &calls },
  };
  NavStack nav;
  UIScreen* current = nullptr;
  ListMenuScreen menu(&nav, "Menu", items, 1);
  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &menu);

  menu.handleInput(KEY_ENTER);
  EXPECT_EQ(1, calls);
  EXPECT_EQ(1, nav.depth()) << "onEnter items must not also push -- nav depth stays at root";
}

TEST(ListMenuScreen, SelectionWrapsAtBothEnds) {
  NavStack nav;
  MenuItem items[] = {
    { "A", nullptr, nullptr, nullptr },
    { "B", nullptr, nullptr, nullptr },
    { "C", nullptr, nullptr, nullptr },
  };
  int hits[3] = {0, 0, 0};
  for (int i = 0; i < 3; i++) {
    items[i].onEnter = [](void* ctx) { (*(int*)ctx)++; };
    items[i].ctx = &hits[i];
  }
  ListMenuScreen menu(&nav, "Menu", items, 3);
  UIScreen* current = nullptr;
  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &menu);

  menu.handleInput(KEY_UP);     // wraps from item 0 to item 2 ("C")
  menu.handleInput(KEY_ENTER);
  EXPECT_EQ(1, hits[2]);

  menu.handleInput(KEY_DOWN);   // wraps from item 2 back to item 0 ("A")
  menu.handleInput(KEY_ENTER);
  EXPECT_EQ(1, hits[0]);
}

// ---------------------------------------------------------------------------
// Deep navigation: mirrors the real Contacts tree shape (root menu ->
// Contacts submenu -> contact list -> contact detail) and confirms CANCEL
// pops exactly one level at a time, not straight back to root.
// ---------------------------------------------------------------------------

TEST(NavStack, DeepTreeMatchingContactsShapePopsOneLevelAtATime) {
  NavStack nav;
  UIScreen* current = nullptr;

  LabelWidget detailLine("Type: chat");
  Widget* detailWidgets[] = { &detailLine };
  FormScreen detail(&nav, "Alice", detailWidgets, 1);

  MenuItem listItems[] = { { "Alice", &detail, nullptr, nullptr } };
  ListMenuScreen list(&nav, "Contacts", listItems, 1);

  MenuItem contactsItems[] = { { "View all", &list, nullptr, nullptr } };
  ListMenuScreen contactsMenu(&nav, "Contacts", contactsItems, 1);

  MenuItem rootItems[] = { { "Contacts", &contactsMenu, nullptr, nullptr } };
  ListMenuScreen root(&nav, "Main menu", rootItems, 1);

  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &root);
  ASSERT_EQ(1, nav.depth());

  root.handleInput(KEY_ENTER);
  ASSERT_EQ(2, nav.depth());
  contactsMenu.handleInput(KEY_ENTER);
  ASSERT_EQ(3, nav.depth());
  list.handleInput(KEY_ENTER);
  ASSERT_EQ(4, nav.depth());

  EXPECT_TRUE(detail.handleInput(KEY_CANCEL));
  EXPECT_EQ(3, nav.depth());
  EXPECT_TRUE(list.handleInput(KEY_CANCEL));
  EXPECT_EQ(2, nav.depth());
  EXPECT_TRUE(contactsMenu.handleInput(KEY_CANCEL));
  EXPECT_EQ(1, nav.depth());
  EXPECT_FALSE(root.handleInput(KEY_CANCEL)) << "CANCEL at root is a no-op";
  EXPECT_EQ(1, nav.depth());
}

// ---------------------------------------------------------------------------
// Regression: a UIScreen that owns a FormScreen member (ContactDetailScreen,
// RenameNodeScreen in UITask.cpp) must populate its Widget* array via the
// constructor's member-initializer list, not the constructor body --
// FormScreen's own constructor dereferences that array immediately, as part
// of the same initializer list. Populating it in the body crashed on every
// boot (SIGSEGV, verified) before this was understood. This test reproduces
// the *fixed* shape; if the pattern regresses back to body-assignment, this
// test binary crashes rather than reporting a clean failure -- still caught
// by any test runner, including `pio test`.
// ---------------------------------------------------------------------------

class DashboardLikeScreen : public UIScreen {
public:
  explicit DashboardLikeScreen(NavStack* nav)
    : _line1("a"), _line2("b"), _line3("c"),
      _widgets{ &_line1, &_line2, &_line3 },
      _form(nav, "Test", _widgets, 3) { }

  int render(DisplayDriver& d) override { return _form.render(d); }
  bool handleInput(char c) override { return _form.handleInput(c); }

private:
  LabelWidget _line1, _line2, _line3;
  Widget* _widgets[3];
  FormScreen _form;
};

TEST(FormScreenOwner, ConstructorInitializerListOrderDoesNotCrash) {
  NavStack nav;
  UIScreen* current = nullptr;
  DashboardLikeScreen screen(&nav);
  nav.begin(&current, [](void* ctx, UIScreen* s) { *(UIScreen**)ctx = s; }, &screen);

  // the critical assertion is implicit: constructing and driving this screen
  // doesn't crash. See FormScreen.AllNonFocusableWidgetsDoesNotCrash for why
  // UP/DOWN return true here (safe no-op focus move) while ENTER returns false.
  EXPECT_TRUE(screen.handleInput(KEY_UP));
  EXPECT_TRUE(screen.handleInput(KEY_DOWN));
  EXPECT_FALSE(screen.handleInput(KEY_ENTER));
  screen.handleInput(KEY_CANCEL);
}

// main() lives in test_widgets.cpp -- PlatformIO links every .cpp in this
// test directory into one binary, and GoogleTest tests self-register via
// static init regardless of which file calls RUN_ALL_TESTS().
