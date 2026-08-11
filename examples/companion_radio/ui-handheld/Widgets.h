#pragma once

// Base primitives for building settings/config screens out of reusable rows,
// instead of every screen hand-rolling its own render()/handleInput().
//
// Not wired into UITask.cpp yet -- this is the backbone sketch. Method bodies
// for the simple widgets are filled in; TextFieldWidget and FormScreen have
// working first-pass implementations but haven't been validated against a
// real consumer screen yet.

#include <string.h>
#include <stdio.h>
#include "../../../src/helpers/ui/DisplayDriver.h"
#include "../../../src/helpers/ui/UIScreen.h"
#include "Nav.h"

// ---------------------------------------------------------------------------
// Widget: one focusable row inside a FormScreen. Unlike UIScreen, a Widget
// doesn't own the whole display -- it draws itself into a single row
// (x, y, w) and only receives input while it has focus.
//
// Input contract: FormScreen always offers the key to the focused widget
// FIRST. A widget returns true if it consumed the key (FormScreen re-renders
// and stops there); it returns false to decline, which lets FormScreen fall
// back to its own UP/DOWN focus-navigation and CANCEL-to-back handling. This
// is what lets TextFieldWidget "capture" UP/DOWN/LEFT/RIGHT while mid-edit
// (character picker) but hand them back to FormScreen the rest of the time.
// ---------------------------------------------------------------------------
class Widget {
public:
  virtual ~Widget() { }

  virtual void render(DisplayDriver& display, int x, int y, int w, bool focused) = 0;
  virtual bool handleInput(char c) = 0;

  virtual int rowHeight() const { return 12; }

  // false for section headers / static text -- FormScreen skips these when
  // moving focus with UP/DOWN, same as a disabled menu item.
  virtual bool focusable() const { return true; }
};

// ---------------------------------------------------------------------------
// LabelWidget -- static, non-focusable row. Section headers, status lines.
// ---------------------------------------------------------------------------
class LabelWidget : public Widget {
  const char* _text;
public:
  explicit LabelWidget(const char* text) : _text(text) { }

  bool focusable() const override { return false; }

  void render(DisplayDriver& display, int x, int y, int w, bool focused) override {
    display.setColor(UIColor::primary_txt);
    display.setCursor(x, y);
    display.print(_text);
  }

  bool handleInput(char c) override { return false; }
};

// ---------------------------------------------------------------------------
// ToggleWidget -- on/off value bound to a caller-owned bool.
// ENTER flips the value. LEFT/RIGHT also flip it (either direction), so it
// behaves the same whichever way the joystick is nudged.
// ---------------------------------------------------------------------------
class ToggleWidget : public Widget {
  const char* _label;
  bool* _value;
public:
  ToggleWidget(const char* label, bool* value) : _label(label), _value(value) { }

  void render(DisplayDriver& display, int x, int y, int w, bool focused) override {
    display.setColor(focused ? UIColor::window_bkg : UIColor::primary_txt);
    display.setCursor(x, y);
    display.print(_label);
    display.drawTextRightAlign(x + w, y, *_value ? "on" : "off");
  }

  bool handleInput(char c) override {
    if (c == KEY_ENTER || c == KEY_LEFT || c == KEY_RIGHT) {
      *_value = !*_value;
      return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------------------
// StepperWidget -- bounded numeric value (TX power, spreading factor, ...).
// LEFT/RIGHT adjust by _step and clamp to [_min, _max]. No edit-mode needed:
// every keypress is a complete, safe, idempotent action.
// ---------------------------------------------------------------------------
class StepperWidget : public Widget {
  const char* _label;
  int* _value;
  int _min, _max, _step;
  const char* _suffix;
public:
  StepperWidget(const char* label, int* value, int min, int max, int step, const char* suffix = "")
    : _label(label), _value(value), _min(min), _max(max), _step(step), _suffix(suffix) { }

  void render(DisplayDriver& display, int x, int y, int w, bool focused) override {
    display.setColor(focused ? UIColor::window_bkg : UIColor::primary_txt);
    display.setCursor(x, y);
    display.print(_label);
    char buf[24];
    snprintf(buf, sizeof(buf), "%d%s", *_value, _suffix);
    display.drawTextRightAlign(x + w, y, buf);
  }

  bool handleInput(char c) override {
    if (c == KEY_LEFT) {
      *_value = (*_value - _step < _min) ? _min : *_value - _step;
      return true;
    }
    if (c == KEY_RIGHT) {
      *_value = (*_value + _step > _max) ? _max : *_value + _step;
      return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------------------
// TextFieldWidget -- fixed-length character-picker text entry. There's no
// physical keyboard on this board, so entry works like an old feature-phone
// name editor:
//
//   not editing:  ENTER        -> snapshot buf, pad with trailing spaces to
//                                  the field width, enter edit mode, cursor=0
//   editing:      LEFT/RIGHT   -> move cursor
//                 UP/DOWN      -> cycle buf[cursor] through CHARSET
//                 ENTER        -> trim trailing spaces, commit, exit edit mode
//                 CANCEL       -> restore snapshot, exit edit mode
//
// Field width is fixed at bufSize-1 chars for the duration of an edit (no
// insert/delete) -- avoids tracking a separate length during editing.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// LabelValueRow -- reusable "label: value" row renderer, decoupled from any
// specific Widget. Any widget that shows a label next to a value (toggle,
// stepper, text field, ...) can compose one of these instead of hand-rolling
// its own pixel math. Owns its own scroll state internally.
//
// Two modes, chosen by `cursor`:
//  - static (cursor < 0): value is ellipsized if it doesn't fit next to the
//    label -- never overflows, never assumes a max length up front.
//  - interactive (cursor >= 0): the label is dropped and the *entire* row
//    width becomes a scrolling character window that keeps `value[cursor]`
//    visible. visible_chars is measured from the real font and the actual
//    width passed in at render time -- no hardcoded character count, no
//    fixed pixel offsets, so it adapts to any row width or font.
// ---------------------------------------------------------------------------
class LabelValueRow {
public:
  explicit LabelValueRow(const char* label) : _label(label) { }

  // cursor < 0 -> static ellipsized display. cursor >= 0 -> scrolling editor
  // view centered around value[cursor]. rowH is the row's pixel height (used
  // for the cursor highlight box).
  void render(DisplayDriver& display, int x, int y, int w, int rowH, const char* value, int cursor = -1) {
    if (cursor < 0) {
      display.setCursor(x, y);
      display.print(_label);
      int label_w = display.getTextWidth(_label);
      const int gap = 4;
      display.drawTextEllipsized(x + label_w + gap, y, w - label_w - gap, value);
      return;
    }

    // Per-character *advance* width, not ink width. getTextWidth() measures
    // the tight bounding box of the rendered glyphs, which for a
    // fixed-advance custom GFXfont is narrower than the actual cursor step
    // between characters (a glyph can be 5px of ink inside a 6px advance
    // cell) -- using that directly here previously caused the cursor
    // highlight to drift and visually overlap a neighboring character.
    // Measuring "MM" minus "M" yields the true step between characters
    // and stays correct regardless of which font/advance width is active.
    int char_w = display.getTextWidth("MM") - display.getTextWidth("M");
    if (char_w <= 0) char_w = display.getTextWidth("M");
    if (char_w <= 0) char_w = 1;              // guard div-by-zero on odd drivers
    int visible_chars = w / char_w;
    if (visible_chars < 1) visible_chars = 1;

    // scroll the window just enough to keep the cursor inside it
    if (cursor < _scroll) _scroll = cursor;
    if (cursor >= _scroll + visible_chars) _scroll = cursor - visible_chars + 1;
    if (_scroll < 0) _scroll = 0;

    int len = (int)strlen(value);
    int end = _scroll + visible_chars;
    if (end > len) end = len;

    display.setCursor(x, y);
    for (int i = _scroll; i < end; i++) {
      char one[2] = { value[i], 0 };
      display.print(one);
    }

    // invert the cell under the cursor
    int cx = x + (cursor - _scroll) * char_w;
    display.setColor(UIColor::primary_txt);
    display.fillRect(cx, y, char_w, rowH - 1);
    display.setColor(UIColor::window_bkg);
    display.setCursor(cx, y);
    char one[2] = { value[cursor], 0 };
    display.print(one);
  }

  // call when a fresh edit session starts, so the window doesn't open
  // scrolled to wherever it happened to be left last time
  void resetScroll() { _scroll = 0; }

private:
  const char* _label;
  int _scroll = 0;
};
// ---------------------------------------------------------------------------
// FULL is the default, existing charset (letters incl. Polish glyphs, digits,
// punctuation) -- what RenameNodeScreen has always used. ASCII_ONLY exists
// for fields whose typed bytes get hashed/stored/interpreted elsewhere as
// real UTF-8 text (e.g. a hashtag channel name) -- PolishFont5x7's 0x80-0x91
// glyphs are a private single-byte codepage, NOT UTF-8 (see that header), so
// letting a user pick one into such a field would derive a secret / store a
// name from bytes no other MeshCore client could reproduce.
enum class Charset { FULL, ASCII_ONLY };

class TextFieldWidget : public Widget {
public:
  static const int UNDO_CAP = 32;   // bump if a field needs a longer buffer

  TextFieldWidget(const char* label, char* buf, size_t bufSize, Charset charsetMode = Charset::FULL)
    : _row(label), _buf(buf), _bufSize(bufSize), _charsetMode(charsetMode) { }

  void render(DisplayDriver& display, int x, int y, int w, bool focused) override {
    display.setColor(focused ? UIColor::window_bkg : UIColor::primary_txt);
    _row.render(display, x, y, w, rowHeight(), _buf, _editing ? _cursor : -1);
  }

  bool handleInput(char c) override {
    if (!_editing) {
      if (c == KEY_ENTER) {
        size_t n = strlen(_buf);
        if (n >= UNDO_CAP) n = UNDO_CAP - 1;
        memcpy(_undo, _buf, n);
        _undo[n] = 0;
        // pad to full field width so the cursor always has a character under it
        // (this is just internal bookkeeping now -- _row only ever renders a
        // scrolled window of it, never the whole padded buffer at once)
        for (size_t i = n; i + 1 < _bufSize; i++) _buf[i] = ' ';
        _buf[_bufSize - 1] = 0;
        _editing = true;
        _cursor = 0;
        _row.resetScroll();
        return true;
      }
      return false;
    }

    // editing
    if (c == KEY_LEFT) {
      if (_cursor > 0) _cursor--;
      return true;
    }
    if (c == KEY_RIGHT) {
      // stop one cell past the last real character -- no reason to let the
      // cursor wander through the blank padding that fills the rest of the
      // buffer. Recomputed on every press so it grows as you type further
      // and shrinks if you erase (cycle) the last letter back to a space.
      int maxCursor = lastNonSpace() + 1;
      if (_cursor < maxCursor) _cursor++;
      return true;
    }
    if (c == KEY_UP || c == KEY_DOWN) {
      cycleChar(c == KEY_UP);
      return true;
    }
    if (c == KEY_ENTER) {
      rtrim(_buf);
      _editing = false;
      return true;
    }
    if (c == KEY_CANCEL) {
      strcpy(_buf, _undo);
      _editing = false;
      return true;
    }
    return true;   // swallow everything else while editing (e.g. ignore stray keys)
  }

  // Upper/lowercase base alphabet with each letter's Polish diacritic
  // variant (both cases) interleaved right after it, so cycling from a base
  // letter to its accented form is one UP/DOWN press, not a scan across the
  // whole charset. \x80-\x91 are PolishFont5x7's custom codepoints (see that
  // header) -- NOT UTF-8; must stay single-byte literal escapes here, never
  // literal Polish characters in this source file.
  //
  // Public (and static) so tests can enumerate each mode's charset directly
  // without driving a full cycleChar() walk through a widget instance.
  static const char* fullCharset() {
    return " aA\x80\x81"  // a A a-ogonek A-ogonek
           "bB"
           "cC\x82\x83"   // c C c-acute C-acute
           "dD"
           "eE\x84\x85"   // e E e-ogonek E-ogonek
           "fFgGhHiIjJkK"
           "lL\x86\x87"   // l L l-stroke L-stroke
           "mM"
           "nN\x88\x89"   // n N n-acute N-acute
           "oO\x90\x91"   // o O o-acute O-acute
           "pPqQrR"
           "sS\x8A\x8B"   // s S s-acute S-acute
           "tTuUvVwWxXyY"
           "zZ\x8C\x8D\x8E\x8F"  // z Z z-acute Z-acute z-dot Z-dot
           "0123456789-_.";
  }

  // Same character set, minus every byte >= 0x80 (the Polish glyphs) -- for
  // fields whose contents get treated as real UTF-8/ASCII text downstream.
  static const char* asciiOnlyCharset() {
    return " aAbBcCdDeEfFgGhHiIjJkKlLmMnNoOpPqQrRsStTuUvVwWxXyYzZ0123456789-_.";
  }

  const char* charset() const {
    return _charsetMode == Charset::ASCII_ONLY ? asciiOnlyCharset() : fullCharset();
  }

private:
  // index of the last non-space character, scanning within the editable
  // range (excludes the buffer's final reserved null-terminator slot).
  // -1 if the field is entirely blank.
  int lastNonSpace() const {
    int i = (int)_bufSize - 2;
    while (i >= 0 && _buf[i] == ' ') i--;
    return i;
  }

  void cycleChar(bool forward) {
    const char* set = charset();
    int len = (int)strlen(set);
    const char* p = strchr(set, _buf[_cursor]);
    int idx = p ? (int)(p - set) : 0;
    idx = (idx + (forward ? 1 : -1) + len) % len;
    _buf[_cursor] = set[idx];
  }

  static void rtrim(char* s) {
    int n = (int)strlen(s);
    while (n > 0 && s[n - 1] == ' ') s[--n] = 0;
  }

  LabelValueRow _row;
  char* _buf;
  size_t _bufSize;
  Charset _charsetMode;
  char _undo[UNDO_CAP];
  bool _editing = false;
  int _cursor = 0;
};

// ---------------------------------------------------------------------------
// ActionWidget -- a row that triggers a callback on ENTER instead of holding
// a value. This is the "Save" / "Cancel" / "Delete" button at the bottom of
// a create-item form. The callback decides what happens next (create the
// entity, then typically nav->pop() itself) -- ActionWidget doesn't assume
// the form should close, since e.g. a failed validation should stay put.
// ---------------------------------------------------------------------------
class ActionWidget : public Widget {
public:
  typedef void (*ActionFn)(void* ctx);

  ActionWidget(const char* label, ActionFn fn, void* ctx = nullptr)
    : _label(label), _fn(fn), _ctx(ctx) { }

  void render(DisplayDriver& display, int x, int y, int w, bool focused) override {
    display.setColor(focused ? UIColor::window_bkg : UIColor::primary_txt);
    display.setCursor(x, y);
    display.print(_label);
  }

  bool handleInput(char c) override {
    if (c == KEY_ENTER) {
      if (_fn) _fn(_ctx);
      return true;
    }
    return false;
  }

private:
  const char* _label;
  ActionFn _fn;
  void* _ctx;
};

// ---------------------------------------------------------------------------
// FormScreen -- a UIScreen that lays out a fixed array of Widgets as rows,
// same visual language as ListMenuScreen (title + underline, VISIBLE_ROWS
// window, scroll indicators). UP/DOWN move focus between focusable()
// widgets; CANCEL pops the NavStack -- same real-navigation semantics as
// ListMenuScreen, so a form pushed from a submenu returns to that submenu,
// not straight to the main menu.
//
// Widgets are owned by the caller (typically static/member storage on the
// containing screen) -- FormScreen only holds pointers, no allocation here.
//
// A form with zero focusable widgets (e.g. a read-only dashboard built
// entirely out of LabelWidget rows, like ContactDetailScreen) is a real,
// supported case -- _focus is -1 in that state, nothing is ever highlighted,
// and UP/DOWN/ENTER are all no-ops. Every access to _widgets[_focus] is
// guarded on that; this was a real out-of-bounds bug in an earlier version,
// caught by a host-side test, not just theoretical.
// ---------------------------------------------------------------------------
class FormScreen : public UIScreen {
public:
  static const int VISIBLE_ROWS = 4;
  static const int ROW_H = 12;

  FormScreen(NavStack* nav, const char* title, Widget** widgets, int numWidgets)
    : _nav(nav), _title(title), _widgets(widgets), _numWidgets(numWidgets) {
    _focus = firstFocusable();
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);

    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= _numWidgets) break;
      int y = 14 + vi * ROW_H;
      bool focused = (idx == _focus);
      if (focused) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
      }
      _widgets[idx]->render(display, 6, y + 2, display.width() - 12, focused);
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < _numWidgets) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }
    return 5000;
  }

  bool handleInput(char c) override {
    if (_focus >= 0 && _widgets[_focus]->handleInput(c)) return true;

    if (c == KEY_UP)   { moveFocus(-1); return true; }
    if (c == KEY_DOWN) { moveFocus(1);  return true; }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  int firstFocusable() const {
    for (int i = 0; i < _numWidgets; i++) {
      if (_widgets[i]->focusable()) return i;
    }
    return -1;   // no focusable widgets -- e.g. a read-only dashboard
  }

  void moveFocus(int dir) {
    if (_numWidgets == 0) return;
    int start = (_focus >= 0) ? _focus : 0;
    int i = start;
    // bounded to _numWidgets steps -- guarantees termination even if nothing
    // is focusable, instead of spinning forever looking for a focus target
    // that will never exist (the earlier do/while version could hang here)
    for (int step = 0; step < _numWidgets; step++) {
      i = (i + dir + _numWidgets) % _numWidgets;
      if (_widgets[i]->focusable()) { _focus = i; break; }
    }
    if (_focus < 0) return;
    if (_focus < _top) _top = _focus;
    if (_focus >= _top + VISIBLE_ROWS) _top = _focus - (VISIBLE_ROWS - 1);
  }

  NavStack* _nav;
  const char* _title;
  Widget** _widgets;
  int _numWidgets;
  int _focus = 0;
  int _top = 0;
};
