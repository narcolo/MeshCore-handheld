#pragma once

// Real navigation: a bounded-depth stack of UIScreen*, so Back actually pops
// to whatever screen pushed the current one (submenu -> dashboard -> edit
// form -> ... ), instead of every screen hardcoding "CANCEL = main menu".
//
// No heap: screens pushed here are always singletons owned by UITask or a
// containing screen (same lifetime convention already used for `menu`,
// `dummy`, `home` in UITask.h) -- NavStack only ever stores pointers.
//
// Fully decoupled from UITask: screen changes are driven through a plain
// function pointer supplied at begin(), not a direct UITask::setCurrScreen()
// call. That's what lets this header (and Widgets.h, which depends on it)
// stay standalone-includable/syntax-checkable without pulling in UITask.h,
// and keeps the primitives reusable if UITask's screen-switching mechanism
// ever changes.

#include "../../../src/helpers/ui/DisplayDriver.h"
#include "../../../src/helpers/ui/UIScreen.h"

class NavStack {
public:
  typedef void (*ApplyFn)(void* ctx, UIScreen* screen);

  static const int MAX_DEPTH = 8;   // Main > Contacts > Contact > Edit-field is depth 4; plenty of headroom

  void begin(void* ctx, ApplyFn apply, UIScreen* root) {
    _ctx = ctx;
    _apply = apply;
    _stack[0] = root;
    _depth = 1;
    _apply(_ctx, root);
  }

  void push(UIScreen* screen) {
    if (_depth >= MAX_DEPTH) return;   // screen tree grew deeper than MAX_DEPTH -- bump the constant, don't silently drop
    _stack[_depth++] = screen;
    _apply(_ctx, screen);
  }

  // Returns false if already at the root (nothing to pop) -- callers treat
  // that as "CANCEL does nothing here", same as the main menu today.
  bool pop() {
    if (_depth <= 1) return false;
    _depth--;
    _apply(_ctx, _stack[_depth - 1]);
    return true;
  }

  // Jump straight back to the root from anywhere (e.g. after a destructive
  // action, or a "Home" long-press) without walking the stack one pop() at a time.
  void resetToRoot() {
    if (_depth <= 1) return;
    _depth = 1;
    _apply(_ctx, _stack[0]);
  }

  UIScreen* current() const { return _depth ? _stack[_depth - 1] : nullptr; }
  int depth() const { return _depth; }

private:
  void* _ctx = nullptr;
  ApplyFn _apply = nullptr;
  UIScreen* _stack[MAX_DEPTH];
  int _depth = 0;
};

// ---------------------------------------------------------------------------
// MenuItem / ListMenuScreen -- the generalized replacement for the
// hand-rolled MenuScreen: a data-driven vertical list where ENTER pushes a
// target screen via NavStack. Same visual language as the current main menu
// (title/underline, 4 visible rows, scroll arrows) so root menu and every
// submenu look identical.
//
// A MenuItem with target == nullptr and onEnter == nullptr renders but does
// nothing on ENTER -- useful as a placeholder during rollout.
//
// onEnter is an escape hatch for items that need to configure a shared
// screen before showing it (e.g. "Messages" sets HomeScreen's page, then
// shows it) rather than simply pushing a fixed target -- when set, it runs
// instead of pushing target. Kept as a plain function pointer + opaque ctx
// (not a UITask call) for the same reason as NavStack::ApplyFn: no
// dependency on UITask's full definition here.
//
// No default member initializers here on purpose: this build compiles as
// C++11 (Adafruit nRF52 core forces -std=gnu++11 regardless of the top-level
// platformio.ini setting), where a class with NSDMIs is not an aggregate --
// that silently breaks the `{ "label", target }` brace-init used below.
// Trailing fields omitted from a brace-init list still zero-initialize under
// plain C++11 aggregate rules, so leaving target/onEnter/ctx unset is safe.
// ---------------------------------------------------------------------------
struct MenuItem {
  const char* label;
  UIScreen* target;
  void (*onEnter)(void* ctx);
  void* ctx;
};

class ListMenuScreen : public UIScreen {
public:
  static const int VISIBLE_ROWS = 4;
  static const int ROW_H = 12;

  ListMenuScreen(NavStack* nav, const char* title, MenuItem* items, int numItems)
    : _nav(nav), _title(title), _items(items), _numItems(numItems) { }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);

    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= _numItems) break;
      int y = 14 + vi * ROW_H;
      if (idx == _sel) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(UIColor::window_bkg);
      } else {
        display.setColor(UIColor::primary_txt);
      }
      display.setCursor(6, y + 2);
      display.print(_items[idx].label);
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < _numItems) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }
    return 5000;
  }

  bool handleInput(char c) override {
    if (c == KEY_UP) {
      _sel = (_sel + _numItems - 1) % _numItems;
      scrollToSel();
      return true;
    }
    if (c == KEY_DOWN) {
      _sel = (_sel + 1) % _numItems;
      scrollToSel();
      return true;
    }
    if (c == KEY_ENTER) {
      MenuItem& item = _items[_sel];
      if (item.onEnter) item.onEnter(item.ctx);
      else if (item.target) _nav->push(item.target);
      return true;
    }
    if (c == KEY_CANCEL) {
      return _nav->pop();   // false at root menu -- same "Back does nothing here" as today
    }
    return false;
  }

private:
  void scrollToSel() {
    if (_sel < _top) _top = _sel;
    if (_sel >= _top + VISIBLE_ROWS) _top = _sel - (VISIBLE_ROWS - 1);
  }

  NavStack* _nav;
  const char* _title;
  MenuItem* _items;
  int _numItems;
  int _sel = 0, _top = 0;
};
