#pragma once

// Explicit state machine driving the T9-style grid joystick text editor --
// the counterpart to TextInputState.h's hierarchical tree editor, for the
// *other* editor (T9GridTextEditorScreen). Same design goals as
// TextInputState.h: no DisplayDriver/UIScreen dependency (only the plain
// KEY_* codes from <helpers/ui/UIScreen.h>), so it's exercisable headless
// by native GoogleTest, and grid data (T9Layout.h) stays fully separate
// from navigation logic.
//
// Grid navigation (UP/DOWN move row, clamped; LEFT/RIGHT move column,
// wrapped) is the one piece of behavior copied verbatim from a static
// reverse-engineering pass against the alternative closed-source wio.bin
// firmware's own on-screen keyboard (see reverse_wio/reports/
// text_input.md) -- it's a deliberate, already-shipped UX choice worth
// reusing as-is. Mode-switch (KEY_ENTER_LONG, MODE_SELECT) and finishing
// (KEY_ENTER_DOUBLE, FINISH_CONFIRM) reuse this codebase's own existing
// key conventions rather than wio.bin's exact mechanism, so muscle memory
// transfers directly from the hierarchical editor.
//
// Backspace is its own dedicated grid cell (T9Grid::BACKSPACE, see
// T9Layout.h) rather than a KEY_CANCEL binding -- it used to be bound to
// Cancel, but Cancel's meaning then depended on which phase you were in
// (unconditional delete at NAVIGATING, close-the-menu-without-deleting
// everywhere else), which is exactly the kind of context-dependent button
// behavior worth avoiding. Cancel now means the same thing in every
// phase -- "leave this level" -- and since NAVIGATING has no level above
// it to leave to, Cancel there opens the same save-or-discard prompt
// KEY_ENTER_DOUBLE already opens (see openFinishConfirm()), instead of
// silently deleting text.
//
// Internal buffer representation: PolishFont5x7's single-byte codepage,
// exactly matching TextInputState.h / KeyboardLayout.h's convention --
// see KeyboardLayout.h's top comment. Reuses KB_LANG_POLISH for accent
// cycling rather than a second, independently-maintained diacritic table.
//
// Header-only, matching this directory's existing convention.

#include "T9Layout.h"
#include "TextInputState.h"   // reuses the KbMode enum (LOWER/UPPER/DIGITS/PUNCT)
#include <helpers/ui/UIScreen.h>
#include <string.h>

enum class T9Phase : uint8_t { NAVIGATING, DIACRITIC_SELECT, MODE_SELECT, FINISH_CONFIRM };

class T9InputState {
public:
  // buf/buf_cap: caller-owned buffer (already-typed text kept null-terminated).
  // max_len: the smaller of buf_cap-1 and any additional application-level cap.
  void reset(char* buf, int buf_cap, int max_len = 0x7FFFFFFF, const LocalizedCharacterMap* lang = &KB_LANG_POLISH) {
    _buf = buf;
    _buf_cap = buf_cap;
    _max_len = (max_len < buf_cap - 1) ? max_len : (buf_cap - 1);
    _len = 0;
    if (_buf_cap > 0) _buf[0] = 0;

    _lang = lang;
    _mode = KbMode::LOWER;
    _phase = T9Phase::NAVIGATING;
    _row = 0;
    _col = 0;
    _diacritic_entry = nullptr;
    _diacritic_idx = 0;
    _mode_choice_set = false;
    _finish_choice_set = false;
    _auto_cap_pending = true;   // first letter of a message is uppercase
    _insert_failed = false;
  }

  // Seeds the buffer with existing content -- same convention as
  // TextInputState::seedText() (see its comment): 'text' is already in
  // this editor's internal representation, not UTF-8. Disables
  // auto-capitalization for this session.
  void seedText(const char* text) {
    if (!text) return;
    int n = (int)strlen(text);
    if (n > _max_len) n = _max_len;
    if (n > _buf_cap - 1) n = _buf_cap - 1;
    memcpy(_buf, text, n);
    _len = n;
    _buf[_len] = 0;
    _auto_cap_pending = false;
  }

  enum class Result { NONE, FINISHED, CANCELLED };

  // Feed one already-debounced key code. Unrecognized codes are ignored.
  // Returns FINISHED/CANCELLED exactly once, when the user confirms a
  // choice on the FINISH_CONFIRM screen.
  Result handleKey(char key) {
    if (key == KEY_ENTER_DOUBLE) {
      // Unlike TextInputState (where this is root-only, since "root" is a
      // meaningful distinct tree position), the grid has no depth to be
      // "at" -- NAVIGATING always means the same thing, so double-OK is
      // armed whenever a sub-phase isn't already open.
      if (_phase != T9Phase::NAVIGATING) return Result::NONE;
      openFinishConfirm();
      return Result::NONE;
    }

    switch (_phase) {
      case T9Phase::FINISH_CONFIRM: {
        if (key == KEY_UP) { _finish_is_send = true; _finish_choice_set = true; }
        else if (key == KEY_DOWN) { _finish_is_send = false; _finish_choice_set = true; }
        else if (key == KEY_ENTER) {
          if (_finish_choice_set) return _finish_is_send ? Result::FINISHED : Result::CANCELLED;
        } else if (key == KEY_CANCEL) {
          _phase = _phase_before_finish;   // always NAVIGATING today, kept generic
        }
        return Result::NONE;
      }

      case T9Phase::MODE_SELECT: {
        KbMode choice;
        bool have_choice = true;
        if (key == KEY_UP) choice = KbMode::UPPER;
        else if (key == KEY_RIGHT) choice = KbMode::DIGITS;
        else if (key == KEY_DOWN) choice = KbMode::LOWER;
        else if (key == KEY_LEFT) choice = KbMode::PUNCT;
        else have_choice = false;

        if (have_choice) { _mode_choice = choice; _mode_choice_set = true; }
        else if (key == KEY_ENTER) {
          if (_mode_choice_set) { _mode = _mode_choice; _phase = T9Phase::NAVIGATING; _mode_choice_set = false; }
        } else if (key == KEY_CANCEL) {
          _phase = T9Phase::NAVIGATING;   // close the menu, mode unchanged
          _mode_choice_set = false;
        }
        return Result::NONE;
      }

      case T9Phase::DIACRITIC_SELECT: {
        // Direction convention taken from wio.bin's own confirmed accent-
        // cycling behavior: Up/Left = previous option, Down/Right = next.
        // Options are [base letter, variant 0, (variant 1)] -- index 0 is
        // always "no accent after all", an explicit, always-reachable way
        // out without using Cancel.
        int count = 1 + (_diacritic_entry ? _diacritic_entry->variant_count : 0);
        if (key == KEY_UP || key == KEY_LEFT) { _diacritic_idx = (_diacritic_idx + count - 1) % count; }
        else if (key == KEY_DOWN || key == KEY_RIGHT) { _diacritic_idx = (_diacritic_idx + 1) % count; }
        else if (key == KEY_ENTER) {
          insertChar(applyCase(diacriticCandidateChar()), /*is_letter=*/true);
          _phase = T9Phase::NAVIGATING;
          _diacritic_entry = nullptr;
        } else if (key == KEY_CANCEL) {
          _phase = T9Phase::NAVIGATING;   // close without inserting; grid cursor unchanged
          _diacritic_entry = nullptr;
        }
        return Result::NONE;
      }

      case T9Phase::NAVIGATING:
      default: {
        if (key == KEY_UP) { if (_row > 0) _row--; }
        else if (key == KEY_DOWN) { if (_row < T9_ROWS - 1) _row++; }
        else if (key == KEY_LEFT) { _col = (_col == 0) ? T9_COLS - 1 : _col - 1; }
        else if (key == KEY_RIGHT) { _col = (_col == T9_COLS - 1) ? 0 : _col + 1; }
        else if (key == KEY_ENTER) {
          char raw = currentTable()[_row * T9_COLS + _col];
          if (raw == T9Grid::BACKSPACE) {
            if (_len > 0) { _len--; _buf[_len] = 0; }
          } else if (raw != 0) {
            bool is_letter = (_mode == KbMode::LOWER || _mode == KbMode::UPPER) && raw != ' ';
            insertChar(applyCase(raw), is_letter);
          }
          // an unused (0) cell -- no-op, same "empty direction" convention as TextInputState
        } else if (key == KEY_ENTER_LONG) {
          char raw = currentTable()[_row * T9_COLS + _col];
          const DiacriticEntry* de = (_mode == KbMode::LOWER || _mode == KbMode::UPPER) && _lang && raw != ' ' && raw != 0
                                        ? _lang->find(raw) : nullptr;
          if (de && de->variant_count == 1) {
            // Exactly one accent for this letter (A/C/E/L/N/O/S) -- insert
            // it immediately, same shortcut TextInputState::handleKey()'s
            // CHAR_SELECTED case already takes. Requiring a cycle-then-OK
            // detour here for the single-option case would be a real
            // behavioral mismatch from the hierarchical editor, not just a
            // cosmetic difference -- this is what "long-press = accent"
            // already means everywhere else in this UI.
            insertChar(applyCase(de->variants[0]), /*is_letter=*/true);
          } else if (de) {
            // Two or more accents (Z: z-acute/z-dot) -- needs an actual
            // pick, so open the selector.
            _diacritic_entry = de;
            _diacritic_idx = 0;
            _phase = T9Phase::DIACRITIC_SELECT;
          } else {
            // no accent for this cell (or not on a letter at all) -- opens
            // the mode menu instead, matching TextInputState's "long-OK at
            // root with nothing else to do" behavior.
            _phase = T9Phase::MODE_SELECT;
            _mode_choice_set = false;
          }
        } else if (key == KEY_CANCEL) {
          // Grid has no depth to pop up to -- Back here means "leave the
          // editor", same as every other phase's Cancel means "leave this
          // level", so it opens the same save-or-discard prompt double-OK
          // does rather than silently deleting text (see this file's top
          // comment). Use the dedicated T9Grid::BACKSPACE cell to delete.
          openFinishConfirm();
        }
        return Result::NONE;
      }
    }
  }

  // --- introspection for rendering (screen-side; this class draws nothing) ---
  KbMode mode() const { return _mode; }
  T9Phase phase() const { return _phase; }
  const char* text() const { return _buf; }
  int textLen() const { return _len; }
  bool textFull() const { return _len >= _max_len; }

  int gridRow() const { return _row; }
  int gridCol() const { return _col; }

  // Case-applied character at an arbitrary grid cell, for rendering every
  // cell (0 = unused, caller skips drawing it). Returns 0 for the
  // backspace cell too -- it has no single displayable character (the
  // renderer draws it via cellIsBackspace() instead), and passing its raw
  // sentinel byte through applyCase() would be meaningless.
  char cellChar(int row, int col) const {
    char raw = currentTable()[row * T9_COLS + col];
    return (raw == 0 || raw == T9Grid::BACKSPACE) ? 0 : applyCase(raw);
  }

  // True for the one dedicated backspace cell in the current mode's grid
  // -- lets the renderer draw it distinctly (e.g. "<-") instead of a
  // literal character glyph.
  bool cellIsBackspace(int row, int col) const {
    return currentTable()[row * T9_COLS + col] == T9Grid::BACKSPACE;
  }

  // True if long-pressing ENTER on this cell opens the accent picker
  // (rather than the mode menu) -- lets the renderer mark those cells so
  // it's not a hidden, undiscoverable gesture. Same condition
  // handleKey()'s KEY_ENTER_LONG branch uses to decide which one to open.
  bool cellHasAccent(int row, int col) const {
    if (_mode != KbMode::LOWER && _mode != KbMode::UPPER) return false;
    char raw = currentTable()[row * T9_COLS + col];
    if (raw == 0 || raw == ' ' || raw == T9Grid::BACKSPACE) return false;
    return _lang && _lang->find(raw) != nullptr;
  }

  // DIACRITIC_SELECT: the option currently highlighted (index 0 = base
  // letter, already case-applied).
  char diacriticHighlighted() const {
    return _phase == T9Phase::DIACRITIC_SELECT ? applyCase(diacriticCandidateChar()) : 0;
  }

  bool finishChoiceHighlighted(bool& isSend) const {
    if (!_finish_choice_set) return false;
    isSend = _finish_is_send;
    return true;
  }

  bool modeChoiceHighlighted(KbMode& out) const {
    if (!_mode_choice_set) return false;
    out = _mode_choice;
    return true;
  }

  // True exactly once, if the most recent handleKey() call tried to
  // insert a character but the buffer was already at max_len/buf_cap.
  // Reading it clears it.
  bool consumeTextFullFlag() {
    bool f = _insert_failed;
    _insert_failed = false;
    return f;
  }

private:
  char* _buf = nullptr;
  int _buf_cap = 0;
  int _max_len = 0;
  int _len = 0;

  const LocalizedCharacterMap* _lang = nullptr;

  KbMode _mode = KbMode::LOWER;
  T9Phase _phase = T9Phase::NAVIGATING;

  int _row = 0, _col = 0;

  const DiacriticEntry* _diacritic_entry = nullptr;   // DIACRITIC_SELECT
  int _diacritic_idx = 0;                             // 0 = base letter, 1.. = variants

  T9Phase _phase_before_finish = T9Phase::NAVIGATING;
  bool _finish_choice_set = false;
  bool _finish_is_send = false;

  bool _mode_choice_set = false;
  KbMode _mode_choice = KbMode::LOWER;

  bool _auto_cap_pending = true;
  bool _insert_failed = false;

  // Shared by KEY_ENTER_DOUBLE (any phase) and KEY_CANCEL at NAVIGATING
  // (see this file's top comment) -- both mean "open the save-or-discard
  // prompt", so they converge on identical state.
  void openFinishConfirm() {
    _phase_before_finish = _phase;
    _phase = T9Phase::FINISH_CONFIRM;
    _finish_choice_set = false;
  }

  const char* currentTable() const {
    switch (_mode) {
      case KbMode::DIGITS: return T9Grid::DIGITS;
      case KbMode::PUNCT:  return T9Grid::PUNCT;
      case KbMode::LOWER:
      case KbMode::UPPER:
      default:             return T9Grid::LETTERS;
    }
  }

  // Index 0 = base letter (no accent), 1.. = _diacritic_entry->variants[i-1].
  char diacriticCandidateChar() const {
    if (!_diacritic_entry) return 0;
    if (_diacritic_idx == 0) return currentTable()[_row * T9_COLS + _col];
    return _diacritic_entry->variants[_diacritic_idx - 1];
  }

  // Identical logic to TextInputState::applyCase() -- see its comment for
  // why digits/punctuation (and space) must pass through unchanged, and
  // why a Polish diacritic byte's uppercase form is always +1.
  char applyCase(char c) const {
    if (c == ' ' || (_mode != KbMode::LOWER && _mode != KbMode::UPPER)) return c;
    bool want_upper = (_mode == KbMode::UPPER) || _auto_cap_pending;
    if (c >= 'A' && c <= 'Z') return want_upper ? c : (char)(c - 'A' + 'a');
    return want_upper ? (char)(c + 1) : c;
  }

  bool insertChar(char c, bool is_letter) {
    if (c == 0) return false;
    if (_len >= _max_len || _len + 1 >= _buf_cap) { _insert_failed = true; return false; }

    _buf[_len++] = c;
    _buf[_len] = 0;

    if (is_letter && (_mode == KbMode::LOWER || _mode == KbMode::UPPER)) {
      if (_auto_cap_pending) {
        _auto_cap_pending = false;
        _mode = KbMode::LOWER;
      }
    } else if (_mode == KbMode::PUNCT && (c == '.' || c == '!' || c == '?')) {
      _auto_cap_pending = true;
    }
    return true;
  }
};
