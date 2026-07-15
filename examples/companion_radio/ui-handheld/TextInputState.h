#pragma once

// Explicit state machine driving the hierarchical joystick text editor.
// Deliberately has NO dependency on DisplayDriver/UIScreen rendering --
// only on the plain KEY_* codes from <helpers/ui/UIScreen.h> (simple int
// #defines, safe to use headless) -- so it can be exercised by native
// GoogleTest without any display/board present, and so the keyboard
// layout data (KeyboardLayout.h) stays fully separate from navigation
// logic, per the "don't hardcode the tree into rendering/logic" goal.
//
// Internal buffer representation: PolishFont5x7's single-byte codepage
// (see KeyboardLayout.h's top comment), not UTF-8 -- every character is
// exactly one byte, so cursor/deletion here is trivially per-character
// with no multi-byte splitting risk. Conversion to real UTF-8 happens
// only where it already did (DisplayDriver::translateBlocksToUTF8(),
// called by the editor's host screen when it hands off the finished
// text, exactly like the existing compose screens).
//
// Header-only, matching this directory's existing convention (Widgets.h,
// Nav.h) -- avoids adding a .cpp the native test envs' aggressive
// build_src_filter would need to know about.

#include "KeyboardLayout.h"
#include <helpers/ui/UIScreen.h>
#include <string.h>

enum class KbMode : uint8_t { LOWER, UPPER, DIGITS, PUNCT };
enum class KbPhase : uint8_t { NAVIGATING, CHAR_SELECTED, DIACRITIC_SELECT, MODE_SELECT, FINISH_CONFIRM };

class TextInputState {
public:
  static const int MAX_DEPTH = 4;   // deepest tree (punctuation) only ever pushes 3 -- one slot of headroom

  // FINISHED/CANCELLED are both terminal -- the host screen leaves the
  // editor either way -- but distinct, so there's no more guessing intent
  // from whether the buffer happens to be empty: a double-click of OK,
  // while sitting at the root of the tree (the main ABC/123/abc/?! menu --
  // see atRoot() below), exits into an explicit two-choice confirm screen
  // (FINISH_CONFIRM, below) instead of directly deciding. Deliberately
  // root-only: OK's double-click detection is only armed by the host
  // screen while atRoot() is true (see UIScreen::wantsOkDoubleClick()), so
  // every other OK press anywhere else in the UI stays instant.
  enum class Result { NONE, FINISHED, CANCELLED };

  // buf/buf_cap: caller-owned buffer (already-typed text kept null-terminated).
  // max_len: the smaller of buf_cap-1 and any additional application-level cap
  // (e.g. MSG_LOG_TEXT_LEN) -- defaults to "no extra cap beyond buf_cap itself".
  void reset(char* buf, int buf_cap, int max_len = 0x7FFFFFFF, const LocalizedCharacterMap* lang = &KB_LANG_POLISH) {
    _buf = buf;
    _buf_cap = buf_cap;
    _max_len = (max_len < buf_cap - 1) ? max_len : (buf_cap - 1);
    _len = 0;
    if (_buf_cap > 0) _buf[0] = 0;

    _lang = lang;
    _mode = KbMode::LOWER;
    _phase = KbPhase::NAVIGATING;
    _depth = 0;
    _selected_leaf = nullptr;
    _diacritic_entry = nullptr;
    _diacritic_choice = 0;
    _mode_choice_set = false;
    _finish_choice_set = false;
    _auto_cap_pending = true;   // first letter of a message is uppercase

    _node = modeRoot(_mode);
  }

  // Seeds the buffer with existing content -- e.g. RenameNodeScreen
  // prefilling the current node name -- so editing starts by appending
  // rather than from blank. Call after reset(). 'text' must already be in
  // this editor's internal representation (PolishFont5x7 codepage, not
  // UTF-8 -- the caller runs DisplayDriver::translateUTF8ToBlocks() on
  // whatever's stored first, same as displaying it anywhere else would).
  // Disables auto-capitalization for this session (there's already
  // content, so "first letter of the message" no longer applies).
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

  // Feed one already-debounced key code (KEY_UP/DOWN/LEFT/RIGHT/ENTER/
  // ENTER_LONG/CANCEL/CANCEL_LONG -- see UIScreen.h). Unrecognized codes
  // are ignored. Returns FINISHED/CANCELLED exactly once, when the user
  // confirms a choice on the FINISH_CONFIRM screen.
  Result handleKey(char key) {
    // Double-click OK, only at the root of the tree, exits into the
    // explicit "Save/Send" vs "Cancel" confirm screen -- ignored anywhere
    // else (the host screen only arms double-click detection while
    // atRoot() is true, so in practice this key shouldn't arrive
    // elsewhere, but guard anyway rather than trust the caller). Doesn't
    // touch _node/_depth/_selected_leaf/etc., so a short Back on the
    // confirm screen (below) can resume exactly where this was pressed
    // from.
    if (key == KEY_ENTER_DOUBLE) {
      if (!atRoot()) return Result::NONE;
      _phase_before_finish = _phase;
      _phase = KbPhase::FINISH_CONFIRM;
      _finish_choice_set = false;
      return Result::NONE;
    }

    int dir = -1;
    if (key == KEY_UP) dir = (int)KbDir::UP;
    else if (key == KEY_RIGHT) dir = (int)KbDir::RIGHT;
    else if (key == KEY_DOWN) dir = (int)KbDir::DOWN;
    else if (key == KEY_LEFT) dir = (int)KbDir::LEFT;

    switch (_phase) {
      case KbPhase::FINISH_CONFIRM: {
        // Up = Save/Send, Down = Cancel (exact wording is the host
        // screen's job, e.g. "Send" for compose vs "Save" for rename).
        if (dir == (int)KbDir::UP) { _finish_is_send = true; _finish_choice_set = true; }
        else if (dir == (int)KbDir::DOWN) { _finish_is_send = false; _finish_choice_set = true; }
        else if (key == KEY_ENTER) {
          if (_finish_choice_set) return _finish_is_send ? Result::FINISHED : Result::CANCELLED;
        } else if (key == KEY_CANCEL) {
          // Close the confirm screen, resuming exactly where double-OK
          // was pressed from -- _node/_selected_leaf/etc. were never
          // touched, so restoring _phase alone is enough (always NAVIGATING
          // depth 0 today, since that's the only way in, but kept generic).
          _phase = _phase_before_finish;
        }
        return Result::NONE;
      }

      case KbPhase::MODE_SELECT: {
        if (dir >= 0) { _mode_choice = kbModeMenuOrder()[dir]; _mode_choice_set = true; }
        else if (key == KEY_ENTER) {
          if (_mode_choice_set) gotoModeRoot(_mode_choice);   // also resets phase to NAVIGATING
        } else if (key == KEY_CANCEL) {
          _phase = KbPhase::NAVIGATING;   // close the menu, mode unchanged
          _mode_choice_set = false;
        }
        // KEY_ENTER_LONG: undefined by spec inside the mode menu -- ignored.
        return Result::NONE;
      }

      case KbPhase::DIACRITIC_SELECT: {
        if (dir == (int)KbDir::UP || dir == (int)KbDir::RIGHT || dir == (int)KbDir::DOWN) {
          char opts[KB_DIR_COUNT];
          diacriticOptionsForDisplay(opts);
          if (opts[dir] != 0) _diacritic_choice = opts[dir];
        } else if (key == KEY_ENTER) {
          if (_diacritic_choice != 0) {
            insertChar(_diacritic_choice, /*is_letter=*/true);
            gotoModeRoot(_mode);   // back to depth 0, ready for the next character
          }
        } else if (key == KEY_CANCEL) {
          // "close the diacritic selection without inserting anything" --
          // resume with the base letter still highlighted, not fully back
          // to the group level.
          _phase = KbPhase::CHAR_SELECTED;
          _diacritic_entry = nullptr;
          _diacritic_choice = 0;
        }
        return Result::NONE;
      }

      case KbPhase::CHAR_SELECTED: {
        if (dir >= 0) {
          // Re-evaluate against the parent node (_node itself -- never
          // changed while highlighting a leaf), so picking a different
          // direction switches the highlighted leaf directly, and picking
          // a direction that leads to an internal node (only possible at
          // a mixed root, e.g. the digit root) descends normally.
          const KbNode* child = _node->child[dir];
          if (!child) { /* empty direction -- no-op */ }
          else if (child->leaf_char != 0) {
            _selected_leaf = child;   // stays CHAR_SELECTED, just a different leaf
          } else {
            if (_depth < MAX_DEPTH) { _path[_depth++] = _node; _node = child; }
            _phase = KbPhase::NAVIGATING;
            _selected_leaf = nullptr;
          }
        } else if (key == KEY_ENTER) {
          bool is_letter = (_mode == KbMode::LOWER || _mode == KbMode::UPPER);
          insertChar(applyCase(_selected_leaf->leaf_char), is_letter);
          gotoModeRoot(_mode);
        } else if (key == KEY_ENTER_LONG) {
          const DiacriticEntry* de = (_mode == KbMode::LOWER || _mode == KbMode::UPPER) && _lang
                                        ? _lang->find(_selected_leaf->leaf_char) : nullptr;
          if (de && de->variant_count == 1) {
            insertChar(applyCase(de->variants[0]), /*is_letter=*/true);
            gotoModeRoot(_mode);
          } else if (de && de->variant_count > 1) {
            _diacritic_entry = de;
            _diacritic_choice = 0;
            _phase = KbPhase::DIACRITIC_SELECT;
          }
          // no diacritic entry for this base char -- no-op
        } else if (key == KEY_CANCEL) {
          // "final character level: return to the pair/group level" --
          // _node is already that level (unchanged since we entered
          // CHAR_SELECTED).
          _phase = KbPhase::NAVIGATING;
          _selected_leaf = nullptr;
        }
        return Result::NONE;
      }

      case KbPhase::NAVIGATING:
      default: {
        if (dir >= 0) {
          const KbNode* child = _node->child[dir];
          if (!child) { /* empty direction -- no-op, per spec */ }
          else if (child->leaf_char != 0) {
            _selected_leaf = child;
            _phase = KbPhase::CHAR_SELECTED;
          } else if (_depth < MAX_DEPTH) {
            _path[_depth++] = _node;
            _node = child;
          }
        } else if (key == KEY_ENTER) {
          if (_depth == 0) insertChar(' ', /*is_letter=*/false);   // "short OK at root inserts a space, in ALL modes"
          // mid-navigation (depth>0): undefined by spec -- no-op
        } else if (key == KEY_ENTER_LONG) {
          if (_depth == 0) {
            _phase = KbPhase::MODE_SELECT;
            _mode_choice_set = false;
          }
          // mid-navigation: undefined by spec -- no-op
        } else if (key == KEY_CANCEL) {
          if (_depth == 0) {
            // "root level: delete the character before the cursor"
            if (_len > 0) { _len--; _buf[_len] = 0; }
          } else {
            _node = _path[--_depth];   // pop one level -- generalizes the
                                        // spec's "final->group, group->root"
                                        // description to arbitrary tree depth
          }
        }
        return Result::NONE;
      }
    }
  }

  // --- introspection for rendering (screen-side; this class draws nothing) ---
  KbMode mode() const { return _mode; }
  KbPhase phase() const { return _phase; }
  const char* text() const { return _buf; }
  int textLen() const { return _len; }
  bool textFull() const { return _len >= _max_len; }

  // True at the main mode menu (NAVIGATING, depth 0) -- the screen showing
  // the ABC/123/abc/?! groups directly. Drives both whether the host
  // screen arms OK's double-click detection (see UIScreen::
  // wantsOkDoubleClick()) and whether KEY_ENTER_DOUBLE does anything here.
  bool atRoot() const { return _phase == KbPhase::NAVIGATING && _depth == 0; }

  // NAVIGATING: current node being walked (root of the active mode's tree,
  // or however deep the user has descended).
  const KbNode* currentNode() const { return _node; }

  // CHAR_SELECTED: true if 'dir' is the direction currently holding the
  // highlighted leaf (i.e. currentNode()->child[dir] == the selected
  // leaf) -- lets the screen highlight the right one of up to 4 sibling
  // options without this class needing to expose the raw leaf pointer.
  bool isSelectedDirection(int dir) const {
    return _phase == KbPhase::CHAR_SELECTED && _node->child[dir] == _selected_leaf;
  }

  // Case-applies any leaf's raw character for display (e.g. rendering all
  // 4 sibling options at once, only one of which is selectedCharForDisplay()).
  // Non-letter modes pass through unchanged, same as applyCase() always did.
  char caseAppliedChar(char raw) const { return applyCase(raw); }

  // CHAR_SELECTED: the base leaf currently highlighted, already case-applied
  // for display.
  char selectedCharForDisplay() const {
    if (!_selected_leaf) return 0;
    return applyCase(_selected_leaf->leaf_char);
  }

  // DIACRITIC_SELECT: up to KB_DIR_COUNT candidate chars (0 = unused
  // direction), already case-applied for display. Layout: Up/Right = the
  // language pack's variant(s); Down = the plain base letter (an explicit
  // "no accent after all" option); Left unused.
  void diacriticOptionsForDisplay(char out[KB_DIR_COUNT]) const {
    out[(int)KbDir::UP] = 0;
    out[(int)KbDir::RIGHT] = 0;
    out[(int)KbDir::DOWN] = 0;
    out[(int)KbDir::LEFT] = 0;
    if (!_diacritic_entry || !_selected_leaf) return;
    out[(int)KbDir::UP] = applyCase(_diacritic_entry->variants[0]);
    if (_diacritic_entry->variant_count > 1) out[(int)KbDir::RIGHT] = applyCase(_diacritic_entry->variants[1]);
    out[(int)KbDir::DOWN] = applyCase(_selected_leaf->leaf_char);   // explicit "no accent after all"
  }
  char diacriticHighlighted() const { return _diacritic_choice; }

  // FINISH_CONFIRM: which choice is currently highlighted (true = Save/
  // Send, false = Cancel), or false return if neither yet.
  bool finishChoiceHighlighted(bool& isSend) const {
    if (!_finish_choice_set) return false;
    isSend = _finish_is_send;
    return true;
  }

  // MODE_SELECT: which mode is currently highlighted (KbMode) via a
  // direction press, or false if none yet.
  bool modeChoiceHighlighted(KbMode& out) const {
    if (!_mode_choice_set) return false;
    out = _mode_choice;
    return true;
  }

  // True exactly once, if the most recent handleKey() call tried to
  // insert a character but the buffer was already at max_len/buf_cap --
  // "inserting a character at the maximum length must fail safely and
  // provide visual feedback" (the feedback itself is the host screen's
  // job, e.g. showAlert()). Reading it clears it.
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
  KbPhase _phase = KbPhase::NAVIGATING;

  const KbNode* _node = nullptr;               // current NAVIGATING position
  const KbNode* _path[MAX_DEPTH];              // ancestors, for Back
  int _depth = 0;

  const KbNode* _selected_leaf = nullptr;      // CHAR_SELECTED
  const DiacriticEntry* _diacritic_entry = nullptr;  // DIACRITIC_SELECT
  char _diacritic_choice = 0;                  // 0 = none highlighted yet
  bool _mode_choice_set = false;
  KbMode _mode_choice = KbMode::LOWER;

  KbPhase _phase_before_finish = KbPhase::NAVIGATING;   // FINISH_CONFIRM: what a short Back resumes into
  bool _finish_choice_set = false;
  bool _finish_is_send = false;

  bool _auto_cap_pending = true;               // first letter of a message is uppercase
  bool _insert_failed = false;                 // set by insertChar() on a full buffer

  // Up/Right/Down/Left -> mode, per explicit resolution of the spec's two
  // conflicting drafts (the later "mandatory" doc wins): ABC / 123 / abc / ?!
  static const KbMode* kbModeMenuOrder() {
    static const KbMode order[KB_DIR_COUNT] = { KbMode::UPPER, KbMode::DIGITS, KbMode::LOWER, KbMode::PUNCT };
    return order;
  }

  const KbNode* modeRoot(KbMode m) const {
    switch (m) {
      case KbMode::LOWER:
      case KbMode::UPPER:  return &KbLetters::root;
      case KbMode::DIGITS: return &KbDigits::root;
      case KbMode::PUNCT:  return &KbPunct::root;
    }
    return &KbLetters::root;
  }

  void gotoModeRoot(KbMode m) {
    _mode = m;
    _node = modeRoot(m);
    _depth = 0;
    _phase = KbPhase::NAVIGATING;
    _selected_leaf = nullptr;
    _diacritic_entry = nullptr;
    _diacritic_choice = 0;
    _mode_choice_set = false;
  }

  char applyCase(char c) const {
    // Digits/punctuation are case-invariant -- must pass through
    // unchanged. Without this guard, a still-pending auto-capitalize flag
    // (true by default until the first LETTER is ever typed) would wrongly
    // +1 a digit/symbol as if it were a lowercase Polish diacritic byte.
    if (_mode != KbMode::LOWER && _mode != KbMode::UPPER) return c;

    bool want_upper = (_mode == KbMode::UPPER) || _auto_cap_pending;
    if (c >= 'A' && c <= 'Z') {
      return want_upper ? c : (char)(c - 'A' + 'a');
    }
    // Polish diacritic byte, stored lowercase in KeyboardLayout.h -- +1 is
    // its paired uppercase codepoint (see PolishFont5x7.h's 0x80/0x81,
    // 0x82/0x83, ... layout).
    return want_upper ? (char)(c + 1) : c;
  }

  // is_letter: true only when 'c' came from the letters tree (as opposed
  // to the space short-OK inserts at root, which must NOT consume a
  // pending auto-capitalize -- a space isn't "the first letter").
  bool insertChar(char c, bool is_letter) {
    if (_len >= _max_len || _len + 1 >= _buf_cap) { _insert_failed = true; return false; }

    _buf[_len++] = c;
    _buf[_len] = 0;

    if (is_letter && (_mode == KbMode::LOWER || _mode == KbMode::UPPER)) {
      if (_auto_cap_pending) {
        _auto_cap_pending = false;
        _mode = KbMode::LOWER;   // "after inserting the letter, return to lowercase mode"
      }
    } else if (_mode == KbMode::PUNCT && (c == '.' || c == '!' || c == '?')) {
      _auto_cap_pending = true;   // first letter after . ! ? is uppercase
    }
    return true;
  }
};
