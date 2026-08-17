#include "UITask.h"
#include <helpers/TxtDataHelpers.h>
#include "../MyMesh.h"
#include "target.h"
#include "Nav.h"
#include "Widgets.h"
#include "Lang.h"
#include "RadioPresets.h"
#include <math.h>
#ifdef WIFI_SSID
  #include <WiFi.h>
#endif

#ifndef AUTO_OFF_MILLIS
  #define AUTO_OFF_MILLIS     15000   // 15 seconds
#endif
#define BOOT_SCREEN_MILLIS   3000   // 3 seconds

#ifdef PIN_STATUS_LED
#define LED_ON_MILLIS     20
#define LED_ON_MSG_MILLIS 200
#define LED_CYCLE_MILLIS  4000
#endif

#define LONG_PRESS_MILLIS   1200

#ifndef UI_RECENT_LIST_SIZE
  #define UI_RECENT_LIST_SIZE 4
#endif

static const char* pressLabel() {
#if UI_HAS_JOYSTICK
  return T(Str::PRESS_ENTER);
#else
  return T(Str::LONG_PRESS);
#endif
}

// The RTC (and every timestamp on the wire, in ACKs, in replay/dedup
// checks) stays true UTC -- see NodePrefs::tz_offset_minutes's comment.
// These are the only two places that offset is allowed to touch a
// timestamp: converting a UTC epoch to what the screen should show, and
// converting a wall-clock value the user just typed back to UTC before
// it's ever written to the RTC. Every on-screen DateTime goes through one
// of these, never raw epoch seconds.
static uint32_t utcToLocal(uint32_t utc, const NodePrefs* prefs) {
  return (uint32_t)((int64_t)utc + (int64_t)prefs->tz_offset_minutes * 60);
}
static uint32_t localToUtc(uint32_t local, const NodePrefs* prefs) {
  return (uint32_t)((int64_t)local - (int64_t)prefs->tz_offset_minutes * 60);
}

#include "icons.h"
#include "TextEntryScreen.h"
#include "TextInputState.h"
#include "T9InputState.h"

// Width any screen's own top-right corner content (a page counter, a mode
// tag, ...) needs to stay clear of, now that the battery indicator is
// drawn centrally on top of every screen (see renderBatteryIndicator()
// further down). Icon + cap + margin only -- the muted-buzzer icon that
// used to sit a further 9px to the left of the battery icon (needing a
// wider 29px gutter to clear) was removed from the UI entirely (2026-07-18,
// Alex asked for it gone everywhere). The mute *feature* itself
// (toggleBuzzer(), NodePrefs::buzzer_quiet) is unaffected -- only this
// visual indicator is gone, so the gutter shrinks back to icon-only width.
static const int BATTERY_GUTTER_WIDTH = 22;

// ---------------------------------------------------------------------
// HierarchicalTextEditorScreen -- the four-direction joystick text editor.
// All layout/tree data lives in KeyboardLayout.h; all navigation state
// lives in TextInputState (unit-tested headless in
// test/test_ui_handheld/test_keyboard.cpp) -- this class only turns that
// state into pixels and wires physical key codes into it.
//
// One shared instance is reused for every text-entry need in this UI
// (renaming this node, adding a hashtag channel, composing a channel/
// contact message) instead of one near-duplicate FormScreen+
// TextFieldWidget-based screen per use -- each entry point
// (UITask::gotoRenameNode() etc.) configures it via reset()/setChannelIdx()/
// setRecipient() then pushes it; this screen's own finish() dispatches on
// _purpose for the per-use save/send logic once the user leaves (double-
// click OK at the root menu).
//
// Internal buffer (TextInputState's _buf) is PolishFont5x7's codepage, not
// UTF-8 -- see KeyboardLayout.h's top comment -- so it prints directly with
// no transcoding; conversion only happens at the edges: incoming prefill
// text (already UTF-8, e.g. NodePrefs::node_name) is decoded via the
// existing translateUTF8ToBlocks() before seeding, and the finished text is
// re-encoded via translateBlocksToUTF8() before it's used for anything
// that needs real UTF-8 (saving, hashing, sending) -- exactly the same
// boundary the earlier compose screens already established.
class HierarchicalTextEditorScreen : public TextEntryScreen {
public:
  static const int BUF_CAP = 160;   // matches MSG_LOG_TEXT_LEN, the largest of the four uses

  HierarchicalTextEditorScreen(NavStack* nav, UITask* task, NodePrefs* prefs)
    : _nav(nav), _task(task), _prefs(prefs) {}

  // prefill_utf8: existing text to start from (real UTF-8, e.g. straight
  // from NodePrefs::node_name), or nullptr/"" for blank.
  void reset(Purpose purpose, const char* prefill_utf8, int max_len) override {
    _purpose = purpose;
    int cap = max_len < BUF_CAP ? max_len + 1 : BUF_CAP;
    if (cap > BUF_CAP) cap = BUF_CAP;
    _state.reset(_buf, cap, max_len);
    if (prefill_utf8 && prefill_utf8[0]) {
      char decoded[BUF_CAP];
      display.translateUTF8ToBlocks(decoded, prefill_utf8, sizeof(decoded));
      _state.seedText(decoded);
    }
  }
  void setChannelIdx(uint8_t idx) override { _channel_idx = idx; }
  void setRecipient(const ContactInfo& c) override { _recipient = c; }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);

    // Text area + mode/lang status, sharing the top row (spec: "if the
    // existing UI has a language indicator, show the mode next to it").
    char modeTag[16];
#ifdef LANG_PL
    const char* langTag = "PL";
#else
    const char* langTag = "EN";
#endif
    Str modeStr = _state.mode() == KbMode::UPPER ? Str::MODE_UPPER
                : _state.mode() == KbMode::DIGITS ? Str::MODE_DIGITS
                : _state.mode() == KbMode::PUNCT ? Str::MODE_PUNCT
                : Str::MODE_LOWER;
    snprintf(modeTag, sizeof(modeTag), "%s %s", langTag, T(modeStr));
    display.setColor(UIColor::primary_txt);
    display.drawTextRightAlign(display.width() - BATTERY_GUTTER_WIDTH, 0, modeTag);

    // Show the tail of the typed text (it only ever grows at the end),
    // so newly-typed characters near the end stay visible once the line
    // is too long to show from the start. text() is ALREADY PolishFont5x7
    // codepage-native (see this class's top comment) -- printed directly,
    // NOT through translateUTF8ToBlocks() (that expects real UTF-8 input;
    // running our own codepage bytes through it would corrupt them, since
    // 0x80-0x91 aren't valid UTF-8 lead bytes).
    //
    // The buffer may contain real '\n' bytes now (KeyboardLayout.h's
    // cNewline) -- printing one directly here would jump this single-line
    // preview to a second line via Adafruit_GFX's own '\n' handling, so
    // build an escaped copy (each '\n' -> the two visible chars '\','n')
    // just for this preview; the underlying buffer keeps the raw '\n'.
    char previewBuf[BUF_CAP * 2];
    {
      const char* raw = _state.text();
      size_t oi = 0;
      for (size_t ri = 0; raw[ri] != 0 && oi + 2 < sizeof(previewBuf); ri++) {
        if (raw[ri] == '\n') { previewBuf[oi++] = '\\'; previewBuf[oi++] = 'n'; }
        else previewBuf[oi++] = raw[ri];
      }
      previewBuf[oi] = 0;
    }
    const char* text = previewBuf;
    int total = (int)strlen(text);
    int textAreaWidth = display.width() - BATTERY_GUTTER_WIDTH - display.getTextWidth(modeTag) - 4;
    int start = total;
    while (start > 0 && display.getTextWidth(text + start - 1) <= textAreaWidth) start--;
    display.setColor(UIColor::primary_txt);
    display.setCursor(0, 0);
    display.print(text + start);
    display.setColor(UIColor::secondary_txt);
    display.print("_");   // cursor -- insertion is always at the end

    display.drawRect(0, 11, display.width(), 1);

    // Directional options, in their physical positions.
    char up[8], right[8], down[8], left[8];
    bool upHl, rightHl, downHl, leftHl;
    computeDirLabel((int)KbDir::UP, up, sizeof(up), upHl);
    computeDirLabel((int)KbDir::RIGHT, right, sizeof(right), rightHl);
    computeDirLabel((int)KbDir::DOWN, down, sizeof(down), downHl);
    computeDirLabel((int)KbDir::LEFT, left, sizeof(left), leftHl);

    drawDirOption(display, display.width() / 2, 16, up, upHl, true);
    drawDirOption(display, display.width() / 2, 46, down, downHl, true);
    drawDirOption(display, 2, 31, left, leftHl, false);
    drawDirOption(display, display.width() - 2, 31, right, rightHl, false);

    // Bottom status hint -- what OK/Back do right now. Printed in the
    // compact font (see DisplayDriver::setCompactFont()) instead of this
    // screen's normal font -- PolishFont5x7/the classic font are both too
    // wide to fit "hold=mode" alongside the rest on one 128px row; the
    // compact font's ~4px advance leaves plenty of room.
    const char* hint;
    switch (_state.phase()) {
      case KbPhase::CHAR_SELECTED:    hint = "OK=insert  long=accent"; break;
      case KbPhase::DIACRITIC_SELECT: hint = "OK=insert  Back=cancel"; break;
      case KbPhase::MODE_SELECT:      hint = "OK=switch  Back=cancel"; break;
      case KbPhase::FINISH_CONFIRM:   hint = "pick, then OK"; break;
      // hold=mode only applies at root -- long-OK is a no-op mid-navigation
      // (see TextInputState::handleKey()'s NAVIGATING case).
      default: hint = _state.atRoot() ? "OK=space  2x=finish  hold=mode" : "OK=space"; break;
    }
    // Inverted (light bar, dark text) -- same technique as every other
    // "active" element in this UI (ListMenuScreen's selected row,
    // drawDirOption()'s highlighted branch above): fill light, then draw
    // text in DARK so it "cuts out" of the bar.
    display.setColor(UIColor::primary_txt);
    display.fillRect(0, 56, display.width(), display.height() - 56);
    display.setColor(UIColor::window_bkg);
    // y=63 (the screen's last row), not 56 -- unlike PolishFont5x7 (authored
    // with yOffset=0 specifically to fake top-left-origin positioning), the
    // compact font is a normal baseline-anchored GFXfont: setCursor(x,y)
    // here means "y is the text baseline", and its glyphs extend upward from
    // there (as much as 5px for the plain-ASCII hint text printed here) but
    // never *below* the baseline, so anchoring at the last row draws
    // entirely inside the bar above with no clipping.
    display.setCompactFont(true);
    display.setCursor(0, 63);
    display.print(hint);
    display.setCompactFont(false);   // restore before returning -- 'display' is shared by every other screen

    return 150;   // fast enough to feel responsive; no animation needs faster
  }

  bool handleInput(char c) override {
    auto result = _state.handleKey(c);
    if (_state.consumeTextFullFlag()) _task->showAlert(T(Str::TEXT_FULL), 1000);
    if (result == TextInputState::Result::FINISHED) finish();
    else if (result == TextInputState::Result::CANCELLED) _nav->pop();
    return true;
  }

  // Only true while sitting at the root mode menu -- see TextInputState::
  // atRoot() and KEY_ENTER_DOUBLE's comment in UIScreen.h for why this is
  // scoped rather than armed for this screen's whole lifetime.
  bool wantsOkDoubleClick() const override { return _state.atRoot(); }

private:
  // Fills 'out' with what to show in direction 'dir' at the current
  // phase, and whether it should render highlighted -- keeps the render()
  // body itself free of phase-specific branching per direction.
  void computeDirLabel(int dir, char* out, size_t outsz, bool& highlighted) {
    out[0] = 0;
    highlighted = false;

    switch (_state.phase()) {
      case KbPhase::FINISH_CONFIRM: {
        // Up = Save/Send (wording depends on _purpose), Down = Cancel;
        // Left/Right unused -- matches TextInputState's own Up/Down mapping.
        if (dir == (int)KbDir::UP) strncpy(out, finishActionLabel(), outsz - 1);
        else if (dir == (int)KbDir::DOWN) strncpy(out, "Cancel", outsz - 1);
        else return;
        out[outsz - 1] = 0;
        bool isSend;
        if (_state.finishChoiceHighlighted(isSend)) {
          highlighted = (isSend && dir == (int)KbDir::UP) || (!isSend && dir == (int)KbDir::DOWN);
        }
        break;
      }
      case KbPhase::MODE_SELECT: {
        static const Str kLabels[KB_DIR_COUNT] = { Str::MODE_UPPER, Str::MODE_DIGITS, Str::MODE_LOWER, Str::MODE_PUNCT };
        static const KbMode kModes[KB_DIR_COUNT] = { KbMode::UPPER, KbMode::DIGITS, KbMode::LOWER, KbMode::PUNCT };
        strncpy(out, T(kLabels[dir]), outsz - 1); out[outsz - 1] = 0;
        KbMode hl;
        highlighted = _state.modeChoiceHighlighted(hl) && hl == kModes[dir];
        break;
      }
      case KbPhase::DIACRITIC_SELECT: {
        char opts[KB_DIR_COUNT];
        _state.diacriticOptionsForDisplay(opts);
        if (opts[dir] != 0) { out[0] = opts[dir]; out[1] = 0; }
        highlighted = (opts[dir] != 0 && opts[dir] == _state.diacriticHighlighted());
        break;
      }
      case KbPhase::NAVIGATING:
      case KbPhase::CHAR_SELECTED:
      default: {
        const KbNode* child = _state.currentNode()->child[dir];
        if (child) {
          if (child->leaf_char != 0) {
            char ch = _state.caseAppliedChar(child->leaf_char);
            if (ch == '\n') {
              // Printing the raw byte here would jump this direction-hint
              // slot to the next display line (see the preview-line
              // comment in render()) -- show a visible placeholder instead.
              strncpy(out, "NL", outsz - 1); out[outsz - 1] = 0;
            } else {
              out[0] = ch;
              out[1] = 0;
            }
          } else {
            strncpy(out, child->label ? child->label : "", outsz - 1);
            out[outsz - 1] = 0;
          }
        }
        highlighted = _state.isSelectedDirection(dir);
        break;
      }
    }
  }

  void drawDirOption(DisplayDriver& display, int x, int y, const char* text, bool highlighted, bool centered) {
    if (text[0] == 0) return;   // empty direction -- nothing to show, per spec
    display.setColor(highlighted ? UIColor::primary_txt : UIColor::primary_txt);
    if (highlighted) {
      int w = display.getTextWidth(text);
      int hx = centered ? x - w / 2 : (x > display.width() / 2 ? x - w : x);
      display.fillRect(hx - 1, y - 1, w + 2, 10);
      display.setColor(UIColor::window_bkg);
      display.setCursor(hx, y);
      display.print(text);
    } else if (centered) {
      display.drawTextCentered(x, y, text);
    } else if (x > display.width() / 2) {
      display.drawTextRightAlign(x, y, text);
    } else {
      display.drawTextLeftAlign(x, y, text);
    }
  }

  // Only reachable via the FINISH_CONFIRM screen's "Save/Send" choice now
  // (see TextInputState::Result), so an empty buffer here means the user
  // explicitly chose to send/save nothing -- alert and resume editing
  // (reusing FINISH_CONFIRM's own short-Back "close, resume where I was"
  // handling), matching the existing compose screens' established
  // "alert and stay" convention for an empty send attempt, rather than
  // silently treating it as Cancel.
  void finish() {
    if (_state.textLen() == 0) {
      Str alert = (_purpose == Purpose::RENAME_NODE) ? Str::ENTER_A_NAME
                : (_purpose == Purpose::ADD_HASHTAG_CHANNEL) ? Str::ENTER_A_NAME
                : Str::ENTER_A_MESSAGE;
      _task->showAlert(T(alert), 1200);
      _state.handleKey(KEY_CANCEL);   // close the confirm screen, resume editing
      return;
    }

    char utf8[BUF_CAP * 2];
    display.translateBlocksToUTF8(utf8, _state.text(), sizeof(utf8));

    switch (_purpose) {
      case Purpose::RENAME_NODE:             doRename(utf8); break;
      case Purpose::ADD_HASHTAG_CHANNEL:      doAddHashtag(utf8); break;
      case Purpose::COMPOSE_CHANNEL_MESSAGE:  doComposeChannel(utf8); break;
      case Purpose::COMPOSE_CONTACT_MESSAGE:  doComposeContact(utf8); break;
    }
  }

  const char* finishActionLabel() const {
    switch (_purpose) {
      case Purpose::RENAME_NODE:            return "Save";
      case Purpose::ADD_HASHTAG_CHANNEL:     return "Add";
      case Purpose::COMPOSE_CHANNEL_MESSAGE:
      case Purpose::COMPOSE_CONTACT_MESSAGE:
      default:                               return "Send";
    }
  }

  void doRename(const char* utf8_name) {
    strncpy(_prefs->node_name, utf8_name, sizeof(_prefs->node_name) - 1);
    _prefs->node_name[sizeof(_prefs->node_name) - 1] = 0;
    the_mesh.savePrefs();
    _nav->pop();
  }

  void doAddHashtag(const char* utf8_tag) {
    // Leading '#' stripping: the mandatory punctuation set includes '#'
    // (unlike the old ASCII_ONLY TextFieldWidget's charset, which never
    // offered it at all), so a user typing "#test" is now a real,
    // reachable case, not just defensive padding -- strip ALL leading
    // '#'s before re-adding exactly one, since stripping only one would
    // silently reinterpret "##test" as "#test".
    const char* tag = utf8_tag;
    while (*tag == '#') tag++;
    if (*tag == 0) { _task->showAlert(T(Str::ENTER_A_NAME), 1200); return; }

    char full_name[32];
    int full_len = snprintf(full_name, sizeof(full_name), "#%s", tag);
    if (full_len >= (int)sizeof(full_name)) {
      // Reject, don't truncate -- a truncated name would hash differently
      // than what the user actually typed, silently diverging from what
      // any other MeshCore client hashing the full name would compute.
      _task->showAlert(T(Str::NAME_TOO_LONG), 1200);
      return;
    }

    uint8_t secret[32];
    memset(secret, 0, sizeof(secret));
    mesh::Utils::sha256(secret, 16, (const uint8_t*)full_name, strlen(full_name));

    for (int idx = 0; idx < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails existing;
      if (!the_mesh.getChannel(idx, existing) || existing.name[0] == 0) continue;
      if (strcmp(existing.name, full_name) == 0 ||
          memcmp(existing.channel.secret, secret, sizeof(secret)) == 0) {
        _task->showAlert(T(Str::ALREADY_JOINED), 1200);
        return;
      }
    }

    int freeIdx = -1;
    for (int idx = 0; idx < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails tmp;
      if (the_mesh.getChannel(idx, tmp) && tmp.name[0] == 0) { freeIdx = idx; break; }
    }
    if (freeIdx < 0) { _task->showAlert(T(Str::CHANNELS_FULL), 1200); return; }

    ChannelDetails details;
    memset(&details, 0, sizeof(details));
    strncpy(details.name, full_name, sizeof(details.name) - 1);
    memcpy(details.channel.secret, secret, sizeof(details.channel.secret));

    if (the_mesh.setChannelAndSave(freeIdx, details) == MyMesh::SetChannelResult::OK) {
      _task->showAlert(T(Str::CHANNEL_ADDED), 1000);
      _nav->pop();
    } else {
      _task->showAlert(T(Str::SAVE_FAILED), 1200);
    }
  }

  void doComposeChannel(const char* utf8_text) {
    if (the_mesh.sendChannelMessage(_channel_idx, utf8_text)) {
      _task->showAlert(T(Str::MESSAGE_SENT), 1000);
      _nav->pop();
    } else {
      _task->showAlert(T(Str::SEND_FAILED), 1200);
      // stay on this screen -- the typed text is still there, so the
      // operator can retry without retyping it.
    }
  }

  void doComposeContact(const char* utf8_text) {
    if (the_mesh.sendContactMessage(_recipient, utf8_text)) {
      _task->showAlert(T(Str::MESSAGE_SENT), 1000);
      _nav->pop();
    } else {
      _task->showAlert(T(Str::SEND_FAILED), 1200);
    }
  }

  NavStack* _nav;
  UITask* _task;
  NodePrefs* _prefs;
  Purpose _purpose = Purpose::RENAME_NODE;
  uint8_t _channel_idx = 0;
  ContactInfo _recipient;
  char _buf[BUF_CAP];
  TextInputState _state;
};

// ---------------------------------------------------------------------
// T9GridTextEditorScreen -- the QWERTY-grid joystick text editor. Second
// implementation of TextEntryScreen, alongside HierarchicalTextEditorScreen
// above; UITask::activeTextEditor() picks between the two per
// NodePrefs::keyboard_style_t9 (see the "Keyboard" row in ToolsScreen).
//
// All grid/character data lives in T9Layout.h; all navigation state lives
// in T9InputState (unit-tested headless in
// test/test_ui_handheld/test_t9_keyboard.cpp) -- this class only turns
// that state into pixels, mirroring HierarchicalTextEditorScreen's own
// split and, deliberately, much of its rendering vocabulary (mode tag,
// tail-truncated preview line, compact-font hint bar) so the two editors
// read as siblings rather than unrelated screens.
//
// finish()/doRename()/doAddHashtagChannel()/doComposeChannel()/
// doComposeContact() are intentionally duplicated from
// HierarchicalTextEditorScreen rather than factored into a shared base --
// small, and keeps each editor's save/send behavior independently
// readable and independently changeable.
class T9GridTextEditorScreen : public TextEntryScreen {
public:
  static const int BUF_CAP = 160;   // matches MSG_LOG_TEXT_LEN, same as the hierarchical editor

  T9GridTextEditorScreen(NavStack* nav, UITask* task, NodePrefs* prefs)
    : _nav(nav), _task(task), _prefs(prefs) {}

  void reset(Purpose purpose, const char* prefill_utf8, int max_len) override {
    _purpose = purpose;
    int cap = max_len < BUF_CAP ? max_len + 1 : BUF_CAP;
    if (cap > BUF_CAP) cap = BUF_CAP;
    _state.reset(_buf, cap, max_len);
    if (prefill_utf8 && prefill_utf8[0]) {
      char decoded[BUF_CAP];
      display.translateUTF8ToBlocks(decoded, prefill_utf8, sizeof(decoded));
      _state.seedText(decoded);
    }
  }
  void setChannelIdx(uint8_t idx) override { _channel_idx = idx; }
  void setRecipient(const ContactInfo& c) override { _recipient = c; }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);

    char modeTag[16];
#ifdef LANG_PL
    const char* langTag = "PL";
#else
    const char* langTag = "EN";
#endif
    Str modeStr = _state.mode() == KbMode::UPPER ? Str::MODE_UPPER
                : _state.mode() == KbMode::DIGITS ? Str::MODE_DIGITS
                : _state.mode() == KbMode::PUNCT ? Str::MODE_PUNCT
                : Str::MODE_LOWER;
    snprintf(modeTag, sizeof(modeTag), "%s %s", langTag, T(modeStr));
    display.setColor(UIColor::primary_txt);
    display.drawTextRightAlign(display.width() - BATTERY_GUTTER_WIDTH, 0, modeTag);

    // Tail-truncated preview + escaped-newline handling, identical
    // technique to HierarchicalTextEditorScreen::render() (see its comment).
    char previewBuf[BUF_CAP * 2];
    {
      const char* raw = _state.text();
      size_t oi = 0;
      for (size_t ri = 0; raw[ri] != 0 && oi + 2 < sizeof(previewBuf); ri++) {
        if (raw[ri] == '\n') { previewBuf[oi++] = '\\'; previewBuf[oi++] = 'n'; }
        else previewBuf[oi++] = raw[ri];
      }
      previewBuf[oi] = 0;
    }
    const char* text = previewBuf;
    int total = (int)strlen(text);
    int textAreaWidth = display.width() - BATTERY_GUTTER_WIDTH - display.getTextWidth(modeTag) - 4;
    int start = total;
    while (start > 0 && display.getTextWidth(text + start - 1) <= textAreaWidth) start--;
    display.setColor(UIColor::primary_txt);
    display.setCursor(0, 0);
    display.print(text + start);
    display.setColor(UIColor::secondary_txt);
    display.print("_");

    display.drawRect(0, 11, display.width(), 1);

    switch (_state.phase()) {
      case T9Phase::DIACRITIC_SELECT: drawDiacriticOverlay(display); break;
      case T9Phase::MODE_SELECT:      drawModeMenu(display); break;
      case T9Phase::FINISH_CONFIRM:   drawFinishConfirm(display); break;
      case T9Phase::NAVIGATING:
      default:                        drawGrid(display); break;
    }

    const char* hint;
    switch (_state.phase()) {
      case T9Phase::DIACRITIC_SELECT: hint = "L/U prev R/D next OK=ins"; break;
      case T9Phase::MODE_SELECT:      hint = "OK=switch  Back=cancel"; break;
      case T9Phase::FINISH_CONFIRM:   hint = "pick, then OK"; break;
      default:                        hint = "OK=ins hold=accent Back/2x=finish"; break;
    }
    display.setColor(UIColor::primary_txt);
    display.fillRect(0, 56, display.width(), display.height() - 56);
    display.setColor(UIColor::window_bkg);
    display.setCompactFont(true);
    display.setCursor(0, 63);
    display.print(hint);
    display.setCompactFont(false);

    return 150;
  }

  bool handleInput(char c) override {
    auto result = _state.handleKey(c);
    if (_state.consumeTextFullFlag()) _task->showAlert(T(Str::TEXT_FULL), 1000);
    if (result == T9InputState::Result::FINISHED) finish();
    else if (result == T9InputState::Result::CANCELLED) _nav->pop();
    return true;
  }

  // NAVIGATING is this editor's only "root"-equivalent position (a grid
  // has no depth to be partway into), so double-click OK is armed there
  // and only there -- same scoping idea as HierarchicalTextEditorScreen's
  // atRoot(), just always true outside the three sub-phases.
  bool wantsOkDoubleClick() const override { return _state.phase() == T9Phase::NAVIGATING; }

private:
  void drawGrid(DisplayDriver& display) {
    int cellW = display.width() / T9_COLS;
    int gridTop = 13;
    int cellH = (56 - gridTop) / T9_ROWS;
    for (int r = 0; r < T9_ROWS; r++) {
      for (int c = 0; c < T9_COLS; c++) {
        bool isBackspace = _state.cellIsBackspace(r, c);
        char ch = _state.cellChar(r, c);
        if (ch == 0 && !isBackspace) continue;
        int x = c * cellW, y = gridTop + r * cellH;
        bool sel = (r == _state.gridRow() && c == _state.gridCol());
        display.setColor(sel ? UIColor::window_bkg : UIColor::primary_txt);
        if (sel) {
          display.setColor(UIColor::primary_txt);
          display.fillRect(x, y, cellW - 1, cellH - 1);
          display.setColor(UIColor::window_bkg);
        }
        if (isBackspace) {
          display.drawTextCentered(x + cellW / 2, y + 1, "<-");
        } else {
          char buf[2] = { (char)(ch == ' ' ? '_' : ch), 0 };
          display.drawTextCentered(x + cellW / 2, y + 1, buf);
        }

        // Small dot in the cell's bottom-right corner marks letters that
        // have a Polish accent reachable via long-press ENTER -- otherwise
        // that gesture is invisible/undiscoverable. Drawn in whichever
        // color is already active (contrasts correctly whether or not
        // this cell is the selected/inverted one).
        if (_state.cellHasAccent(r, c)) {
          display.fillRect(x + cellW - 3, y + cellH - 3, 2, 2);
        }
      }
    }
  }

  void drawDiacriticOverlay(DisplayDriver& display) {
    char buf[2] = { _state.diacriticHighlighted(), 0 };
    int cx = display.width() / 2, cy = 28;
    display.setColor(UIColor::primary_txt);
    int w = display.getTextWidth(buf);
    display.fillRect(cx - w / 2 - 5, cy - 7, w + 10, 16);
    display.setColor(UIColor::window_bkg);
    display.drawTextCentered(cx, cy - 3, buf);
  }

  void drawModeMenu(DisplayDriver& display) {
    static const Str kLabels[KB_DIR_COUNT] = { Str::MODE_UPPER, Str::MODE_DIGITS, Str::MODE_LOWER, Str::MODE_PUNCT };
    static const KbMode kModes[KB_DIR_COUNT] = { KbMode::UPPER, KbMode::DIGITS, KbMode::LOWER, KbMode::PUNCT };
    KbMode hl; bool have_hl = _state.modeChoiceHighlighted(hl);
    drawDirLabel(display, display.width() / 2, 16, T(kLabels[0]), have_hl && hl == kModes[0], true);   // Up = ABC
    drawDirLabel(display, display.width() - 2, 31, T(kLabels[1]), have_hl && hl == kModes[1], false);  // Right = 123
    drawDirLabel(display, display.width() / 2, 46, T(kLabels[2]), have_hl && hl == kModes[2], true);   // Down = abc
    drawDirLabel(display, 2, 31, T(kLabels[3]), have_hl && hl == kModes[3], false);                    // Left = ?!
  }

  void drawFinishConfirm(DisplayDriver& display) {
    bool isSend, have = _state.finishChoiceHighlighted(isSend);
    drawDirLabel(display, display.width() / 2, 16, finishActionLabel(), have && isSend, true);
    drawDirLabel(display, display.width() / 2, 46, "Cancel", have && !isSend, true);
  }

  // Same visual technique as HierarchicalTextEditorScreen::drawDirOption()
  // -- inverted (light bar, dark text) when highlighted, deliberately
  // duplicated rather than shared (small, keeps each screen self-contained).
  void drawDirLabel(DisplayDriver& display, int x, int y, const char* text, bool highlighted, bool centered) {
    if (!text || text[0] == 0) return;
    display.setColor(UIColor::primary_txt);
    if (highlighted) {
      int w = display.getTextWidth(text);
      int hx = centered ? x - w / 2 : (x > display.width() / 2 ? x - w : x);
      display.fillRect(hx - 1, y - 1, w + 2, 10);
      display.setColor(UIColor::window_bkg);
      display.setCursor(hx, y);
      display.print(text);
    } else if (centered) {
      display.drawTextCentered(x, y, text);
    } else if (x > display.width() / 2) {
      display.drawTextRightAlign(x, y, text);
    } else {
      display.drawTextLeftAlign(x, y, text);
    }
  }

  // finish()/doRename()/doAddHashtag()/doComposeChannel()/doComposeContact()/
  // finishActionLabel() below are intentionally identical in behavior to
  // HierarchicalTextEditorScreen's own (see its comments for the full
  // rationale on each) -- only _state's type and this class's own _buf differ.
  void finish() {
    if (_state.textLen() == 0) {
      Str alert = (_purpose == Purpose::RENAME_NODE) ? Str::ENTER_A_NAME
                : (_purpose == Purpose::ADD_HASHTAG_CHANNEL) ? Str::ENTER_A_NAME
                : Str::ENTER_A_MESSAGE;
      _task->showAlert(T(alert), 1200);
      _state.handleKey(KEY_CANCEL);
      return;
    }

    char utf8[BUF_CAP * 2];
    display.translateBlocksToUTF8(utf8, _state.text(), sizeof(utf8));

    switch (_purpose) {
      case Purpose::RENAME_NODE:             doRename(utf8); break;
      case Purpose::ADD_HASHTAG_CHANNEL:      doAddHashtag(utf8); break;
      case Purpose::COMPOSE_CHANNEL_MESSAGE:  doComposeChannel(utf8); break;
      case Purpose::COMPOSE_CONTACT_MESSAGE:  doComposeContact(utf8); break;
    }
  }

  const char* finishActionLabel() const {
    switch (_purpose) {
      case Purpose::RENAME_NODE:            return "Save";
      case Purpose::ADD_HASHTAG_CHANNEL:     return "Add";
      case Purpose::COMPOSE_CHANNEL_MESSAGE:
      case Purpose::COMPOSE_CONTACT_MESSAGE:
      default:                               return "Send";
    }
  }

  void doRename(const char* utf8_name) {
    strncpy(_prefs->node_name, utf8_name, sizeof(_prefs->node_name) - 1);
    _prefs->node_name[sizeof(_prefs->node_name) - 1] = 0;
    the_mesh.savePrefs();
    _nav->pop();
  }

  void doAddHashtag(const char* utf8_tag) {
    const char* tag = utf8_tag;
    while (*tag == '#') tag++;
    if (*tag == 0) { _task->showAlert(T(Str::ENTER_A_NAME), 1200); return; }

    char full_name[32];
    int full_len = snprintf(full_name, sizeof(full_name), "#%s", tag);
    if (full_len >= (int)sizeof(full_name)) {
      _task->showAlert(T(Str::NAME_TOO_LONG), 1200);
      return;
    }

    uint8_t secret[32];
    memset(secret, 0, sizeof(secret));
    mesh::Utils::sha256(secret, 16, (const uint8_t*)full_name, strlen(full_name));

    for (int idx = 0; idx < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails existing;
      if (!the_mesh.getChannel(idx, existing) || existing.name[0] == 0) continue;
      if (strcmp(existing.name, full_name) == 0 ||
          memcmp(existing.channel.secret, secret, sizeof(secret)) == 0) {
        _task->showAlert(T(Str::ALREADY_JOINED), 1200);
        return;
      }
    }

    int freeIdx = -1;
    for (int idx = 0; idx < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails tmp;
      if (the_mesh.getChannel(idx, tmp) && tmp.name[0] == 0) { freeIdx = idx; break; }
    }
    if (freeIdx < 0) { _task->showAlert(T(Str::CHANNELS_FULL), 1200); return; }

    ChannelDetails details;
    memset(&details, 0, sizeof(details));
    strncpy(details.name, full_name, sizeof(details.name) - 1);
    memcpy(details.channel.secret, secret, sizeof(details.channel.secret));

    if (the_mesh.setChannelAndSave(freeIdx, details) == MyMesh::SetChannelResult::OK) {
      _task->showAlert(T(Str::CHANNEL_ADDED), 1000);
      _nav->pop();
    } else {
      _task->showAlert(T(Str::SAVE_FAILED), 1200);
    }
  }

  void doComposeChannel(const char* utf8_text) {
    if (the_mesh.sendChannelMessage(_channel_idx, utf8_text)) {
      _task->showAlert(T(Str::MESSAGE_SENT), 1000);
      _nav->pop();
    } else {
      _task->showAlert(T(Str::SEND_FAILED), 1200);
    }
  }

  void doComposeContact(const char* utf8_text) {
    if (the_mesh.sendContactMessage(_recipient, utf8_text)) {
      _task->showAlert(T(Str::MESSAGE_SENT), 1000);
      _nav->pop();
    } else {
      _task->showAlert(T(Str::SEND_FAILED), 1200);
    }
  }

  NavStack* _nav;
  UITask* _task;
  NodePrefs* _prefs;
  Purpose _purpose = Purpose::RENAME_NODE;
  uint8_t _channel_idx = 0;
  ContactInfo _recipient;
  char _buf[BUF_CAP];
  T9InputState _state;
};

class SplashScreen : public UIScreen {
  UITask* _task;
  unsigned long dismiss_after;
  char _version_info[12];

public:
  SplashScreen(UITask* task) : _task(task) {
    // strip off dash and commit hash by changing dash to null terminator
    // e.g: v1.2.3-abcdef -> v1.2.3
    const char *ver = FIRMWARE_VERSION;
    const char *dash = strchr(ver, '-');

    int len = dash ? dash - ver : strlen(ver);
    if (len >= sizeof(_version_info)) len = sizeof(_version_info) - 1;
    memcpy(_version_info, ver, len);
    _version_info[len] = 0;

    dismiss_after = millis() + BOOT_SCREEN_MILLIS;
  }

  int render(DisplayDriver& display) override {
    // meshcore logo
    display.setColor(UIColor::corp_blue);
    int logoWidth = 128;
    display.drawXbm((display.width() - logoWidth) / 2, 3, meshcore_logo, logoWidth, 13);

    // meshcore website
    const char* website = "https://meshcore.io";
    display.setColor(UIColor::primary_txt);
    display.setTextSize(1);
    uint16_t websiteWidth = display.getTextWidth(website);
    display.setCursor((display.width() - websiteWidth) / 2, 22);
    display.print(website);

    // version info
    display.setColor(UIColor::primary_txt);
    display.setTextSize(1);
    display.drawTextCentered(display.width()/2, 35, _version_info);

    display.setTextSize(1);
    display.drawTextCentered(display.width()/2, 48, FIRMWARE_BUILD_DATE);

    return 1000;
  }

  void poll() override {
    if (millis() >= dismiss_after) {
      _task->gotoHomeScreen();
    }
  }
};

// Draws one side of a binary Apply/Cancel-style choice, centered at cx,
// inverted (light bg, dark text) when highlighted -- shared by
// RadioApplyConfirmScreen and TimeScreen's inline confirm, both of which
// lay the two choices out side by side on one row (cx = each choice's own
// horizontal center), navigated with Left/Right.
static void drawChoice(DisplayDriver& display, int cx, int y, const char* label, bool highlighted) {
  int w = display.getTextWidth(label);
  if (highlighted) {
    display.setColor(UIColor::primary_txt);
    display.fillRect(cx - w / 2 - 3, y - 1, w + 6, 10);
    display.setColor(UIColor::window_bkg);
  } else {
    display.setColor(UIColor::primary_txt);
  }
  display.drawTextCentered(cx, y, label);
}

// Battery gauge, top-right corner -- drawn centrally on top of every
// screen's render() (see UITask::loop()), so every screen gets it "for
// free" without each one needing its own call. Smaller than the original
// hand-rolled version (16x8, was 24x10) -- the bigger size looked oversized
// for how little information it actually conveys.
static void renderBatteryIndicator(DisplayDriver& display, uint16_t batteryMilliVolts) {
  // Convert millivolts to percentage
#ifndef BATT_MIN_MILLIVOLTS
  #define BATT_MIN_MILLIVOLTS 3000
#endif
#ifndef BATT_MAX_MILLIVOLTS
  #define BATT_MAX_MILLIVOLTS 4200
#endif
  const int minMilliVolts = BATT_MIN_MILLIVOLTS;
  const int maxMilliVolts = BATT_MAX_MILLIVOLTS;
  int batteryPercentage = ((batteryMilliVolts - minMilliVolts) * 100) / (maxMilliVolts - minMilliVolts);
  if (batteryPercentage < 0) batteryPercentage = 0; // Clamp to 0%
  if (batteryPercentage > 100) batteryPercentage = 100; // Clamp to 100%

  // battery icon
  int iconWidth = 16;
  int iconHeight = 8;
  int iconX = display.width() - iconWidth - 4; // Position the icon near the top-right corner
  int iconY = 1;
  display.setColor(UIColor::primary_txt);

  // battery outline
  display.drawRect(iconX, iconY, iconWidth, iconHeight);

  // battery "cap"
  display.fillRect(iconX + iconWidth, iconY + (iconHeight / 4), 2, iconHeight / 2);

  // fill the battery based on the percentage
  int fillWidth = (batteryPercentage * (iconWidth - 4)) / 100;
  display.fillRect(iconX + 2, iconY + 2, fillWidth, iconHeight - 4);
}

class HomeScreen : public UIScreen {
public:
  enum HomePage {
    FIRST,
    // RADIO used to be a page here -- it's now its own dedicated screen
    // (RadioScreen, see below), same as Contacts/Channels got their own
    // screens instead of being HomeScreen pages.
    BLUETOOTH,
    ADVERT,
#if ENV_INCLUDE_GPS == 1
    GPS,
#endif
#if UI_SENSORS_PAGE == 1
    SENSORS,
#endif
    SHUTDOWN,
    Count    // keep as last
  };

  void setPage(uint8_t p) { _page = p % HomePage::Count; }

private:
  UITask* _task;
  mesh::RTCClock* _rtc;
  SensorManager* _sensors;
  NodePrefs* _node_prefs;
  uint8_t _page;
  bool _shutdown_init;

  CayenneLPP sensors_lpp;
  int sensors_nb = 0;
  bool sensors_scroll = false;
  int sensors_scroll_offset = 0;
  int next_sensors_refresh = 0;

  void refresh_sensors() {
    if (millis() > next_sensors_refresh) {
      sensors_lpp.reset();
      sensors_nb = 0;
      sensors_lpp.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
      sensors.querySensors(0xFF, sensors_lpp);
      LPPReader reader (sensors_lpp.getBuffer(), sensors_lpp.getSize());
      uint8_t channel, type;
      while(reader.readHeader(channel, type)) {
        reader.skipData(type);
        sensors_nb ++;
      }
      sensors_scroll = sensors_nb > UI_RECENT_LIST_SIZE;
#if AUTO_OFF_MILLIS > 0
      next_sensors_refresh = millis() + 5000; // refresh sensor values every 5 sec
#else
      next_sensors_refresh = millis() + 60000; // refresh sensor values every 1 min
#endif
    }
  }

public:
  HomeScreen(UITask* task, mesh::RTCClock* rtc, SensorManager* sensors, NodePrefs* node_prefs)
     : _task(task), _rtc(rtc), _sensors(sensors), _node_prefs(node_prefs), _page(0),
       _shutdown_init(false), sensors_lpp(200) {  }

  void poll() override {
    if (_shutdown_init && !_task->isButtonPressed()) {  // must wait for USR button to be released
      _task->shutdown();
    }
  }

  int render(DisplayDriver& display) override {
    char tmp[80];
    // node name
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
    char filtered_name[sizeof(_node_prefs->node_name)];
    display.translateUTF8ToBlocks(filtered_name, _node_prefs->node_name, sizeof(filtered_name));
    display.setCursor(0, 0);
    display.print(filtered_name);

    // battery indicator is drawn centrally now, on top of every screen's
    // render() -- see UITask::loop().

    if (_page == HomePage::FIRST) {
      display.setColor(UIColor::secondary_txt);
      display.setTextSize(2);
      sprintf(tmp, "MSG: %d", _task->getMsgCount());
      display.drawTextCentered(display.width() / 2, 20, tmp);

      #ifdef WIFI_SSID
        IPAddress ip = WiFi.localIP();
        snprintf(tmp, sizeof(tmp), "IP: %d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
        display.setTextSize(1);
        display.drawTextCentered(display.width() / 2, 54, tmp);
      #endif
      if (_task->hasConnection()) {
        display.setColor(UIColor::primary_txt);
        display.setTextSize(1);
        display.drawTextCentered(display.width() / 2, 43, T(Str::CONNECTED));

      } else if (the_mesh.getBLEPin() != 0) { // BT pin
        display.setColor(UIColor::warning_txt);
        display.setTextSize(2);
        sprintf(tmp, "Pin:%d", the_mesh.getBLEPin());
        display.drawTextCentered(display.width() / 2, 43, tmp);
      }
    } else if (_page == HomePage::BLUETOOTH) {
      display.setColor(UIColor::primary_txt);
      display.drawXbm((display.width() - 32) / 2, 18,
          _task->isBluetoothEnabled() ? bluetooth_on : bluetooth_off,
          32, 32);
      display.setTextSize(1);
      snprintf(tmp, sizeof(tmp), "%s%s", T(Str::TOGGLE_PREFIX), pressLabel());
      display.drawTextCentered(display.width() / 2, 64 - 11, tmp);
    } else if (_page == HomePage::ADVERT) {
      display.setColor(UIColor::primary_txt);
      display.drawXbm((display.width() - 32) / 2, 18, advert_icon, 32, 32);
      snprintf(tmp, sizeof(tmp), "%s%s", T(Str::ADVERT_PREFIX), pressLabel());
      display.drawTextCentered(display.width() / 2, 64 - 11, tmp);
#if ENV_INCLUDE_GPS == 1
    } else if (_page == HomePage::GPS) {
      LocationProvider* nmea = sensors.getLocationProvider();
      char buf[50];
      int y = 18;
      bool gps_state = _task->getGPSState();
#ifdef PIN_GPS_SWITCH
      bool hw_gps_state = digitalRead(PIN_GPS_SWITCH);
      if (gps_state != hw_gps_state) {
        strcpy(buf, gps_state ? T(Str::GPS_OFF_HW) : T(Str::GPS_OFF_SW));
      } else {
        strcpy(buf, gps_state ? T(Str::GPS_ON) : T(Str::GPS_OFF));
      }
#else
      strcpy(buf, gps_state ? T(Str::GPS_ON) : T(Str::GPS_OFF));
#endif
      display.drawTextLeftAlign(0, y, buf);
      if (nmea == NULL) {
        y = y + 12;
        display.drawTextLeftAlign(0, y, T(Str::GPS_NO_ACCESS));
      } else {
        strcpy(buf, nmea->isValid() ? T(Str::GPS_FIX) : T(Str::GPS_NO_FIX));
        display.drawTextRightAlign(display.width()-1, y, buf);
        y = y + 12;
        display.drawTextLeftAlign(0, y, T(Str::GPS_SAT));
        sprintf(buf, "%d", nmea->satellitesCount());
        display.drawTextRightAlign(display.width()-1, y, buf);
        y = y + 12;
        display.drawTextLeftAlign(0, y, T(Str::GPS_POS));
        sprintf(buf, "%.4f %.4f",
          nmea->getLatitude()/1000000., nmea->getLongitude()/1000000.);
        display.drawTextRightAlign(display.width()-1, y, buf);
        y = y + 12;
        display.drawTextLeftAlign(0, y, T(Str::GPS_ALT));
        sprintf(buf, "%.2f", nmea->getAltitude()/1000.);
        display.drawTextRightAlign(display.width()-1, y, buf);
        y = y + 12;
      }
#endif
#if UI_SENSORS_PAGE == 1
    } else if (_page == HomePage::SENSORS) {
      int y = 18;
      refresh_sensors();
      char buf[30];
      char name[30];
      LPPReader r(sensors_lpp.getBuffer(), sensors_lpp.getSize());

      for (int i = 0; i < sensors_scroll_offset; i++) {
        uint8_t channel, type;
        r.readHeader(channel, type);
        r.skipData(type);
      }

      for (int i = 0; i < (sensors_scroll?UI_RECENT_LIST_SIZE:sensors_nb); i++) {
        uint8_t channel, type;
        if (!r.readHeader(channel, type)) { // reached end, reset
          r.reset();
          r.readHeader(channel, type);
        }

        display.setCursor(0, y);
        float v;
        switch (type) {
          case LPP_GPS: // GPS
            float lat, lon, alt;
            r.readGPS(lat, lon, alt);
            strcpy(name, T(Str::SENSOR_GPS)); sprintf(buf, "%.4f %.4f", lat, lon);
            break;
          case LPP_VOLTAGE:
            r.readVoltage(v);
            strcpy(name, T(Str::SENSOR_VOLTAGE)); sprintf(buf, "%6.2f", v);
            break;
          case LPP_CURRENT:
            r.readCurrent(v);
            strcpy(name, T(Str::SENSOR_CURRENT)); sprintf(buf, "%.3f", v);
            break;
          case LPP_TEMPERATURE:
            r.readTemperature(v);
            strcpy(name, T(Str::SENSOR_TEMPERATURE)); sprintf(buf, "%.2f", v);
            break;
          case LPP_RELATIVE_HUMIDITY:
            r.readRelativeHumidity(v);
            strcpy(name, T(Str::SENSOR_HUMIDITY)); sprintf(buf, "%.2f", v);
            break;
          case LPP_BAROMETRIC_PRESSURE:
            r.readPressure(v);
            strcpy(name, T(Str::SENSOR_PRESSURE)); sprintf(buf, "%.2f", v);
            break;
          case LPP_ALTITUDE:
            r.readAltitude(v);
            strcpy(name, T(Str::SENSOR_ALTITUDE)); sprintf(buf, "%.0f", v);
            break;
          case LPP_POWER:
            r.readPower(v);
            strcpy(name, T(Str::SENSOR_POWER)); sprintf(buf, "%6.2f", v);
            break;
          default:
            r.skipData(type);
            strcpy(name, T(Str::SENSOR_UNKNOWN)); sprintf(buf, "");
        }
        display.setCursor(0, y);
        display.print(name);
        display.setCursor(
          display.width()-display.getTextWidth(buf)-1, y
        );
        display.print(buf);
        y = y + 12;
      }
      if (sensors_scroll) sensors_scroll_offset = (sensors_scroll_offset+1)%sensors_nb;
      else sensors_scroll_offset = 0;
#endif
    } else if (_page == HomePage::SHUTDOWN) {
      display.setColor(UIColor::primary_txt);
      display.setTextSize(1);
      if (_shutdown_init) {
        display.drawTextCentered(display.width() / 2, 34, T(Str::HIBERNATING));
      } else {
        display.drawXbm((display.width() - 32) / 2, 18, power_icon, 32, 32);
        snprintf(tmp, sizeof(tmp), "%s%s", T(Str::HIBERNATE_PREFIX), pressLabel());
        display.drawTextCentered(display.width() / 2, 64 - 11, tmp);
      }
    }
    return 5000;   // next render after 5000 ms
  }

  bool handleInput(char c) override {
    if (c == KEY_CANCEL || c == KEY_LEFT) {   // back to the main vertical menu
      _task->gotoMenuScreen();
      return true;
    }
    if (c == KEY_ENTER && _page == HomePage::BLUETOOTH) {
      if (_task->isBluetoothEnabled()) {  // toggle Bluetooth on/off
        _task->disableBluetooth();
      } else {
        _task->enableBluetooth();
      }
      return true;
    }
    if (c == KEY_ENTER && _page == HomePage::ADVERT) {
      _task->notify(UIEventType::ack);
      if (the_mesh.advert()) {
        _task->showAlert(T(Str::ADVERT_SENT), 1000);
      } else {
        _task->showAlert(T(Str::ADVERT_FAILED), 1000);
      }
      return true;
    }
#if ENV_INCLUDE_GPS == 1
    if (c == KEY_ENTER && _page == HomePage::GPS) {
      _task->toggleGPS();
      return true;
    }
#endif
#if UI_SENSORS_PAGE == 1
    if (c == KEY_ENTER && _page == HomePage::SENSORS) {
      _task->toggleGPS();
      next_sensors_refresh=0;
      return true;
    }
#endif
    if (c == KEY_ENTER && _page == HomePage::SHUTDOWN) {
      _shutdown_init = true;  // need to wait for button to be released
      return true;
    }
    return false;
  }
};

// Read-only landing page for Radio -- current FQ/SF/BW/CR/TX + noise floor,
// same values/layout the old HomePage::RADIO page showed. OK descends into
// _menu (a 2-item ListMenuScreen: Quick setup / Advanced, wired up in
// UITask::begin()); Back returns to the main menu via NavStack, same as
// Contacts/Channels.
class RadioScreen : public UIScreen {
public:
  RadioScreen(NavStack* nav, NodePrefs* prefs, UIScreen* menu) : _nav(nav), _prefs(prefs), _menu(menu) {}

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::MENU_RADIO));
    display.drawRect(0, 11, display.width(), 1);

    char tmp[40];
    display.setColor(UIColor::primary_txt);
    display.setCursor(0, 16);
    sprintf(tmp, "FQ: %06.3f   SF: %d", _prefs->freq, _prefs->sf);
    display.print(tmp);

    display.setCursor(0, 27);
    sprintf(tmp, "BW: %03.2f     CR: %d", _prefs->bw, _prefs->cr);
    display.print(tmp);

    display.setCursor(0, 38);
    sprintf(tmp, "TX: %ddBm", _prefs->tx_power_dbm);
    display.print(tmp);

    display.setCursor(0, 49);
    sprintf(tmp, "Noise floor: %d", radio_driver.getNoiseFloor());
    display.print(tmp);

    // Inverted compact hint bar -- same convention as HierarchicalTextEditorScreen.
    display.setColor(UIColor::primary_txt);
    display.fillRect(0, 56, display.width(), display.height() - 56);
    display.setColor(UIColor::window_bkg);
    display.setCompactFont(true);
    display.setCursor(0, 63);
    display.print("OK=configure  Back=menu");
    display.setCompactFont(false);

    return 2000;
  }

  bool handleInput(char c) override {
    if (c == KEY_ENTER) { _nav->push(_menu); return true; }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  NavStack* _nav;
  NodePrefs* _prefs;
  UIScreen* _menu;
};

// Applies one of RadioPresets.h's fixed presets after an explicit Apply/
// Cancel confirm -- nothing highlighted until a direction is pressed
// (mirrors TextInputState's FINISH_CONFIRM), so OK can't apply anything
// before a deliberate pick. stage() is called by UITask::gotoRadioConfirmPreset()
// right before this screen is pushed.
class RadioApplyConfirmScreen : public UIScreen {
public:
  RadioApplyConfirmScreen(NavStack* nav, UITask* task, NodePrefs* prefs) : _nav(nav), _task(task), _prefs(prefs) {}

  void stage(const char* name, float freq, float bw, uint8_t sf, uint8_t cr) {
    _name = name; _freq = freq; _bw = bw; _sf = sf; _cr = cr;
    _choice_set = false;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::RADIO_APPLY_PRESET));
    display.drawRect(0, 11, display.width(), 1);

    display.setColor(UIColor::primary_txt);
    display.setCursor(0, 14);
    display.print(_name);

    char tmp[32];
    display.setCursor(0, 26);
    snprintf(tmp, sizeof(tmp), "FQ:%.3f  SF:%d", _freq, _sf);
    display.print(tmp);
    display.setCursor(0, 37);
    snprintf(tmp, sizeof(tmp), "BW:%.2f  CR:%d", _bw, _cr);
    display.print(tmp);

    // Apply/Cancel side by side on one row, Left=Apply / Right=Cancel
    // (was two stacked rows navigated Up/Down).
    drawChoice(display, display.width() / 4, 51, T(Str::RADIO_APPLY), _choice_set && _choice_apply);
    drawChoice(display, (display.width() * 3) / 4, 51, T(Str::ACTION_CANCEL), _choice_set && !_choice_apply);

    return 200;
  }

  bool handleInput(char c) override {
    if (c == KEY_LEFT)  { _choice_set = true; _choice_apply = true;  return true; }
    if (c == KEY_RIGHT) { _choice_set = true; _choice_apply = false; return true; }
    if (c == KEY_ENTER) {
      if (!_choice_set) return true;   // nothing picked yet -- no-op, same guard as FINISH_CONFIRM
      if (_choice_apply) {
        _prefs->freq = _freq;
        _prefs->bw = _bw;
        _prefs->sf = _sf;
        _prefs->cr = _cr;
        radio_driver.setParams(_freq, _bw, _sf, _cr);
        the_mesh.savePrefs();
        _task->showAlert(T(Str::RADIO_APPLIED), 1000);
      }
      return _nav->pop();
    }
    if (c == KEY_CANCEL) return _nav->pop();   // Back always cancels without applying
    return false;
  }

private:
  NavStack* _nav;
  UITask* _task;
  NodePrefs* _prefs;
  const char* _name = "";
  float _freq = 0, _bw = 0;
  uint8_t _sf = 0, _cr = 0;
  bool _choice_set = false, _choice_apply = false;
};

// Standard SX126x LoRa bandwidths (kHz) -- BW is edited by cycling through
// this fixed set, not free numeric entry, since the radio only actually
// supports these discrete values (unlike FQ/SF/CR/TX, which are simple
// bounded integers/steps). Kept as (value, label) pairs rather than
// formatting the float at render time, so cosmetic rounding (e.g. 31.25
// under "%.1f") can't turn a real value into a misleading label.
struct RadioBwOption { float khz; const char* label; };
static const RadioBwOption RADIO_BW_OPTIONS[] = {
  { 7.8f,   "7.8"   }, { 10.4f,  "10.4" }, { 15.6f,  "15.6" }, { 20.8f, "20.8" },
  { 31.25f, "31.25" }, { 41.7f,  "41.7" }, { 62.5f,  "62.5" },
  { 125.0f, "125"   }, { 250.0f, "250"  }, { 500.0f, "500"  },
};
static const int RADIO_BW_OPTIONS_COUNT = sizeof(RADIO_BW_OPTIONS) / sizeof(RADIO_BW_OPTIONS[0]);

static int radioClosestBwIndex(float khz) {
  int best = 0;
  float bestDiff = 1e9f;
  for (int i = 0; i < RADIO_BW_OPTIONS_COUNT; i++) {
    float diff = fabsf(RADIO_BW_OPTIONS[i].khz - khz);
    if (diff < bestDiff) { bestDiff = diff; best = i; }
  }
  return best;
}

// Manual per-field radio setup: FQ / SF / BW / CR / TX / HASH (path hash
// size), each its own row in a scrolling list (mirrors ContactListScreen's
// VISIBLE_ROWS/scrollToSel() convention). OK on a row stages its current
// value into _pending_f/_pending_i and enters "editing" mode for just that
// row; Up/Down then adjusts the staged value (clamped, never wraps -- these
// are bounded numeric ranges, not a cyclic menu); OK applies it to
// radio_driver/NodePrefs and leaves editing mode; Back while editing
// discards the staged value instead (the live radio is untouched either
// way until an edit is actually confirmed); Back while not editing exits
// to the Radio menu via NavStack.
class RadioAdvancedScreen : public UIScreen {
public:
  // 3, not 4 -- at ROW_H=12 starting from y=14, a 4th row would span
  // y=50-62, overlapping the inverted hint bar at y=56-64.
  static const int VISIBLE_ROWS = 3;
  static const int ROW_H = 12;
  static const int FIELD_COUNT = 6;
  enum Field { F_FQ, F_SF, F_BW, F_CR, F_TX, F_PATH };

  RadioAdvancedScreen(NavStack* nav, NodePrefs* prefs) : _nav(nav), _prefs(prefs) {}

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::RADIO_ADVANCED));
    display.drawRect(0, 11, display.width(), 1);

    scrollToSel();
    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= FIELD_COUNT) break;
      int y = 14 + vi * ROW_H;

      if (idx == _sel) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(UIColor::window_bkg);
      } else {
        display.setColor(UIColor::primary_txt);
      }
      display.setCursor(6, y + 2);
      display.print(fieldLabel((Field)idx));

      char valbuf[20];
      formatValue((Field)idx, valbuf, sizeof(valbuf));
      if (idx == _sel && _editing) {
        char bracketed[24];
        snprintf(bracketed, sizeof(bracketed), "[%s]", valbuf);
        display.drawTextRightAlign(display.width() - 4, y + 2, bracketed);
      } else {
        display.drawTextRightAlign(display.width() - 4, y + 2, valbuf);
      }
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < FIELD_COUNT) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }

    display.setColor(UIColor::primary_txt);
    display.fillRect(0, 56, display.width(), display.height() - 56);
    display.setColor(UIColor::window_bkg);
    display.setCompactFont(true);
    display.setCursor(0, 63);
    display.print(_editing ? "U/D=adjust  OK=apply  Back=cancel" : "OK=edit  Back=exit");
    display.setCompactFont(false);

    return 150;
  }

  bool handleInput(char c) override {
    if (_editing) {
      if (c == KEY_UP)   { adjust((Field)_sel, +1); return true; }
      if (c == KEY_DOWN) { adjust((Field)_sel, -1); return true; }
      if (c == KEY_ENTER) { apply((Field)_sel); _editing = false; return true; }
      if (c == KEY_CANCEL) { _editing = false; return true; }   // discard -- radio untouched
      return false;
    }
    if (c == KEY_UP)   { _sel = (_sel + FIELD_COUNT - 1) % FIELD_COUNT; return true; }
    if (c == KEY_DOWN) { _sel = (_sel + 1) % FIELD_COUNT; return true; }
    if (c == KEY_ENTER) { beginEdit((Field)_sel); _editing = true; return true; }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  void scrollToSel() {
    if (_sel < _top) _top = _sel;
    if (_sel >= _top + VISIBLE_ROWS) _top = _sel - (VISIBLE_ROWS - 1);
  }

  static const char* fieldLabel(Field f) {
    switch (f) {
      case F_FQ:   return "FQ";
      case F_SF:   return "SF";
      case F_BW:   return "BW";
      case F_CR:   return "CR";
      case F_TX:   return "TX";
      case F_PATH: return "HASH";
    }
    return "?";
  }

  void formatValue(Field f, char* out, size_t outsz) {
    bool editingThis = _editing && _sel == (int)f;
    switch (f) {
      case F_FQ:   snprintf(out, outsz, "%.3f", editingThis ? _pending_f : _prefs->freq); break;
      case F_SF:   snprintf(out, outsz, "%d", editingThis ? _pending_i : _prefs->sf); break;
      case F_BW:   snprintf(out, outsz, "%s", RADIO_BW_OPTIONS[editingThis ? _pending_i : radioClosestBwIndex(_prefs->bw)].label); break;
      case F_CR:   snprintf(out, outsz, "%d", editingThis ? _pending_i : _prefs->cr); break;
      case F_TX:   snprintf(out, outsz, "%ddBm", editingThis ? _pending_i : _prefs->tx_power_dbm); break;
      case F_PATH: snprintf(out, outsz, "%dB", (editingThis ? _pending_i : _prefs->path_hash_mode) + 1); break;
    }
  }

  void beginEdit(Field f) {
    switch (f) {
      case F_FQ:   _pending_f = _prefs->freq; break;
      case F_SF:   _pending_i = _prefs->sf; break;
      case F_BW:   _pending_i = radioClosestBwIndex(_prefs->bw); break;
      case F_CR:   _pending_i = _prefs->cr; break;
      case F_TX:   _pending_i = _prefs->tx_power_dbm; break;
      case F_PATH: _pending_i = _prefs->path_hash_mode; break;
    }
  }

  void adjust(Field f, int dir) {
    switch (f) {
      case F_FQ:
        _pending_f += dir * 0.025f;
        if (_pending_f < 150.0f) _pending_f = 150.0f;
        if (_pending_f > 2500.0f) _pending_f = 2500.0f;
        break;
      case F_SF:
        _pending_i += dir;
        if (_pending_i < 5) _pending_i = 5;
        if (_pending_i > 12) _pending_i = 12;
        break;
      case F_BW:
        _pending_i += dir;
        if (_pending_i < 0) _pending_i = 0;
        if (_pending_i >= RADIO_BW_OPTIONS_COUNT) _pending_i = RADIO_BW_OPTIONS_COUNT - 1;
        break;
      case F_CR:
        _pending_i += dir;
        if (_pending_i < 5) _pending_i = 5;
        if (_pending_i > 8) _pending_i = 8;
        break;
      case F_TX:
        _pending_i += dir;
        if (_pending_i < -9) _pending_i = -9;
        if (_pending_i > MAX_LORA_TX_POWER) _pending_i = MAX_LORA_TX_POWER;
        break;
      case F_PATH:
        _pending_i += dir;
        if (_pending_i < 0) _pending_i = 0;
        if (_pending_i > 2) _pending_i = 2;
        break;
    }
  }

  void apply(Field f) {
    switch (f) {
      case F_FQ:
        _prefs->freq = _pending_f;
        radio_driver.setParams(_prefs->freq, _prefs->bw, _prefs->sf, _prefs->cr);
        break;
      case F_SF:
        _prefs->sf = (uint8_t)_pending_i;
        radio_driver.setParams(_prefs->freq, _prefs->bw, _prefs->sf, _prefs->cr);
        break;
      case F_BW:
        _prefs->bw = RADIO_BW_OPTIONS[_pending_i].khz;
        radio_driver.setParams(_prefs->freq, _prefs->bw, _prefs->sf, _prefs->cr);
        break;
      case F_CR:
        _prefs->cr = (uint8_t)_pending_i;
        radio_driver.setParams(_prefs->freq, _prefs->bw, _prefs->sf, _prefs->cr);
        break;
      case F_TX:
        _prefs->tx_power_dbm = (int8_t)_pending_i;
        radio_driver.setTxPower(_prefs->tx_power_dbm);
        break;
      case F_PATH:
        _prefs->path_hash_mode = (uint8_t)_pending_i;   // packet/routing encoding only -- no radio_driver call
        break;
    }
    the_mesh.savePrefs();
  }

  NavStack* _nav;
  NodePrefs* _prefs;
  int _sel = 0, _top = 0;
  bool _editing = false;
  float _pending_f = 0;
  int _pending_i = 0;
};

// Lets you view and manually set the device's real-time clock. reload()
// re-stages Year/Month/Day/Hour/Min/Sec from the live RTC every time the
// screen is entered (see UITask::gotoTimeScreen()), so edits always start
// from "now", not a stale previous visit.
//
// The 6 fields are staged locally (_year.._sec) the whole time you're on
// this screen -- OK on a row just moves the local value, it never touches
// rtc_clock. That's deliberate: unlike Radio's Advanced fields (each one
// independently meaningful to the live radio on its own), a clock reading
// only means something as all 6 fields together, so there's nothing
// sensible to "apply" until every field is as you want it. A double-click
// of OK (only offered while not mid-edit -- see wantsOkDoubleClick())
// opens an inline Apply/Cancel confirm, Left/Right same as
// RadioApplyConfirmScreen, which is the one moment the real RTC actually
// gets written (rtc_clock.setCurrentTime()).
//
// Unlike Radio, this screen bypasses NavStack (same as the older Bluetooth/
// Advert/GPS pages) -- there's no submenu tree under it, just one screen.
class TimeScreen : public UIScreen {
public:
  static const int FIELD_COUNT = 6;
  // 3, not 4 -- see RadioAdvancedScreen's identical comment: a 4th row at
  // ROW_H=12 from y=14 would overlap the inverted hint bar at y=56.
  static const int VISIBLE_ROWS = 3;
  static const int ROW_H = 12;
  enum Field { F_YEAR, F_MONTH, F_DAY, F_HOUR, F_MIN, F_SEC };

  TimeScreen(UITask* task, mesh::RTCClock* rtc, NodePrefs* prefs) : _task(task), _rtc(rtc), _prefs(prefs) {}

  // Every field here is the LOCAL wall-clock value (UTC + tz_offset_minutes)
  // -- apply() below converts back to UTC before it ever reaches the RTC.
  void reload() {
    DateTime now(utcToLocal(_rtc->getCurrentTime(), _prefs));
    _year = now.year(); _month = now.month(); _day = now.day();
    _hour = now.hour(); _min = now.minute(); _sec = now.second();
    _sel = 0; _top = 0;
    _editing = false;
    _confirming = false;
  }

  bool wantsOkDoubleClick() const override { return !_editing && !_confirming; }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::MENU_TIME));
    display.drawRect(0, 11, display.width(), 1);

    if (_confirming) {
      char tmp[24];
      display.setColor(UIColor::primary_txt);
      display.setCursor(0, 16);
      snprintf(tmp, sizeof(tmp), "%04d-%02d-%02d", _year, _month, _day);
      display.print(tmp);
      display.setCursor(0, 27);
      snprintf(tmp, sizeof(tmp), "%02d:%02d:%02d", _hour, _min, _sec);
      display.print(tmp);

      drawChoice(display, display.width() / 4, 45, T(Str::RADIO_APPLY), _confirm_choice_set && _confirm_apply);
      drawChoice(display, (display.width() * 3) / 4, 45, T(Str::ACTION_CANCEL), _confirm_choice_set && !_confirm_apply);

      display.setColor(UIColor::primary_txt);
      display.fillRect(0, 56, display.width(), display.height() - 56);
      display.setColor(UIColor::window_bkg);
      display.setCompactFont(true);
      display.setCursor(0, 63);
      display.print("L/R pick  OK=confirm  Back=cancel");
      display.setCompactFont(false);
      return 200;
    }

    scrollToSel();
    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= FIELD_COUNT) break;
      int y = 14 + vi * ROW_H;

      if (idx == _sel) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(UIColor::window_bkg);
      } else {
        display.setColor(UIColor::primary_txt);
      }
      display.setCursor(6, y + 2);
      display.print(fieldLabel((Field)idx));

      char valbuf[8];
      formatValue((Field)idx, valbuf, sizeof(valbuf));
      if (idx == _sel && _editing) {
        char bracketed[12];
        snprintf(bracketed, sizeof(bracketed), "[%s]", valbuf);
        display.drawTextRightAlign(display.width() - 4, y + 2, bracketed);
      } else {
        display.drawTextRightAlign(display.width() - 4, y + 2, valbuf);
      }
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < FIELD_COUNT) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }

    display.setColor(UIColor::primary_txt);
    display.fillRect(0, 56, display.width(), display.height() - 56);
    display.setColor(UIColor::window_bkg);
    display.setCompactFont(true);
    display.setCursor(0, 63);
    display.print(_editing ? "U/D=adjust  OK/Back=done" : "OK=edit  2xOK=save  Back=exit");
    display.setCompactFont(false);

    return 200;
  }

  bool handleInput(char c) override {
    if (_confirming) {
      if (c == KEY_LEFT)  { _confirm_choice_set = true; _confirm_apply = true;  return true; }
      if (c == KEY_RIGHT) { _confirm_choice_set = true; _confirm_apply = false; return true; }
      if (c == KEY_ENTER) {
        if (!_confirm_choice_set) return true;   // nothing picked yet -- no-op
        if (_confirm_apply) {
          DateTime dt(_year, _month, _day, _hour, _min, _sec);
          _rtc->setCurrentTime(localToUtc(dt.unixtime(), _prefs));
        }
        _confirming = false;
        return true;
      }
      if (c == KEY_CANCEL) { _confirming = false; return true; }   // close confirm, resume editing list
      return false;
    }

    if (_editing) {
      if (c == KEY_UP)   { adjust((Field)_sel, +1); return true; }
      if (c == KEY_DOWN) { adjust((Field)_sel, -1); return true; }
      // Nothing to "cancel" here -- adjust() only ever touches the local
      // staged fields, never rtc_clock, so OK and Back both just stop
      // editing this one field.
      if (c == KEY_ENTER || c == KEY_CANCEL) { _editing = false; return true; }
      return false;
    }

    if (c == KEY_UP)   { _sel = (_sel + FIELD_COUNT - 1) % FIELD_COUNT; return true; }
    if (c == KEY_DOWN) { _sel = (_sel + 1) % FIELD_COUNT; return true; }
    if (c == KEY_ENTER) { _editing = true; return true; }
    if (c == KEY_ENTER_DOUBLE) { _confirming = true; _confirm_choice_set = false; return true; }
    if (c == KEY_CANCEL) { _task->gotoMenuScreen(); return true; }
    return false;
  }

private:
  void scrollToSel() {
    if (_sel < _top) _top = _sel;
    if (_sel >= _top + VISIBLE_ROWS) _top = _sel - (VISIBLE_ROWS - 1);
  }

  static const char* fieldLabel(Field f) {
    switch (f) {
      case F_YEAR:  return "Year";
      case F_MONTH: return "Month";
      case F_DAY:   return "Day";
      case F_HOUR:  return "Hour";
      case F_MIN:   return "Min";
      case F_SEC:   return "Sec";
    }
    return "?";
  }

  void formatValue(Field f, char* out, size_t outsz) {
    switch (f) {
      case F_YEAR:  snprintf(out, outsz, "%d", _year); break;
      case F_MONTH: snprintf(out, outsz, "%02d", _month); break;
      case F_DAY:   snprintf(out, outsz, "%02d", _day); break;
      case F_HOUR:  snprintf(out, outsz, "%02d", _hour); break;
      case F_MIN:   snprintf(out, outsz, "%02d", _min); break;
      case F_SEC:   snprintf(out, outsz, "%02d", _sec); break;
    }
  }

  // Year clamps (no sane wraparound target); Month/Day/Hour/Min/Sec wrap,
  // which feels more natural for a clock than clamping at the ends. Day
  // wraps 1-31 regardless of month/year -- no calendar-aware validation
  // (e.g. Feb 31), kept simple on purpose for a small embedded UI.
  void adjust(Field f, int dir) {
    switch (f) {
      case F_YEAR:
        _year += dir;
        if (_year < 2000) _year = 2000;
        if (_year > 2099) _year = 2099;
        break;
      case F_MONTH:
        _month += dir;
        if (_month < 1) _month = 12;
        if (_month > 12) _month = 1;
        break;
      case F_DAY:
        _day += dir;
        if (_day < 1) _day = 31;
        if (_day > 31) _day = 1;
        break;
      case F_HOUR:
        _hour += dir;
        if (_hour < 0) _hour = 23;
        if (_hour > 23) _hour = 0;
        break;
      case F_MIN:
        _min += dir;
        if (_min < 0) _min = 59;
        if (_min > 59) _min = 0;
        break;
      case F_SEC:
        _sec += dir;
        if (_sec < 0) _sec = 59;
        if (_sec > 59) _sec = 0;
        break;
    }
  }

  UITask* _task;
  mesh::RTCClock* _rtc;
  NodePrefs* _prefs;
  int _year = 2026, _month = 1, _day = 1, _hour = 0, _min = 0, _sec = 0;
  int _sel = 0, _top = 0;
  bool _editing = false;
  bool _confirming = false;
  bool _confirm_choice_set = false, _confirm_apply = false;
};

// Read-only: firmware version/build date, flash storage used/total, contact
// and joined-channel counts. Pushed from ToolsScreen via NavStack; Back pops
// back to it.
class DeviceInfoScreen : public UIScreen {
public:
  explicit DeviceInfoScreen(NavStack* nav) : _nav(nav) {}

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print("Device info");
    display.drawRect(0, 11, display.width(), 1);

    char tmp[32];
    display.setColor(UIColor::primary_txt);
    display.setCursor(0, 14);
    snprintf(tmp, sizeof(tmp), "%s  %s", FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
    display.print(tmp);

    display.setCursor(0, 26);
    snprintf(tmp, sizeof(tmp), "Storage: %u/%u KB", (unsigned)the_mesh.getStorageUsedKb(), (unsigned)the_mesh.getStorageTotalKb());
    display.print(tmp);

    int joined_channels = 0;
    for (int idx = 0; idx < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails ch;
      if (the_mesh.getChannel(idx, ch) && ch.name[0] != 0) joined_channels++;
    }
    display.setCursor(0, 38);
    snprintf(tmp, sizeof(tmp), "Contacts: %d  Channels: %d", the_mesh.getNumContacts(), joined_channels);
    display.print(tmp);

    return 5000;
  }

  bool handleInput(char c) override {
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  NavStack* _nav;
};

// Tools menu: two immediate on/off toggles, a one-shot test-message action,
// and Device info (the only row with any real depth under it, so this
// screen -- unlike the plain onEnter-based Bluetooth/Adverts/... items
// below -- is wired via NavStack, same reasoning as Radio).
class ToolsScreen : public UIScreen {
public:
  static const int VISIBLE_ROWS = 3;   // see RadioAdvancedScreen's identical comment (hint-bar overlap at 4)
  static const int ROW_H = 12;
  static const int ROW_COUNT = 6;
  enum Row { R_CLIENT_REPEAT, R_RX_GAIN, R_TIMEZONE, R_KEYBOARD_STYLE, R_SEND_TEST, R_DEVICE_INFO };

  ToolsScreen(NavStack* nav, UITask* task, NodePrefs* prefs, UIScreen* device_info)
    : _nav(nav), _task(task), _prefs(prefs), _device_info(device_info) {}

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::MENU_TOOLS));
    display.drawRect(0, 11, display.width(), 1);

    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= ROW_COUNT) break;
      int y = 14 + vi * ROW_H;

      if (idx == _sel) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(UIColor::window_bkg);
      } else {
        display.setColor(UIColor::primary_txt);
      }
      display.setCursor(6, y + 2);
      display.print(rowLabel((Row)idx));

      const char* value = rowValue((Row)idx);
      if (value) display.drawTextRightAlign(display.width() - 4, y + 2, value);
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < ROW_COUNT) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }

    return 2000;
  }

  bool handleInput(char c) override {
    if (c == KEY_UP) {
      _sel = (_sel + ROW_COUNT - 1) % ROW_COUNT;
      if (_sel < _top) _top = _sel;
      return true;
    }
    if (c == KEY_DOWN) {
      _sel = (_sel + 1) % ROW_COUNT;
      if (_sel >= _top + VISIBLE_ROWS) _top = _sel - (VISIBLE_ROWS - 1);
      return true;
    }
    if (c == KEY_ENTER) {
      switch ((Row)_sel) {
        case R_CLIENT_REPEAT:
          _prefs->setRepeatEn(!_prefs->isRepeatEn());
          the_mesh.savePrefs();
          break;
        case R_RX_GAIN:
          _prefs->rx_boosted_gain = _prefs->rx_boosted_gain ? 0 : 1;
          radio_driver.setRxBoostedGainMode(_prefs->rx_boosted_gain);   // takes effect immediately, same as CommonCLI's "set rxboost"
          the_mesh.savePrefs();
          break;
        case R_KEYBOARD_STYLE:
          // Takes effect on the very next gotoX() call -- see
          // UITask::activeTextEditor(), both editor screens already exist.
          _prefs->keyboard_style_t9 = !_prefs->keyboard_style_t9;
          the_mesh.savePrefs();
          break;
        case R_SEND_TEST:
          sendTestMessage();
          break;
        case R_DEVICE_INFO:
          _nav->push(_device_info);
          break;
        default: break;   // R_TIMEZONE -- adjusted with Left/Right below, not Enter
      }
      return true;
    }
    // Left/Right step the timezone offset by 30 minutes (covers half-hour
    // zones like India/Newfoundland, not just whole hours) while that row
    // is selected -- everywhere else on this screen is Enter-only, so this
    // only fires for R_TIMEZONE, never stealing Left/Right from NavStack.
    if ((c == KEY_LEFT || c == KEY_RIGHT) && (Row)_sel == R_TIMEZONE) {
      int step = (c == KEY_RIGHT) ? 30 : -30;
      int updated = (int)_prefs->tz_offset_minutes + step;
      if (updated > 840) updated = -720;    // wrap UTC+14 -> UTC-12
      if (updated < -720) updated = 840;
      _prefs->tz_offset_minutes = (int16_t)updated;
      the_mesh.savePrefs();
      return true;
    }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  static const char* rowLabel(Row r) {
    switch (r) {
      case R_CLIENT_REPEAT:   return "Client repeat";
      case R_RX_GAIN:         return "RX gain";
      case R_TIMEZONE:        return "Timezone";
      case R_KEYBOARD_STYLE:  return "Keyboard";
      case R_SEND_TEST:       return "Send test";
      case R_DEVICE_INFO:     return "Device info";
    }
    return "?";
  }

  const char* rowValue(Row r) {
    switch (r) {
      case R_CLIENT_REPEAT:  return _prefs->isRepeatEn() ? "ON" : "OFF";
      case R_RX_GAIN:        return _prefs->rx_boosted_gain ? "Boost" : "Normal";
      case R_TIMEZONE:       return formatTz();
      case R_KEYBOARD_STYLE: return _prefs->keyboard_style_t9 ? "Grid" : "Tree";
      default:               return nullptr;   // action rows -- no value column
    }
  }

  // "UTC", "+05:30", "-02:00" -- static buffer is fine, only ever read
  // immediately by rowValue()'s caller before the next render() call.
  const char* formatTz() {
    int off = _prefs->tz_offset_minutes;
    if (off == 0) return "UTC";
    static char buf[8];
    snprintf(buf, sizeof(buf), "%c%02d:%02d", off < 0 ? '-' : '+', abs(off) / 60, abs(off) % 60);
    return buf;
  }

  // Finds the channel named "#bot" (if joined) and sends it the literal
  // word "test" -- a quick way to confirm the mesh path to a bot/test
  // channel is actually working without going through the full compose flow.
  void sendTestMessage() {
    for (int idx = 0; idx < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails ch;
      if (the_mesh.getChannel(idx, ch) && strcmp(ch.name, "#bot") == 0) {
        if (the_mesh.sendChannelMessage(idx, "test")) {
          _task->showAlert(T(Str::MESSAGE_SENT), 1000);
        } else {
          _task->showAlert(T(Str::SEND_FAILED), 1200);
        }
        return;
      }
    }
    _task->showAlert("No #bot channel", 1200);
  }

  NavStack* _nav;
  UITask* _task;
  NodePrefs* _prefs;
  UIScreen* _device_info;
  int _sel = 0, _top = 0;
};

// ---------------------------------------------------------------------------
// Root menu + Contacts submenu, built on NavStack/ListMenuScreen/FormScreen
// (Nav.h, Widgets.h). Real push/pop navigation: CANCEL inside the Contacts
// subtree pops one level (contact detail -> contact list -> Contacts menu ->
// main menu), it doesn't jump straight back to the main menu like the old
// flat MenuScreen did.
//
// A handful of root items (Adverts, Bluetooth, Time, System, Shutdown) don't
// push a fixed screen -- they configure the shared HomeScreen singleton
// first (setPage()) via UITask's existing gotoHomePage()/gotoTimeScreen(),
// exactly as before. Those go through MenuItem::onEnter rather than ::target,
// and deliberately bypass NavStack (same as HomeScreen's own CANCEL
// handling, which still calls _task->gotoMenuScreen() directly) -- there is
// no submenu tree under them yet, so there's nothing to desync.
// Radio and Tools are NOT in this group -- they have real submenu trees now
// (Radio: Quick setup / Advanced / apply-confirm; Tools: Device info), so
// both are wired via ::target into NavStack instead, same as Contacts/
// Channels below.
// ---------------------------------------------------------------------------
static void act_adverts(void* ctx)   { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::ADVERT); }
static void act_bluetooth(void* ctx) { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::BLUETOOTH); }
static void act_time(void* ctx)      { ((UITask*)ctx)->gotoTimeScreen(); }
static void act_system(void* ctx)    { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::FIRST); }
static void act_shutdown(void* ctx)  { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::SHUTDOWN); }
static void act_rename_node(void* ctx) { ((UITask*)ctx)->gotoRenameNode(); }

// One trampoline per RadioPresets.h entry (index hardcoded), matching this
// file's existing one-off-trampoline-per-action idiom rather than trying
// to thread a preset index through MenuItem's single void* ctx slot
// alongside the UITask* every other action already uses there.
static void act_radio_preset_0(void* ctx) { ((UITask*)ctx)->gotoRadioConfirmPreset(0); }
static void act_radio_preset_1(void* ctx) { ((UITask*)ctx)->gotoRadioConfirmPreset(1); }
static void act_radio_preset_2(void* ctx) { ((UITask*)ctx)->gotoRadioConfirmPreset(2); }
static void act_radio_preset_3(void* ctx) { ((UITask*)ctx)->gotoRadioConfirmPreset(3); }
static void act_radio_preset_4(void* ctx) { ((UITask*)ctx)->gotoRadioConfirmPreset(4); }
static void act_radio_preset_5(void* ctx) { ((UITask*)ctx)->gotoRadioConfirmPreset(5); }

// Read-only "dashboard" for one contact: name (title) + a few detail lines.
// Built out of FormScreen/LabelWidget rather than a bespoke render() -- the
// widgets just point at this screen's own buffers, which setContact() refills
// before each push, so FormScreen always draws current data without knowing
// anything about ContactInfo.
class ContactDetailScreen : public UIScreen {
public:
  ContactDetailScreen(NavStack* nav, UITask* task)
    : _task(task), _line1(_buf1), _line2(_buf2), _line3(_buf3),
      _widgets{ &_line1, &_line2, &_line3 },   // must be set here, not in the body --
      _form(nav, _title, _widgets, 3) {        // _form's ctor reads _widgets[i] immediately
    strcpy(_title, T(Str::CONTACT_TITLE));
  }

  void setContact(const ContactInfo& c, mesh::RTCClock* rtc) {
    _contact = c; // kept for the compose-message trigger below, not just display
    display.translateUTF8ToBlocks(_title, c.name, sizeof(_title));

    const char* type_name;
    switch (c.type) {
      case ADV_TYPE_CHAT:     type_name = T(Str::TYPE_CHAT); break;
      case ADV_TYPE_REPEATER: type_name = T(Str::TYPE_REPEATER); break;
      case ADV_TYPE_ROOM:     type_name = T(Str::TYPE_ROOM); break;
      case ADV_TYPE_SENSOR:   type_name = T(Str::TYPE_SENSOR); break;
      default:                type_name = T(Str::TYPE_UNKNOWN); break;
    }
    snprintf(_buf1, sizeof(_buf1), T(Str::TYPE_LABEL), type_name);

    if (c.out_path_len == OUT_PATH_UNKNOWN) {
      strcpy(_buf2, T(Str::PATH_FLOOD));
    } else {
      snprintf(_buf2, sizeof(_buf2), T(Str::PATH_HOPS), (int)c.out_path_len);
    }

    int secs = rtc->getCurrentTime() - c.last_advert_timestamp;
    char agebuf[16];
    if (secs < 0) {
      strcpy(agebuf, T(Str::TYPE_UNKNOWN));
    } else if (secs < 60) {
      sprintf(agebuf, "%ds", secs);
    } else if (secs < 60 * 60) {
      sprintf(agebuf, "%dm", secs / 60);
    } else {
      sprintf(agebuf, "%dh", secs / (60 * 60));
    }
    snprintf(_buf3, sizeof(_buf3), T(Str::LAST_ADVERT), agebuf);
  }

  int render(DisplayDriver& display) override { return _form.render(display); }
  bool handleInput(char c) override {
    // ENTER is otherwise unused here (all three rows are non-focusable
    // LabelWidgets, so FormScreen's own handleInput() never sees KEY_ENTER
    // do anything) -- reused to open this contact's message history
    // (mirrors ChannelListScreen -> ChannelMessagesScreen), from which
    // ENTER again reaches compose. Checked before delegating to _form so
    // it takes priority over FormScreen's (currently inert) default handling.
    if (c == KEY_ENTER) {
      _task->gotoContactMessages(_contact);
      return true;
    }
    return _form.handleInput(c);
  }

private:
  UITask* _task;
  ContactInfo _contact;
  char _title[32];
  char _buf1[32], _buf2[32], _buf3[32];
  LabelWidget _line1, _line2, _line3;
  Widget* _widgets[3];
  FormScreen _form;
};

// Word-wraps 'text' the same way a plain word-wrapping print would, except
// a message body can now be taller than the space available for it (the
// screen is only ~4 lines tall) -- so only lines
// [scroll_line, scroll_line + max_lines) are actually drawn, at (x, y),
// advancing by line_h per drawn line. Returns the TOTAL line count the
// full text wraps to (drawn or not), so the caller can clamp scroll_line
// and decide whether to show "more above/below" indicators.
//
// Wraps on spaces greedily, same as any simple word-wrapper, but also
// treats an embedded '\n' as a forced line break -- messages can contain
// real line feeds now that DisplayDriver::translateUTF8ToBlocks() stopped
// silently dropping byte 0x0A (it used to: that byte is neither
// printable-ASCII (32-126) nor a UTF-8 continuation lead (>=0x80), so the
// old filter just skipped it, silently flattening every multi-line
// message onto one line before it ever reached the display). A lone word
// wider than max_width is left to overflow the right edge rather than
// hard-broken mid-word -- acceptable on a display this small, and it's
// the same thing plain print() already did for such a word.
static int renderScrolledText(DisplayDriver& display, const char* text, int x, int y,
                               int max_width, int line_h, int scroll_line, int max_lines) {
  char line[96];
  int line_len = 0;
  int line_no = 0;
  int cy = y;
  int printed = 0;
  const char* p = text;

  while (*p) {
    if (*p == '\n') {
      if (line_no >= scroll_line && printed < max_lines) {
        line[line_len] = 0;
        display.setCursor(x, cy);
        display.print(line);
        cy += line_h;
        printed++;
      }
      line_no++;
      line_len = 0;
      p++;
      continue;
    }

    const char* word_start = p;
    while (*p && *p != ' ' && *p != '\n') p++;
    int word_len = (int)(p - word_start);
    if (*p == ' ') p++;

    char trial[96];
    int trial_len = line_len;
    memcpy(trial, line, line_len);
    if (line_len > 0) trial[trial_len++] = ' ';
    int copy_len = word_len;
    if (trial_len + copy_len >= (int)sizeof(trial)) copy_len = sizeof(trial) - 1 - trial_len;
    if (copy_len > 0) memcpy(trial + trial_len, word_start, copy_len);
    trial_len += copy_len;
    trial[trial_len] = 0;

    if (line_len == 0 || display.getTextWidth(trial) <= max_width) {
      memcpy(line, trial, trial_len + 1);
      line_len = trial_len;
    } else {
      // doesn't fit -- flush what's built up, start a new line with this word
      if (line_no >= scroll_line && printed < max_lines) {
        line[line_len] = 0;
        display.setCursor(x, cy);
        display.print(line);
        cy += line_h;
        printed++;
      }
      line_no++;
      int cl = word_len;
      if (cl >= (int)sizeof(line)) cl = sizeof(line) - 1;
      memcpy(line, word_start, cl);
      line_len = cl;
    }
  }

  // flush the trailing (possibly empty, if text=="") line
  if (line_len > 0 || line_no == 0) {
    if (line_no >= scroll_line && printed < max_lines) {
      line[line_len] = 0;
      display.setCursor(x, cy);
      display.print(line);
      printed++;
    }
    line_no++;
  }

  return line_no;
}

// Computes the same truncated/ellipsized string DisplayDriver::
// drawTextEllipsized() would draw, but returns it (into `out`) instead of
// drawing it immediately -- duplicates that method's algorithm rather than
// calling it, because the caller needs to measure the *result* first (e.g.
// to size an inverted background badge tightly around the sender name on
// ContactMessagesScreen/ChannelMessagesScreen's timestamp+sender row) and
// drawTextEllipsized() doesn't expose what it actually printed.
static void ellipsizeText(DisplayDriver& display, const char* str, int max_width, char* out, size_t out_size) {
  size_t len = strlen(str);
  if (len >= out_size) len = out_size - 1;
  memcpy(out, str, len);
  out[len] = 0;

  if (display.getTextWidth(out) <= max_width) return;

  const char* ellipsis;
  int i_width = display.getTextWidth("i");
  int l_width = display.getTextWidth("l");
  ellipsis = (i_width != l_width) ? "... " : "...";

  int ellipsis_width = display.getTextWidth(ellipsis);
  int str_len = (int)strlen(out);
  while (str_len > 0 && display.getTextWidth(out) > max_width - ellipsis_width) {
    out[--str_len] = 0;
  }
  strcat(out, ellipsis);
}

// Shows the messages durably logged for one contact (MyMesh::
// getVisibleMessagePage(), backed by DataStore's flash-persisted
// message-history store -- see plans/channels-and-message-history.md
// Part B) -- mirrors ChannelMessagesScreen exactly, just keyed by the
// contact's raw pub_key (MyMesh::makeContactMsgLogKey()) instead of
// sha256(channel.secret). setContact() sets which contact to show and
// resets scroll position to newest; called every time before this screen
// is pushed (mirrors ChannelMessagesScreen::setChannel()'s convention).
class ContactMessagesScreen : public UIScreen {
public:
  ContactMessagesScreen(NavStack* nav, UITask* task, mesh::RTCClock* rtc) : _nav(nav), _task(task), _rtc(rtc) { memset(&_key, 0, sizeof(_key)); }

  // Line height of the body text, and how many lines fit between the
  // timestamp row (y=14) and the bottom of the screen -- shared by
  // render()/handleInput() so scroll clamping always agrees with what's
  // actually drawn.
  static const int LINE_H = 8;
  static const int TEXT_TOP = 25;
  static const int VISIBLE_LINES = 4;   // (64-25)/8, floor
  // Defensive right-edge margin for the ellipsized sender name on the
  // timestamp+sender row -- without it, the ellipsis max-width runs flush
  // to the physical right edge (pixel column display.width()-1) with zero
  // margin. Mirrors the existing `display.width() - 10` margin used a few
  // lines below for the message body's scroll-indicator gutter.
  static const int RIGHT_EDGE_MARGIN = 2;

  void setContact(const ContactInfo& contact, const MsgLogKey& key) {
    _contact = contact;
    _key = key;
    display.translateUTF8ToBlocks(_title, contact.name, sizeof(_title));
    _pos = 0; // 0 = newest
    _scroll_line = 0;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    // Title row: normal font (Alex reverted the compact-font title change --
    // only the timestamp+sender row below, the message's own first line,
    // gets the compact font; the title/contact-name row above it stays as
    // it always was, see plans/message-header-redesign.md Decisions).
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);

    MsgLogRecord msg;
    int filled = 0, total = 0;
    if (!the_mesh.getVisibleMessagePage(_key, _pos, &msg, 1, filled, total) || filled == 0) {
      display.setColor(UIColor::primary_txt);
      display.drawTextCentered(display.width() / 2, 30, T(Str::NO_MESSAGES_YET));
      return 2000;
    }

    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%d/%d", _pos + 1, total);
    display.setColor(UIColor::primary_txt);
    display.setCursor(display.width() - BATTERY_GUTTER_WIDTH - display.getTextWidth(tmp), 0);
    display.print(tmp);

    // Absolute time, not elapsed-since math -- msg.timestamp is this
    // device's own receive/send-time, so just format it directly rather
    // than subtracting against "now". A text marker (not color -- see
    // ChannelMessagesScreen's comment) distinguishes outgoing from received.
    // Combined time+sender row, drawn in the compact font so the sender
    // name has room; sender is only meaningful for incoming (outgoing is
    // always "you", kept as the existing "> " marker, no name needed).
    DateTime dt(utcToLocal(msg.timestamp, the_mesh.getNodePrefs()));
    DateTime now(utcToLocal(_rtc->getCurrentTime(), the_mesh.getNodePrefs()));
    bool is_today = dt.year() == now.year() && dt.month() == now.month() && dt.day() == now.day();
    char timebuf[16];
    bool outgoing = (msg.flags & MSG_LOG_FLAG_OUTGOING) != 0;
    if (is_today) {
      snprintf(timebuf, sizeof(timebuf), "%s%02d:%02d", outgoing ? "> " : "", dt.hour(), dt.minute());
    } else {
      snprintf(timebuf, sizeof(timebuf), "%s%02d:%02d %d %s", outgoing ? "> " : "",
               dt.hour(), dt.minute(), dt.day(), monthAbbrev(dt.month()));
    }
    display.setColor(UIColor::primary_txt);
    display.setCompactFont(true);
    const int row_y = 21;   // the compact font draws upward from y -- keeps the row inside the old 14-25 band
    display.setCursor(0, row_y);
    display.print(timebuf);
    if (!outgoing) {
      // _title is already the contact's name, UTF8-translated in setContact() --
      // reuse it, ellipsized into whatever width is left after the timestamp.
      // Two spaces' worth of plain (non-inverted) gap separate the timestamp
      // from the badge, and the badge itself has its own inner padding on
      // both sides (light fill extends past the text, not just wrapping it
      // tightly) so the name reads as a proper tag, not text jammed against
      // its own background edge. Only the name/badge is inverted -- the
      // timestamp and the gap before the badge stay plain GREEN-on-background.
      int time_w = display.getTextWidth(timebuf);
      const int gap = display.getTextWidth(" ") * 2;   // extra plain space before the badge
      const int badge_pad = 2;                          // inner white padding, both sides
      int badge_x = time_w + gap;
      int max_w = display.width() - badge_x - 2 * badge_pad - RIGHT_EDGE_MARGIN;
      char ellipsized[40];
      ellipsizeText(display, _title, max_w, ellipsized, sizeof(ellipsized));
      int name_w = display.getTextWidth(ellipsized);
      display.setColor(UIColor::primary_txt);
      display.fillRect(badge_x, 14, name_w + 2 * badge_pad, 8);
      display.setColor(UIColor::window_bkg);
      display.setCursor(badge_x + badge_pad, row_y);
      display.print(ellipsized);
    }
    display.setCompactFont(false);

    // msg.text is NOT guaranteed null-terminated beyond msg.text_len (see
    // MsgLog.h) -- copy exactly text_len bytes into a scratch buffer with
    // an explicit terminator before it ever reaches translateUTF8ToBlocks(),
    // which scans for NUL with a lookahead read.
    char text_scratch[MSG_LOG_TEXT_LEN + 1];
    uint8_t text_len = msg.text_len > MSG_LOG_TEXT_LEN ? MSG_LOG_TEXT_LEN : msg.text_len;
    memcpy(text_scratch, msg.text, text_len);
    text_scratch[text_len] = 0;

    display.setColor(UIColor::primary_txt);
    char filtered_msg[sizeof(text_scratch)];
    display.translateUTF8ToBlocks(filtered_msg, text_scratch, sizeof(filtered_msg));

    // Reserve a narrow right-edge column for the scroll indicators drawn
    // below, so a full-width line of text never collides with them.
    int text_width = display.width() - 10;
    int total_lines = renderScrolledText(display, filtered_msg, 0, 0, text_width, LINE_H, 0, 0);   // dry run: count only
    if (_scroll_line > total_lines - VISIBLE_LINES) _scroll_line = total_lines - VISIBLE_LINES;
    if (_scroll_line < 0) _scroll_line = 0;
    renderScrolledText(display, filtered_msg, 0, TEXT_TOP, text_width, LINE_H, _scroll_line, VISIBLE_LINES);

    display.setColor(UIColor::primary_txt);
    if (_scroll_line > 0) {
      display.setCursor(display.width() - 8, TEXT_TOP);
      display.print("^");
    }
    if (_scroll_line + VISIBLE_LINES < total_lines) {
      display.setCursor(display.width() - 8, TEXT_TOP + (VISIBLE_LINES - 1) * LINE_H);
      display.print("v");
    }

    return 2000;
  }

  bool handleInput(char c) override {
    if (c == KEY_UP && _pos > 0) { _pos--; _scroll_line = 0; return true; }  // newer
    if (c == KEY_DOWN) {
      MsgLogRecord unused;
      int filled = 0, total = 0;
      the_mesh.getVisibleMessagePage(_key, 0, &unused, 0, filled, total);
      if (_pos < total - 1) { _pos++; _scroll_line = 0; return true; } // older
      return true;
    }
    // Left/Right scroll within a message body taller than the screen --
    // Up/Down are already taken (switch between messages), and these two
    // directions are otherwise unused on this screen.
    if (c == KEY_LEFT) { if (_scroll_line > 0) _scroll_line--; return true; }
    if (c == KEY_RIGHT) { _scroll_line++; return true; }   // clamped in render()
    if (c == KEY_ENTER) {
      _task->gotoComposeContactMessage(_contact);
      return true;
    }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  NavStack* _nav;
  UITask* _task;
  mesh::RTCClock* _rtc;
  ContactInfo _contact;
  MsgLogKey _key;
  int _pos = 0;
  int _scroll_line = 0;
  char _title[32];
};

// Live contact list read straight from the_mesh (BaseChatMesh) each render --
// no cached snapshot, so contacts that arrive via advert while this screen is
// open just appear. Not a ListMenuScreen/MenuItem table because the item
// count changes at runtime; MenuItem's target array is fixed at construction.
class ContactListScreen : public UIScreen {
public:
  static const int VISIBLE_ROWS = 4;
  static const int ROW_H = 12;

  ContactListScreen(NavStack* nav, ContactDetailScreen* detail, mesh::RTCClock* rtc)
    : _nav(nav), _detail(detail), _rtc(rtc) { }

  int render(DisplayDriver& display) override {
    int n = the_mesh.getNumContacts();

    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::MENU_CONTACTS));
    display.drawRect(0, 11, display.width(), 1);

    if (n == 0) {
      display.setColor(UIColor::primary_txt);
      display.drawTextCentered(display.width() / 2, 30, T(Str::NO_CONTACTS_YET));
      return 2000;
    }

    if (_sel >= n) _sel = n - 1;   // list can shrink between renders
    scrollToSel();

    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= n) break;
      ContactInfo c;
      // getContactByIdx() is 0-based over ALL slots, including the
      // MAX_ANON_CONTACTS reserved anon-request slots at the front of the
      // array -- getNumContacts() (used for `n` above) already excludes
      // those, so this UI's own 0-based `idx` needs the same offset added
      // back before indexing, or it reads the (always-empty) reserved
      // slots instead of real contacts.
      the_mesh.getContactByIdx(idx + MAX_ANON_CONTACTS, c);
      int y = 14 + vi * ROW_H;
      if (idx == _sel) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(UIColor::window_bkg);
      } else {
        display.setColor(UIColor::primary_txt);
      }
      char filtered_name[sizeof(c.name)];
      display.translateUTF8ToBlocks(filtered_name, c.name, sizeof(filtered_name));
      display.setCursor(6, y + 2);
      display.print(filtered_name);
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < n) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }
    return 2000;   // refresh periodically -- new adverts can add contacts while this is open
  }

  bool handleInput(char c) override {
    int n = the_mesh.getNumContacts();
    if (c == KEY_UP && n > 0) {
      _sel = (_sel + n - 1) % n;
      return true;
    }
    if (c == KEY_DOWN && n > 0) {
      _sel = (_sel + 1) % n;
      return true;
    }
    if (c == KEY_ENTER && n > 0) {
      ContactInfo ci;
      if (the_mesh.getContactByIdx(_sel + MAX_ANON_CONTACTS, ci)) {
        _detail->setContact(ci, _rtc);
        _nav->push(_detail);
      }
      return true;
    }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  void scrollToSel() {
    if (_sel < _top) _top = _sel;
    if (_sel >= _top + VISIBLE_ROWS) _top = _sel - (VISIBLE_ROWS - 1);
  }

  NavStack* _nav;
  ContactDetailScreen* _detail;
  mesh::RTCClock* _rtc;
  int _sel = 0, _top = 0;
};

// Shows the messages durably logged for one channel
// (MyMesh::getVisibleMessagePage(), backed by DataStore's flash-persisted
// message-history store -- see plans/channels-and-message-history.md
// Part B). Replaces the previous read-only "channel info" screen
// entirely -- what you get after selecting a channel is now its message
// history, not static name/secret/hash details. setChannel() sets which
// channel to show (by its MsgLogKey, sha256(channel.secret) -- NOT the
// slot index, since history is keyed by channel identity, not slot) and
// resets scroll position to newest; called every time before this screen
// is pushed (mirrors RenameNodeScreen's reload() convention).
class ChannelMessagesScreen : public UIScreen {
public:
  ChannelMessagesScreen(NavStack* nav, UITask* task) : _nav(nav), _task(task) { memset(&_key, 0, sizeof(_key)); }

  // channel_idx is only needed to launch the compose screen (sending
  // requires the real ChannelDetails/slot, not the sha256(secret) digest
  // MsgLogKey history is keyed by) -- kept alongside the key rather than
  // re-deriving one from the other.
  // See ContactMessagesScreen's identical constants for why these values.
  static const int LINE_H = 8;
  static const int TEXT_TOP = 25;
  static const int VISIBLE_LINES = 4;
  // Same defensive right-edge margin as ContactMessagesScreen's identical
  // constant -- needed now that this row also draws an ellipsized sender
  // name (see render()'s "Name: " split below).
  static const int RIGHT_EDGE_MARGIN = 2;

  void setChannel(uint8_t channel_idx, const MsgLogKey& key, const char* channel_name) {
    _channel_idx = channel_idx;
    _key = key;
    display.translateUTF8ToBlocks(_title, channel_name, sizeof(_title));
    _pos = 0; // 0 = newest
    _scroll_line = 0;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    // Title row: normal font (Alex reverted the compact-font title change --
    // only the timestamp row below, the message's own first line, gets the
    // compact font; the title/channel-name row above it stays as it always
    // was, see plans/message-header-redesign.md Decisions).
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);

    MsgLogRecord msg;
    int filled = 0, total = 0;
    if (!the_mesh.getVisibleMessagePage(_key, _pos, &msg, 1, filled, total) || filled == 0) {
      display.setColor(UIColor::primary_txt);
      display.drawTextCentered(display.width() / 2, 30, T(Str::NO_MESSAGES_YET));
      return 2000;
    }

    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%d/%d", _pos + 1, total);
    display.setColor(UIColor::primary_txt);
    display.setCursor(display.width() - BATTERY_GUTTER_WIDTH - display.getTextWidth(tmp), 0);
    display.print(tmp);

    // msg.text is NOT guaranteed null-terminated beyond msg.text_len (see
    // MsgLog.h) -- copy exactly text_len bytes into a scratch buffer with
    // an explicit terminator before it ever reaches translateUTF8ToBlocks(),
    // which scans for NUL with a lookahead read. Done before the timestamp
    // row below (not after, as an earlier draft had it) because that row
    // now needs the sender name split out of this text first.
    char text_scratch[MSG_LOG_TEXT_LEN + 1];
    uint8_t text_len = msg.text_len > MSG_LOG_TEXT_LEN ? MSG_LOG_TEXT_LEN : msg.text_len;
    memcpy(text_scratch, msg.text, text_len);
    text_scratch[text_len] = 0;

    char filtered_msg[sizeof(text_scratch)];
    display.translateUTF8ToBlocks(filtered_msg, text_scratch, sizeof(filtered_msg));

    // Channel/group messages have no structured per-sender field in the
    // wire format (BaseChatMesh::onGroupDataRecv() decodes only
    // [timestamp][txt_type][text]) -- but MyMesh::sendChannelMessage()
    // bakes the sender's name into the text itself as "Name: message"
    // before it ever goes over the air (see that method's own comment --
    // every MeshCore client does the same when composing to a channel,
    // since a channel broadcast has no other way to carry identity). So a
    // sender name IS recoverable here, just from that text convention
    // rather than a dedicated field -- split on the first ": " to pull it
    // back out for the header row below, same idea as
    // ContactMessagesScreen's sender display. No colon found (unexpected/
    // malformed data) falls back to showing the whole text as the message
    // body with no sender name, rather than guessing.
    const char* sender_name = nullptr;
    const char* body = filtered_msg;
    char* sep = strstr(filtered_msg, ": ");
    if (sep) {
      *sep = 0;
      sender_name = filtered_msg;
      body = sep + 2;
    }

    // Absolute time, not elapsed-since math -- msg.timestamp is this
    // device's own receive-time (see MyMesh::onChannelMessageRecv()), so
    // just format it directly rather than subtracting against "now".
    // On a b/w display DisplayDriver::Color's non-DARK values all render
    // identically (see that header's own comment) -- a text marker, not
    // a color, is what actually distinguishes outgoing from received here.
    // No _rtc/is-today logic here -- this screen doesn't take a
    // mesh::RTCClock* and doesn't need one.
    DateTime dt(utcToLocal(msg.timestamp, the_mesh.getNodePrefs()));
    char timebuf[16];
    bool outgoing = (msg.flags & MSG_LOG_FLAG_OUTGOING) != 0;
    snprintf(timebuf, sizeof(timebuf), "%s%02d:%02d %d %s", outgoing ? "> " : "",
             dt.hour(), dt.minute(), dt.day(), monthAbbrev(dt.month()));
    display.setColor(UIColor::primary_txt);
    display.setCompactFont(true);
    const int row_y = 21;
    display.setCursor(0, row_y);
    display.print(timebuf);
    if (sender_name) {
      // Same extra-gap + padded inverted badge treatment as
      // ContactMessagesScreen's sender display -- see that screen's
      // identical block for the rationale. Only the name/badge is
      // inverted, not the timestamp or the gap before it.
      int time_w = display.getTextWidth(timebuf);
      const int gap = display.getTextWidth(" ") * 2;   // extra plain space before the badge
      const int badge_pad = 2;                          // inner white padding, both sides
      int badge_x = time_w + gap;
      int max_w = display.width() - badge_x - 2 * badge_pad - RIGHT_EDGE_MARGIN;
      char ellipsized[40];
      ellipsizeText(display, sender_name, max_w, ellipsized, sizeof(ellipsized));
      int name_w = display.getTextWidth(ellipsized);
      display.setColor(UIColor::primary_txt);
      display.fillRect(badge_x, 14, name_w + 2 * badge_pad, 8);
      display.setColor(UIColor::window_bkg);
      display.setCursor(badge_x + badge_pad, row_y);
      display.print(ellipsized);
    }
    display.setCompactFont(false);

    display.setColor(UIColor::primary_txt);

    // Reserve a narrow right-edge column for the scroll indicators drawn
    // below, so a full-width line of text never collides with them.
    // `body` is the message with any "Name: " prefix already stripped
    // above -- rendering `filtered_msg` here would repeat the sender name
    // a second time, in the message body.
    int text_width = display.width() - 10;
    int total_lines = renderScrolledText(display, body, 0, 0, text_width, LINE_H, 0, 0);   // dry run: count only
    if (_scroll_line > total_lines - VISIBLE_LINES) _scroll_line = total_lines - VISIBLE_LINES;
    if (_scroll_line < 0) _scroll_line = 0;
    renderScrolledText(display, body, 0, TEXT_TOP, text_width, LINE_H, _scroll_line, VISIBLE_LINES);

    display.setColor(UIColor::primary_txt);
    if (_scroll_line > 0) {
      display.setCursor(display.width() - 8, TEXT_TOP);
      display.print("^");
    }
    if (_scroll_line + VISIBLE_LINES < total_lines) {
      display.setCursor(display.width() - 8, TEXT_TOP + (VISIBLE_LINES - 1) * LINE_H);
      display.print("v");
    }

    return 2000;
  }

  bool handleInput(char c) override {
    if (c == KEY_UP && _pos > 0) { _pos--; _scroll_line = 0; return true; }  // newer
    if (c == KEY_DOWN) {
      // Query total_visible cheaply (max_out=0 -- no buffer touched) just
      // to bound the scroll; getVisibleMessagePage() always does a full
      // scan anyway (MSG_LOG_SLOT_COUNT is small), so this isn't a second
      // real cost on top of render()'s own call.
      MsgLogRecord unused;
      int filled = 0, total = 0;
      the_mesh.getVisibleMessagePage(_key, 0, &unused, 0, filled, total);
      if (_pos < total - 1) { _pos++; _scroll_line = 0; return true; } // older
      return true;
    }
    // Left/Right scroll within a message body taller than the screen --
    // Up/Down are already taken (switch between messages).
    if (c == KEY_LEFT) { if (_scroll_line > 0) _scroll_line--; return true; }
    if (c == KEY_RIGHT) { _scroll_line++; return true; }   // clamped in render()
    if (c == KEY_ENTER) {
      _task->gotoComposeChannelMessage(_channel_idx);
      return true;
    }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  NavStack* _nav;
  UITask* _task;
  uint8_t _channel_idx = 0;
  MsgLogKey _key;
  int _scroll_line = 0;
  int _pos = 0;
  char _title[32];
};

// Mirrors ContactListScreen, but unlike contacts, channel slots can have
// holes (CMD_SET_CHANNEL with an empty name/secret deletes a slot without
// compacting the rest) -- so this screen tracks each populated *slot index*
// alongside its visual row position, and ENTER passes the tracked slot
// index, never the row ordinal, to ChannelMessagesScreen. Also folds in
// what used to be a separate "Add hashtag channel" menu item: the row
// right after the last populated channel is a synthetic "+ Add channel"
// action, so the whole Channels flow -- browse and add -- lives in this
// one screen instead of a "View all" submenu layer.
class ChannelListScreen : public UIScreen {
public:
  static const int VISIBLE_ROWS = 4;
  static const int ROW_H = 12;

  ChannelListScreen(NavStack* nav, ChannelMessagesScreen* messages, UITask* task)
    : _nav(nav), _messages(messages), _task(task) { }

  int render(DisplayDriver& display) override {
    int n = collectPopulatedSlots();
    int rows = n + 1; // +1 for the trailing "+ Add channel" row

    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.setCursor(0, 0);
    display.print(T(Str::CHANNELS_TITLE));
    display.drawRect(0, 11, display.width(), 1);

    if (_sel >= rows) _sel = rows - 1;   // list can shrink between renders
    scrollToSel(rows);

    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int row = _top + vi;
      if (row >= rows) break;
      int y = 14 + vi * ROW_H;
      if (row == _sel) {
        display.setColor(UIColor::primary_txt);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(UIColor::window_bkg);
      } else {
        display.setColor(UIColor::primary_txt);
      }
      display.setCursor(6, y + 2);
      if (row < n) {
        ChannelDetails ch;
        the_mesh.getChannel(_slots[row], ch);
        char filtered_name[sizeof(ch.name)];
        display.translateUTF8ToBlocks(filtered_name, ch.name, sizeof(filtered_name));
        display.print(filtered_name);
      } else {
        display.print(T(Str::ADD_CHANNEL_ROW));
      }
    }

    display.setColor(UIColor::primary_txt);
    if (_top > 0) {
      display.setCursor(display.width() - 8, 14);
      display.print("^");
    }
    if (_top + VISIBLE_ROWS < rows) {
      display.setCursor(display.width() - 8, 14 + (VISIBLE_ROWS - 1) * ROW_H + 2);
      display.print("v");
    }
    return 2000;   // refresh periodically -- CMD_SET_CHANNEL can add/remove channels while this is open
  }

  bool handleInput(char c) override {
    int n = collectPopulatedSlots();
    int rows = n + 1;
    if (c == KEY_UP) {
      _sel = (_sel + rows - 1) % rows;
      return true;
    }
    if (c == KEY_DOWN) {
      _sel = (_sel + 1) % rows;
      return true;
    }
    if (c == KEY_ENTER) {
      if (_sel == n) {
        _task->gotoAddHashtagChannel();
        return true;
      }
      ChannelDetails ch;
      if (the_mesh.getChannel(_slots[_sel], ch)) {  // _slots[_sel] is the physical slot, not _sel itself
        _messages->setChannel(_slots[_sel], MyMesh::makeChannelMsgLogKey(ch), ch.name);
        _nav->push(_messages);
      }
      return true;
    }
    if (c == KEY_CANCEL) return _nav->pop();
    return false;
  }

private:
  // Rebuilds _slots[] (populated slot indices, in ascending order) and
  // returns how many were found. Called from both render() and
  // handleInput() since the live channel table can change between calls
  // (CMD_SET_CHANNEL) and this screen has no separate "on channel changed"
  // notification to invalidate a cached copy.
  int collectPopulatedSlots() {
    int n = 0;
    for (int idx = 0; idx < MAX_GROUP_CHANNELS && n < MAX_GROUP_CHANNELS; idx++) {
      ChannelDetails ch;
      if (the_mesh.getChannel(idx, ch) && ch.name[0] != 0) {
        _slots[n++] = idx;
      }
    }
    return n;
  }

  void scrollToSel(int rows) {
    if (_sel < _top) _top = _sel;
    if (_sel >= _top + VISIBLE_ROWS) _top = _sel - (VISIBLE_ROWS - 1);
    if (_top > rows - VISIBLE_ROWS) _top = rows > VISIBLE_ROWS ? rows - VISIBLE_ROWS : 0;
  }

  NavStack* _nav;
  ChannelMessagesScreen* _messages;
  UITask* _task;
  int _slots[MAX_GROUP_CHANNELS];
  int _sel = 0, _top = 0;
};

class MsgPreviewScreen : public UIScreen {
  UITask* _task;
  mesh::RTCClock* _rtc;

  struct MsgEntry {
    uint32_t timestamp;
    char origin[62];
    char msg[78];
  };
  #define MAX_UNREAD_MSGS   32
  int num_unread;
  int head = MAX_UNREAD_MSGS - 1; // index of latest unread message
  MsgEntry unread[MAX_UNREAD_MSGS];

public:
  MsgPreviewScreen(UITask* task, mesh::RTCClock* rtc) : _task(task), _rtc(rtc) { num_unread = 0; }

  void addPreview(uint8_t path_len, const char* from_name, const char* msg) {
    head = (head + 1) % MAX_UNREAD_MSGS;
    if (num_unread < MAX_UNREAD_MSGS) num_unread++;

    auto p = &unread[head];
    p->timestamp = _rtc->getCurrentTime();
    if (path_len == 0xFF) {
      sprintf(p->origin, "(D) %s:", from_name);
    } else {
      sprintf(p->origin, "(%d) %s:", (uint32_t) path_len, from_name);
    }
    StrHelper::strncpy(p->msg, msg, sizeof(p->msg));
  }

  int render(DisplayDriver& display) override {
    char tmp[16];
    display.setCursor(0, 0);
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
    sprintf(tmp, "Unread: %d", num_unread);
    display.print(tmp);

    auto p = &unread[head];

    int secs = _rtc->getCurrentTime() - p->timestamp;
    if (secs < 60) {
      sprintf(tmp, "%ds", secs);
    } else if (secs < 60*60) {
      sprintf(tmp, "%dm", secs / 60);
    } else {
      sprintf(tmp, "%dh", secs / (60*60));
    }
    display.setCursor(display.width() - BATTERY_GUTTER_WIDTH - display.getTextWidth(tmp), 0);
    display.print(tmp);

    display.drawRect(0, 11, display.width(), 1);  // horiz line

    display.setCursor(0, 14);
    display.setColor(UIColor::secondary_txt);
    char filtered_origin[sizeof(p->origin)];
    display.translateUTF8ToBlocks(filtered_origin, p->origin, sizeof(filtered_origin));
    display.print(filtered_origin);

    display.setCursor(0, 25);
    display.setColor(UIColor::primary_txt);
    char filtered_msg[sizeof(p->msg)];
    display.translateUTF8ToBlocks(filtered_msg, p->msg, sizeof(filtered_msg));
    display.printWordWrap(filtered_msg, display.width());

#if AUTO_OFF_MILLIS==0 // probably e-ink
    return 10000; // 10 s
#else
    return 1000;  // next render after 1000 ms
#endif
  }

  bool handleInput(char c) override {
    if (c == KEY_NEXT || c == KEY_RIGHT) {
      head = (head + MAX_UNREAD_MSGS - 1) % MAX_UNREAD_MSGS;
      num_unread--;
      if (num_unread == 0) {
        _task->gotoHomeScreen();
      }
      return true;
    }
    if (c == KEY_ENTER) {
      num_unread = 0;  // clear unread queue
      _task->gotoHomeScreen();
      return true;
    }
    return false;
  }
};

void UITask::begin(DisplayDriver* display, SensorManager* sensors, NodePrefs* node_prefs) {
  _display = display;
  _sensors = sensors;
  _auto_off = millis() + AUTO_OFF_MILLIS;

#if defined(PIN_USER_BTN)
  user_btn.begin();
#endif
#if defined(PIN_USER_BTN_ANA)
  analog_btn.begin();
#endif

  _node_prefs = node_prefs;

  if (_display != NULL) {
    _display->turnOn();
  }

#ifdef PIN_BUZZER
  buzzer.begin();
  buzzer.quiet(_node_prefs->buzzer_quiet);
  buzzer.startup();
#endif

#ifdef PIN_VIBRATION
  vibration.begin();
#endif

  ui_started_at = millis();
  _alert_expiry = 0;

  splash = new SplashScreen(this);
  home = new HomeScreen(this, &rtc_clock, sensors, node_prefs);
  msg_preview = new MsgPreviewScreen(this, &rtc_clock);

  contact_detail = new ContactDetailScreen(&_nav, this);
  contact_list = new ContactListScreen(&_nav, (ContactDetailScreen*)contact_detail, &rtc_clock);
  contact_messages = new ContactMessagesScreen(&_nav, this, &rtc_clock);
  channel_messages = new ChannelMessagesScreen(&_nav, this);
  channel_list = new ChannelListScreen(&_nav, (ChannelMessagesScreen*)channel_messages, this);
  text_editor = new HierarchicalTextEditorScreen(&_nav, this, node_prefs);
  t9_text_editor = new T9GridTextEditorScreen(&_nav, this, node_prefs);

  radio_confirm = new RadioApplyConfirmScreen(&_nav, this, node_prefs);
  radio_advanced = new RadioAdvancedScreen(&_nav, node_prefs);

  static_assert(RADIO_PRESETS_COUNT == 6, "radio_quick_items below has one hand-written MenuItem per RadioPresets.h entry -- update both together");
  static MenuItem radio_quick_items[] = {
    { RADIO_PRESETS[0].name, nullptr, act_radio_preset_0, this },
    { RADIO_PRESETS[1].name, nullptr, act_radio_preset_1, this },
    { RADIO_PRESETS[2].name, nullptr, act_radio_preset_2, this },
    { RADIO_PRESETS[3].name, nullptr, act_radio_preset_3, this },
    { RADIO_PRESETS[4].name, nullptr, act_radio_preset_4, this },
    { RADIO_PRESETS[5].name, nullptr, act_radio_preset_5, this },
  };
  radio_quick_setup = new ListMenuScreen(&_nav, T(Str::RADIO_QUICK_SETUP), radio_quick_items, RADIO_PRESETS_COUNT);

  static MenuItem radio_menu_items[] = {
    { T(Str::RADIO_QUICK_SETUP), radio_quick_setup, nullptr, nullptr },
    { T(Str::RADIO_ADVANCED),    radio_advanced,    nullptr, nullptr },
  };
  radio_menu = new ListMenuScreen(&_nav, T(Str::MENU_RADIO), radio_menu_items, 2);

  radio_screen = new RadioScreen(&_nav, node_prefs, radio_menu);

  time_screen = new TimeScreen(this, &rtc_clock, node_prefs);

  device_info = new DeviceInfoScreen(&_nav);
  tools_screen = new ToolsScreen(&_nav, this, node_prefs, device_info);

  static MenuItem root_items[] = {
    { T(Str::MENU_CONTACTS),    nullptr,       nullptr,          nullptr },   // target filled in below (contact_list not known until now)
    { T(Str::MENU_CHANNELS),    nullptr,       nullptr,          nullptr },   // target filled in below (channel_list not known until now)
    { T(Str::MENU_ADVERTS),     nullptr,       act_adverts,      this },
    { T(Str::MENU_RADIO),       nullptr,       nullptr,          nullptr },   // target filled in below (radio_screen not known until now)
    { T(Str::MENU_BLUETOOTH),   nullptr,       act_bluetooth,    this },
    { T(Str::MENU_TIME),        nullptr,       act_time,         this },
    { T(Str::MENU_SYSTEM),      nullptr,       act_system,       this },
    { T(Str::MENU_RENAME_NODE), nullptr,       act_rename_node,  this },
    { T(Str::MENU_TOOLS),       nullptr,       nullptr,          nullptr },   // target filled in below (tools_screen not known until now)
    { T(Str::MENU_SHUTDOWN),    nullptr,       act_shutdown,     this },
  };
  root_items[0].target = contact_list;   // Contacts goes straight into the list now -- no "View all" submenu layer (mirrors Channels below)
  root_items[1].target = channel_list;   // Channels goes straight into the list now -- no "View all" submenu layer
  root_items[3].target = radio_screen;   // Radio goes to its own screen now -- see RadioScreen above
  root_items[8].target = tools_screen;   // Tools goes to its own screen now -- see ToolsScreen above
  menu = new ListMenuScreen(&_nav, T(Str::MAIN_MENU), root_items, 10);

  _nav.begin(this, &UITask::applyScreen, menu);

  setCurrScreen(splash);
}

void UITask::applyScreen(void* ctx, UIScreen* screen) {
  ((UITask*)ctx)->setCurrScreen(screen);
}

void UITask::showAlert(const char* text, int duration_millis) {
  strcpy(_alert, text);
  _alert_expiry = millis() + duration_millis;
}

void UITask::notify(UIEventType t) {
#if defined(PIN_BUZZER)
switch(t){
  case UIEventType::contactMessage:
    // gemini's pick
    buzzer.play("MsgRcv3:d=4,o=6,b=200:32e,32g,32b,16c7");
    break;
  case UIEventType::channelMessage:
    buzzer.play("kerplop:d=16,o=6,b=120:32g#,32c#");
    break;
  case UIEventType::ack:
    buzzer.play("ack:d=32,o=8,b=120:c");
    break;
  case UIEventType::roomMessage:
  case UIEventType::newContactMessage:
  case UIEventType::none:
  default:
    break;
}
#endif

#ifdef PIN_VIBRATION
  // Trigger vibration for all UI events except none
  if (t != UIEventType::none) {
    vibration.trigger();
  }
#endif
}


void UITask::msgRead(int msgcount) {
  _msgcount = msgcount;
  if (msgcount == 0) {
    gotoHomeScreen();
  }
}

void UITask::newMsg(uint8_t path_len, const char* from_name, const char* text, int msgcount) {
  _msgcount = msgcount;

  ((MsgPreviewScreen *) msg_preview)->addPreview(path_len, from_name, text);
  setCurrScreen(msg_preview);

  if (_display != NULL) {
    if (!_display->isOn() && !hasConnection()) {
      _display->turnOn();
    }
    if (_display->isOn()) {
    _auto_off = millis() + AUTO_OFF_MILLIS;  // extend the auto-off timer
    _next_refresh = 100;  // trigger refresh
    }
  }
}

void UITask::userLedHandler() {
#ifdef PIN_STATUS_LED
  int cur_time = millis();
  if (cur_time > next_led_change) {
    if (led_state == 0) {
      led_state = 1;
      if (_msgcount > 0) {
        last_led_increment = LED_ON_MSG_MILLIS;
      } else {
        last_led_increment = LED_ON_MILLIS;
      }
      next_led_change = cur_time + last_led_increment;
    } else {
      led_state = 0;
      next_led_change = cur_time + LED_CYCLE_MILLIS - last_led_increment;
    }
    digitalWrite(PIN_STATUS_LED, led_state == LED_STATE_ON);
  }
#endif
}

void UITask::setCurrScreen(UIScreen* c) {
  curr = c;
  _next_refresh = 100;
}

void UITask::gotoMenuScreen() {
  setCurrScreen(menu);
}

void UITask::gotoHomePage(uint8_t page) {
  ((HomeScreen *) home)->setPage(page);
  setCurrScreen(home);
}

// Which concrete editor is "active" right now -- see the field comments in
// UITask.h. Both screens are always constructed (in begin()), so this can
// change (via NodePrefs::keyboard_style_t9, flipped from ToolsScreen) and
// take effect on the very next gotoX() call, no rebuild/reboot needed.
TextEntryScreen* UITask::activeTextEditor() {
  return _node_prefs->keyboard_style_t9
    ? (TextEntryScreen*) t9_text_editor
    : (TextEntryScreen*) text_editor;
}

void UITask::gotoRenameNode() {
  auto* ed = activeTextEditor();
  ed->reset(TextEntryScreen::Purpose::RENAME_NODE, _node_prefs->node_name, sizeof(_node_prefs->node_name) - 1);
  _nav.push(ed);
}

void UITask::gotoAddHashtagChannel() {
  auto* ed = activeTextEditor();
  ed->reset(TextEntryScreen::Purpose::ADD_HASHTAG_CHANNEL, nullptr, 25);   // "#" + up to 25 chars still fits ChannelDetails::name[32]-1
  _nav.push(ed);
}

void UITask::gotoComposeChannelMessage(uint8_t channel_idx) {
  auto* ed = activeTextEditor();
  ed->reset(TextEntryScreen::Purpose::COMPOSE_CHANNEL_MESSAGE, nullptr, 64);
  ed->setChannelIdx(channel_idx);
  _nav.push(ed);
}

void UITask::gotoComposeContactMessage(const ContactInfo& recipient) {
  auto* ed = activeTextEditor();
  ed->reset(TextEntryScreen::Purpose::COMPOSE_CONTACT_MESSAGE, nullptr, 64);
  ed->setRecipient(recipient);
  _nav.push(ed);
}

void UITask::gotoContactMessages(const ContactInfo& contact) {
  ((ContactMessagesScreen *) contact_messages)->setContact(contact, MyMesh::makeContactMsgLogKey(contact));
  _nav.push(contact_messages);
}

void UITask::gotoRadioConfirmPreset(int preset_idx) {
  const RadioPreset& p = RADIO_PRESETS[preset_idx];
  ((RadioApplyConfirmScreen *) radio_confirm)->stage(p.name, p.freq, p.bw, p.sf, p.cr);
  _nav.push(radio_confirm);
}

void UITask::gotoTimeScreen() {
  ((TimeScreen *) time_screen)->reload();   // always start from the current time, not a stale previous visit
  setCurrScreen(time_screen);
}

/*
  hardware-agnostic pre-shutdown activity should be done here
*/
void UITask::shutdown(bool restart){

  #ifdef PIN_BUZZER
  /* note: we have a choice here -
     we can do a blocking buzzer.loop() with non-deterministic consequences
     or we can set a flag and delay the shutdown for a couple of seconds
     while a non-blocking buzzer.loop() plays out in UITask::loop()
  */
  buzzer.shutdown();
  uint32_t buzzer_timer = millis(); // fail-safe shutdown
  while (buzzer.isPlaying() && (millis() - 2500) < buzzer_timer)
    buzzer.loop();

  #endif // PIN_BUZZER

  if (restart) {
    _board->reboot();
  } else {
    _display->turnOff();
    radio_driver.powerOff();
    _board->powerOff();
  }
}

bool UITask::isButtonPressed() const {
#ifdef PIN_USER_BTN
  return user_btn.isPressed();
#else
  return false;
#endif
}

void UITask::loop() {
  char c = 0;
#if UI_HAS_JOYSTICK
  // Only arm OK's double-click detection while the current screen actually
  // wants it (e.g. the text editor's root menu, TimeScreen) -- keeps every
  // other OK press in the UI resolving instantly instead of paying the
  // multi-click window's delay. See UIScreen::wantsOkDoubleClick()/
  // KEY_ENTER_DOUBLE. Deliberately checks 'curr' (the actually-displayed
  // screen), not _nav.current() -- they agree for every NavStack-pushed
  // screen (Radio, the text editor, Contacts, Channels: push() calls
  // setCurrScreen() internally), but TimeScreen (like Bluetooth/Advert/
  // GPS/Sensors) bypasses NavStack entirely via gotoTimeScreen()'s direct
  // setCurrScreen() call, so _nav.current() would still be the main menu
  // and its double-click would never arm.
  user_btn.setMultiClickWindow(curr && curr->wantsOkDoubleClick()
                                  ? MomentaryButton::DEFAULT_MULTI_CLICK_WINDOW_MS : 0);

  int ev = user_btn.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_ENTER);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_ENTER);  // REVISIT: could be mapped to different key code
  } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
    c = checkDisplayOn(KEY_ENTER_DOUBLE);
  }
  ev = joystick_left.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_LEFT);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_LEFT);
  }
  ev = joystick_right.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_RIGHT);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_RIGHT);
  }
  ev = joystick_up.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_UP);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_UP);
  }
  ev = joystick_down.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_DOWN);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_DOWN);
  }
  ev = back_btn.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_CANCEL);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_CANCEL);
  } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
    c = handleTripleClick(KEY_SELECT);
  }
#elif defined(PIN_USER_BTN)
  int ev = user_btn.check();
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_NEXT);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_ENTER);
  } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
    c = handleDoubleClick(KEY_PREV);
  } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
    c = handleTripleClick(KEY_SELECT);
  }
#endif
#if defined(PIN_USER_BTN_ANA)
  if (abs(millis() - _analogue_pin_read_millis) > 10) {
    int ev = analog_btn.check();
    if (ev == BUTTON_EVENT_CLICK) {
      c = checkDisplayOn(KEY_NEXT);
    } else if (ev == BUTTON_EVENT_LONG_PRESS) {
      c = handleLongPress(KEY_ENTER);
    } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
      c = handleDoubleClick(KEY_PREV);
    } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
      c = handleTripleClick(KEY_SELECT);
    }
    _analogue_pin_read_millis = millis();
  }
#endif
#if defined(BACKLIGHT_BTN)
  if (millis() > next_backlight_btn_check) {
    bool touch_state = digitalRead(PIN_BUTTON2);
#if defined(DISP_BACKLIGHT)
    digitalWrite(DISP_BACKLIGHT, !touch_state);
#elif defined(EXP_PIN_BACKLIGHT)
    expander.digitalWrite(EXP_PIN_BACKLIGHT, !touch_state);
#endif
    next_backlight_btn_check = millis() + 300;
  }
#endif

  if (c != 0 && curr) {
    curr->handleInput(c);
    _auto_off = millis() + AUTO_OFF_MILLIS;   // extend auto-off timer
    _next_refresh = 100;  // trigger refresh
  }

  userLedHandler();

#ifdef PIN_BUZZER
  if (buzzer.isPlaying())  buzzer.loop();
#endif

  if (curr) curr->poll();

  if (_display != NULL && _display->isOn()) {
    if (millis() >= _next_refresh && curr) {
      _display->startFrame();
      int delay_millis = curr->render(*_display);
      renderBatteryIndicator(*_display, getBattMilliVolts());   // every screen, drawn on top
      if (millis() < _alert_expiry) {  // render alert popup
        _display->setTextSize(1);
        int y = _display->height() / 3;
        int p = _display->height() / 32;
        _display->setColor(UIColor::popup_bkg);
        _display->fillRect(p, y, _display->width() - p*2, y);
        _display->setColor(UIColor::popup_txt);  // draw box border
        _display->drawRect(p, y, _display->width() - p*2, y);
        _display->drawTextCentered(_display->width() / 2, y + p*3, _alert);
        _next_refresh = _alert_expiry;   // will need refresh when alert is dismissed
      } else {
        _next_refresh = millis() + delay_millis;
      }
      _display->endFrame();
    }
#if AUTO_OFF_MILLIS > 0
#ifdef KEEP_DISPLAY_ON_USB
    // Opt-in: refresh the auto-off deadline while externally powered, so the
    // timer counts from the moment external power is removed. Off by default
    // because OLED panels burn in quickly; only enable for LCD targets or
    // where the display is replaceable.
    if (board.isExternalPowered()) {
      _auto_off = millis() + AUTO_OFF_MILLIS;
    }
#endif
    if (millis() > _auto_off) {
      _display->turnOff();
    }
#endif
  }

#ifdef PIN_VIBRATION
  vibration.loop();
#endif

#ifdef AUTO_SHUTDOWN_MILLIVOLTS
  if (millis() > next_batt_chck) {
    uint16_t milliVolts = getBattMilliVolts();
    if (milliVolts > 0 && milliVolts < AUTO_SHUTDOWN_MILLIVOLTS) {
      if(!board.isExternalPowered()) {
        if (_display != NULL) {
          _display->startFrame();
          _display->setTextSize(2);
          _display->setColor(UIColor::warning_txt);
          _display->drawTextCentered(_display->width() / 2, 20, T(Str::LOW_BATTERY));
          _display->drawTextCentered(_display->width() / 2, 40, T(Str::SHUTTING_DOWN));
          _display->endFrame();
          if (_display->isEink() == false) { delay(3000); }
        }
        shutdown();
      }
    }
    next_batt_chck = millis() + 8000;
  }
#endif
}

char UITask::checkDisplayOn(char c) {
  if (_display != NULL) {
    if (!_display->isOn()) {
      _display->turnOn();   // turn display on and consume event
      c = 0;
    }
    _auto_off = millis() + AUTO_OFF_MILLIS;   // extend auto-off timer
    _next_refresh = 0;  // trigger refresh
  }
  return c;
}

char UITask::handleLongPress(char c) {
  if (millis() - ui_started_at < 8000) {   // long press in first 8 seconds since startup -> CLI/rescue
    the_mesh.enterCLIRescue();
    return 0;   // consume event
  }
  // OK/Back get their own distinct long-press codes so a screen can tell a
  // long press apart from a short one (e.g. the hierarchical text editor's
  // space-vs-mode-menu and back-vs-exit distinctions) -- everything else
  // (the four directions) intentionally still collapses to its own
  // short-press code, since nothing needs that distinction.
  if (c == KEY_ENTER) return KEY_ENTER_LONG;
  if (c == KEY_CANCEL) return KEY_CANCEL_LONG;
  return c;
}

char UITask::handleDoubleClick(char c) {
  MESH_DEBUG_PRINTLN("UITask: double-click triggered");
  checkDisplayOn(c);
  return c;
}

char UITask::handleTripleClick(char c) {
  MESH_DEBUG_PRINTLN("UITask: triple click triggered");
  checkDisplayOn(c);
  toggleBuzzer();
  c = 0;
  return c;
}

bool UITask::getGPSState() {
  if (_sensors != NULL) {
    int num = _sensors->getNumSettings();
    for (int i = 0; i < num; i++) {
      if (strcmp(_sensors->getSettingName(i), "gps") == 0) {
        return !strcmp(_sensors->getSettingValue(i), "1");
      }
    }
  }
  return false;
}

void UITask::toggleGPS() {
    if (_sensors != NULL) {
    // toggle GPS on/off
    int num = _sensors->getNumSettings();
    for (int i = 0; i < num; i++) {
      if (strcmp(_sensors->getSettingName(i), "gps") == 0) {
        if (strcmp(_sensors->getSettingValue(i), "1") == 0) {
          _sensors->setSettingValue("gps", "0");
          _node_prefs->gps_enabled = 0;
          notify(UIEventType::ack);
        } else {
          _sensors->setSettingValue("gps", "1");
          _node_prefs->gps_enabled = 1;
          notify(UIEventType::ack);
        }
        the_mesh.savePrefs();
        showAlert(_node_prefs->gps_enabled ? T(Str::GPS_ENABLED) : T(Str::GPS_DISABLED), 800);
        _next_refresh = 0;
        break;
      }
    }
  }
}

void UITask::toggleBuzzer() {
    // Toggle buzzer quiet mode
  #ifdef PIN_BUZZER
    if (buzzer.isQuiet()) {
      buzzer.quiet(false);
      notify(UIEventType::ack);
    } else {
      buzzer.quiet(true);
    }
    _node_prefs->buzzer_quiet = buzzer.isQuiet();
    the_mesh.savePrefs();
    showAlert(buzzer.isQuiet() ? T(Str::BUZZER_OFF) : T(Str::BUZZER_ON), 800);
    _next_refresh = 0;  // trigger refresh
  #endif
}
