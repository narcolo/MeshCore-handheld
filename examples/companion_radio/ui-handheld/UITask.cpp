#include "UITask.h"
#include <helpers/TxtDataHelpers.h>
#include "../MyMesh.h"
#include "target.h"
#include "Nav.h"
#include "Widgets.h"
#include "Lang.h"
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

#include "icons.h"
#include "TextInputState.h"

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
class HierarchicalTextEditorScreen : public UIScreen {
public:
  enum class Purpose { RENAME_NODE, ADD_HASHTAG_CHANNEL, COMPOSE_CHANNEL_MESSAGE, COMPOSE_CONTACT_MESSAGE };
  static const int BUF_CAP = 160;   // matches MSG_LOG_TEXT_LEN, the largest of the four uses

  HierarchicalTextEditorScreen(NavStack* nav, UITask* task, NodePrefs* prefs)
    : _nav(nav), _task(task), _prefs(prefs) {}

  // prefill_utf8: existing text to start from (real UTF-8, e.g. straight
  // from NodePrefs::node_name), or nullptr/"" for blank.
  void reset(Purpose purpose, const char* prefill_utf8, int max_len) {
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
  void setChannelIdx(uint8_t idx) { _channel_idx = idx; }
  void setRecipient(const ContactInfo& c) { _recipient = c; }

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
    display.setColor(DisplayDriver::GREEN);
    display.drawTextRightAlign(display.width(), 0, modeTag);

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
    int textAreaWidth = display.width() - display.getTextWidth(modeTag) - 4;
    int start = total;
    while (start > 0 && display.getTextWidth(text + start - 1) <= textAreaWidth) start--;
    display.setColor(DisplayDriver::LIGHT);
    display.setCursor(0, 0);
    display.print(text + start);
    display.setColor(DisplayDriver::YELLOW);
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
    // compact TomThumb font (see DisplayDriver::setCompactFont()) instead
    // of this screen's normal font -- PolishFont5x7/the classic font are
    // both too wide to fit "hold=mode" alongside the rest on one 128px
    // row; TomThumb's ~4px advance leaves plenty of room.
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
    display.setColor(DisplayDriver::LIGHT);
    display.fillRect(0, 56, display.width(), display.height() - 56);
    display.setColor(DisplayDriver::DARK);
    // y=63 (the screen's last row), not 56 -- unlike PolishFont5x7 (authored
    // with yOffset=0 specifically to fake top-left-origin positioning),
    // TomThumb is a normal baseline-anchored GFXfont: setCursor(x,y) here
    // means "y is the text baseline", and its glyphs extend upward from
    // there (as much as 5px) but never *below* the baseline, so anchoring
    // at the last row draws entirely inside the bar above with no clipping.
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
    display.setColor(highlighted ? DisplayDriver::LIGHT : DisplayDriver::GREEN);
    if (highlighted) {
      int w = display.getTextWidth(text);
      int hx = centered ? x - w / 2 : (x > display.width() / 2 ? x - w : x);
      display.fillRect(hx - 1, y - 1, w + 2, 10);
      display.setColor(DisplayDriver::DARK);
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
    display.setColor(DisplayDriver::BLUE);
    int logoWidth = 128;
    display.drawXbm((display.width() - logoWidth) / 2, 3, meshcore_logo, logoWidth, 13);

    // meshcore website
    const char* website = "https://meshcore.io";
    display.setColor(DisplayDriver::LIGHT);
    display.setTextSize(1);
    uint16_t websiteWidth = display.getTextWidth(website);
    display.setCursor((display.width() - websiteWidth) / 2, 22);
    display.print(website);

    // version info
    display.setColor(DisplayDriver::LIGHT);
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

class HomeScreen : public UIScreen {
public:
  enum HomePage {
    FIRST,
    RADIO,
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

  void renderBatteryIndicator(DisplayDriver& display, uint16_t batteryMilliVolts) {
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
    int iconWidth = 24;
    int iconHeight = 10;
    int iconX = display.width() - iconWidth - 5; // Position the icon near the top-right corner
    int iconY = 0;
    display.setColor(DisplayDriver::GREEN);

    // battery outline
    display.drawRect(iconX, iconY, iconWidth, iconHeight);

    // battery "cap"
    display.fillRect(iconX + iconWidth, iconY + (iconHeight / 4), 3, iconHeight / 2);

    // fill the battery based on the percentage
    int fillWidth = (batteryPercentage * (iconWidth - 4)) / 100;
    display.fillRect(iconX + 2, iconY + 2, fillWidth, iconHeight - 4);

    // show muted icon if buzzer is muted
#ifdef PIN_BUZZER
    if (_task->isBuzzerQuiet()) {
      display.setColor(DisplayDriver::RED);
      display.drawXbm(iconX - 9, iconY + 1, muted_icon, 8, 8);
    }
#endif
  }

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
    display.setColor(DisplayDriver::GREEN);
    char filtered_name[sizeof(_node_prefs->node_name)];
    display.translateUTF8ToBlocks(filtered_name, _node_prefs->node_name, sizeof(filtered_name));
    display.setCursor(0, 0);
    display.print(filtered_name);

    // battery voltage
    renderBatteryIndicator(display, _task->getBattMilliVolts());

    if (_page == HomePage::FIRST) {
      display.setColor(DisplayDriver::YELLOW);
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
        display.setColor(DisplayDriver::GREEN);
        display.setTextSize(1);
        display.drawTextCentered(display.width() / 2, 43, T(Str::CONNECTED));

      } else if (the_mesh.getBLEPin() != 0) { // BT pin
        display.setColor(DisplayDriver::RED);
        display.setTextSize(2);
        sprintf(tmp, "Pin:%d", the_mesh.getBLEPin());
        display.drawTextCentered(display.width() / 2, 43, tmp);
      }
    } else if (_page == HomePage::RADIO) {
      display.setColor(DisplayDriver::YELLOW);
      display.setTextSize(1);
      // freq / sf
      display.setCursor(0, 20);
      sprintf(tmp, "FQ: %06.3f   SF: %d", _node_prefs->freq, _node_prefs->sf);
      display.print(tmp);

      display.setCursor(0, 31);
      sprintf(tmp, "BW: %03.2f     CR: %d", _node_prefs->bw, _node_prefs->cr);
      display.print(tmp);

      // tx power,  noise floor
      display.setCursor(0, 42);
      sprintf(tmp, "TX: %ddBm", _node_prefs->tx_power_dbm);
      display.print(tmp);
      display.setCursor(0, 53);
      sprintf(tmp, "Noise floor: %d", radio_driver.getNoiseFloor());
      display.print(tmp);
    } else if (_page == HomePage::BLUETOOTH) {
      display.setColor(DisplayDriver::GREEN);
      display.drawXbm((display.width() - 32) / 2, 18,
          _task->isSerialEnabled() ? bluetooth_on : bluetooth_off,
          32, 32);
      display.setTextSize(1);
      snprintf(tmp, sizeof(tmp), "%s%s", T(Str::TOGGLE_PREFIX), pressLabel());
      display.drawTextCentered(display.width() / 2, 64 - 11, tmp);
    } else if (_page == HomePage::ADVERT) {
      display.setColor(DisplayDriver::GREEN);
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
      display.setColor(DisplayDriver::GREEN);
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
      if (_task->isSerialEnabled()) {  // toggle Bluetooth on/off
        _task->disableSerial();
      } else {
        _task->enableSerial();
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

class DummyScreen : public UIScreen {
  UITask* _task;
  const char* _title;

public:
  DummyScreen(UITask* task) : _task(task), _title("?") { }

  void setTitle(const char* title) { _title = title; }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(DisplayDriver::YELLOW);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);  // horiz line

    display.setColor(DisplayDriver::LIGHT);
    display.drawTextCentered(display.width() / 2, 28, T(Str::NOT_IMPLEMENTED));
    display.setColor(DisplayDriver::GREEN);
    display.drawTextCentered(display.width() / 2, 64 - 11, T(Str::BACK_RETURN));
    return 5000;
  }

  bool handleInput(char c) override {
    if (c == KEY_CANCEL || c == KEY_LEFT || c == KEY_ENTER) {
      _task->gotoMenuScreen();
      return true;
    }
    return false;
  }
};

// Temporary debug aid: shows all 16 Polish glyphs in numbered groups
// (group N = base-lower, base-upper, diacritic-lower, diacritic-upper) so
// mismatches between "what should render" and "what actually renders" can
// be pinned down precisely instead of guessed from a photo. Reachable via
// the "Time" menu item for now -- remove once the font is confirmed correct.
class FontTestScreen : public UIScreen {
  UITask* _task;
public:
  explicit FontTestScreen(UITask* task) : _task(task) { }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(DisplayDriver::YELLOW);
    display.setCursor(0, 0);
    display.print("UTF8 transcoded");
    display.drawRect(0, 11, display.width(), 1);

    // Same literal UTF-8 source text as the earlier raw test, but this time
    // routed through translateUTF8ToBlocks() (PolishSSD1306Display's override)
    // before printing -- confirms the paired-byte UTF-8 decode lands each
    // letter on its correct 0x80-0x91 codepoint instead of the raw per-byte
    // collisions seen without transcoding.
    display.setColor(DisplayDriver::LIGHT);
    char line[32];
    display.setCursor(0, 14);
    display.translateUTF8ToBlocks(line, "aAąĄcCćĆeEęĘlLł", sizeof(line));
    display.print(line);
    display.setCursor(0, 26);
    display.translateUTF8ToBlocks(line, "ŁnNńŃoOóÓsSśŚzZ", sizeof(line));
    display.print(line);
    display.setCursor(0, 38);
    display.translateUTF8ToBlocks(line, "żŻźŹ", sizeof(line));
    display.print(line);
    return 5000;
  }

  bool handleInput(char c) override {
    if (c == KEY_CANCEL || c == KEY_LEFT || c == KEY_ENTER) {
      _task->gotoMenuScreen();
      return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------------------
// Root menu + Contacts submenu, built on NavStack/ListMenuScreen/FormScreen
// (Nav.h, Widgets.h). Real push/pop navigation: CANCEL inside the Contacts
// subtree pops one level (contact detail -> contact list -> Contacts menu ->
// main menu), it doesn't jump straight back to the main menu like the old
// flat MenuScreen did.
//
// A handful of root items (Messages, Adverts, Radio, ...) don't push a fixed
// screen -- they configure the shared HomeScreen/DummyScreen singleton first
// (setPage()/setTitle()) via UITask's existing gotoHomePage()/gotoDummyScreen(),
// exactly as before. Those go through MenuItem::onEnter rather than ::target,
// and deliberately bypass NavStack (same as HomeScreen/DummyScreen's own
// CANCEL handling, which still calls _task->gotoMenuScreen() directly) --
// there is no submenu tree under them yet, so there's nothing to desync.
// ---------------------------------------------------------------------------
static void act_adverts(void* ctx)   { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::ADVERT); }
static void act_radio(void* ctx)     { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::RADIO); }
static void act_bluetooth(void* ctx) { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::BLUETOOTH); }
static void act_time(void* ctx)      { ((UITask*)ctx)->gotoFontTest(); }  // TEMPORARY: was gotoDummyScreen("Time")
static void act_system(void* ctx)    { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::FIRST); }
static void act_tools(void* ctx)     { ((UITask*)ctx)->gotoDummyScreen("Tools"); }
static void act_shutdown(void* ctx)  { ((UITask*)ctx)->gotoHomePage(HomeScreen::HomePage::SHUTDOWN); }
static void act_rename_node(void* ctx) { ((UITask*)ctx)->gotoRenameNode(); }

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
  ContactMessagesScreen(NavStack* nav, UITask* task) : _nav(nav), _task(task) { memset(&_key, 0, sizeof(_key)); }

  // Line height of the body text, and how many lines fit between the
  // timestamp row (y=14) and the bottom of the screen -- shared by
  // render()/handleInput() so scroll clamping always agrees with what's
  // actually drawn.
  static const int LINE_H = 8;
  static const int TEXT_TOP = 25;
  static const int VISIBLE_LINES = 4;   // (64-25)/8, floor

  void setContact(const ContactInfo& contact, const MsgLogKey& key) {
    _contact = contact;
    _key = key;
    display.translateUTF8ToBlocks(_title, contact.name, sizeof(_title));
    _pos = 0; // 0 = newest
    _scroll_line = 0;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(DisplayDriver::YELLOW);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);

    MsgLogRecord msg;
    int filled = 0, total = 0;
    if (!the_mesh.getVisibleMessagePage(_key, _pos, &msg, 1, filled, total) || filled == 0) {
      display.setColor(DisplayDriver::LIGHT);
      display.drawTextCentered(display.width() / 2, 30, T(Str::NO_MESSAGES_YET));
      return 2000;
    }

    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%d/%d", _pos + 1, total);
    display.setColor(DisplayDriver::GREEN);
    display.setCursor(display.width() - display.getTextWidth(tmp) - 2, 0);
    display.print(tmp);

    // Absolute time, not elapsed-since math -- msg.timestamp is this
    // device's own receive/send-time, so just format it directly rather
    // than subtracting against "now". A text marker (not color -- see
    // ChannelMessagesScreen's comment) distinguishes outgoing from received.
    DateTime dt(msg.timestamp);
    char timebuf[16];
    bool outgoing = (msg.flags & MSG_LOG_FLAG_OUTGOING) != 0;
    snprintf(timebuf, sizeof(timebuf), "%s%02d:%02d %d %s", outgoing ? "> " : "",
             dt.hour(), dt.minute(), dt.day(), monthAbbrev(dt.month()));
    display.setCursor(0, 14);
    display.setColor(DisplayDriver::GREEN);
    display.print(timebuf);

    // msg.text is NOT guaranteed null-terminated beyond msg.text_len (see
    // MsgLog.h) -- copy exactly text_len bytes into a scratch buffer with
    // an explicit terminator before it ever reaches translateUTF8ToBlocks(),
    // which scans for NUL with a lookahead read.
    char text_scratch[MSG_LOG_TEXT_LEN + 1];
    uint8_t text_len = msg.text_len > MSG_LOG_TEXT_LEN ? MSG_LOG_TEXT_LEN : msg.text_len;
    memcpy(text_scratch, msg.text, text_len);
    text_scratch[text_len] = 0;

    display.setColor(DisplayDriver::LIGHT);
    char filtered_msg[sizeof(text_scratch)];
    display.translateUTF8ToBlocks(filtered_msg, text_scratch, sizeof(filtered_msg));

    // Reserve a narrow right-edge column for the scroll indicators drawn
    // below, so a full-width line of text never collides with them.
    int text_width = display.width() - 10;
    int total_lines = renderScrolledText(display, filtered_msg, 0, 0, text_width, LINE_H, 0, 0);   // dry run: count only
    if (_scroll_line > total_lines - VISIBLE_LINES) _scroll_line = total_lines - VISIBLE_LINES;
    if (_scroll_line < 0) _scroll_line = 0;
    renderScrolledText(display, filtered_msg, 0, TEXT_TOP, text_width, LINE_H, _scroll_line, VISIBLE_LINES);

    display.setColor(DisplayDriver::GREEN);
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
    display.setColor(DisplayDriver::YELLOW);
    display.setCursor(0, 0);
    display.print(T(Str::MENU_CONTACTS));
    display.drawRect(0, 11, display.width(), 1);

    if (n == 0) {
      display.setColor(DisplayDriver::LIGHT);
      display.drawTextCentered(display.width() / 2, 30, T(Str::NO_CONTACTS_YET));
      return 2000;
    }

    if (_sel >= n) _sel = n - 1;   // list can shrink between renders
    scrollToSel();

    for (int vi = 0; vi < VISIBLE_ROWS; vi++) {
      int idx = _top + vi;
      if (idx >= n) break;
      ContactInfo c;
      the_mesh.getContactByIdx(idx, c);
      int y = 14 + vi * ROW_H;
      if (idx == _sel) {
        display.setColor(DisplayDriver::LIGHT);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(DisplayDriver::DARK);
      } else {
        display.setColor(DisplayDriver::LIGHT);
      }
      char filtered_name[sizeof(c.name)];
      display.translateUTF8ToBlocks(filtered_name, c.name, sizeof(filtered_name));
      display.setCursor(6, y + 2);
      display.print(filtered_name);
    }

    display.setColor(DisplayDriver::GREEN);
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
      if (the_mesh.getContactByIdx(_sel, ci)) {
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

  void setChannel(uint8_t channel_idx, const MsgLogKey& key, const char* channel_name) {
    _channel_idx = channel_idx;
    _key = key;
    display.translateUTF8ToBlocks(_title, channel_name, sizeof(_title));
    _pos = 0; // 0 = newest
    _scroll_line = 0;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(DisplayDriver::YELLOW);
    display.setCursor(0, 0);
    display.print(_title);
    display.drawRect(0, 11, display.width(), 1);

    MsgLogRecord msg;
    int filled = 0, total = 0;
    if (!the_mesh.getVisibleMessagePage(_key, _pos, &msg, 1, filled, total) || filled == 0) {
      display.setColor(DisplayDriver::LIGHT);
      display.drawTextCentered(display.width() / 2, 30, T(Str::NO_MESSAGES_YET));
      return 2000;
    }

    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%d/%d", _pos + 1, total);
    display.setColor(DisplayDriver::GREEN);
    display.setCursor(display.width() - display.getTextWidth(tmp) - 2, 0);
    display.print(tmp);

    // Absolute time, not elapsed-since math -- msg.timestamp is this
    // device's own receive-time (see MyMesh::onChannelMessageRecv()), so
    // just format it directly rather than subtracting against "now".
    // On a b/w display DisplayDriver::Color's non-DARK values all render
    // identically (see that header's own comment) -- a text marker, not
    // a color, is what actually distinguishes outgoing from received here.
    DateTime dt(msg.timestamp);
    char timebuf[16];
    bool outgoing = (msg.flags & MSG_LOG_FLAG_OUTGOING) != 0;
    snprintf(timebuf, sizeof(timebuf), "%s%02d:%02d %d %s", outgoing ? "> " : "",
             dt.hour(), dt.minute(), dt.day(), monthAbbrev(dt.month()));
    display.setCursor(0, 14);
    display.setColor(DisplayDriver::GREEN);
    display.print(timebuf);

    // msg.text is NOT guaranteed null-terminated beyond msg.text_len (see
    // MsgLog.h) -- copy exactly text_len bytes into a scratch buffer with
    // an explicit terminator before it ever reaches translateUTF8ToBlocks(),
    // which scans for NUL with a lookahead read.
    char text_scratch[MSG_LOG_TEXT_LEN + 1];
    uint8_t text_len = msg.text_len > MSG_LOG_TEXT_LEN ? MSG_LOG_TEXT_LEN : msg.text_len;
    memcpy(text_scratch, msg.text, text_len);
    text_scratch[text_len] = 0;

    display.setColor(DisplayDriver::LIGHT);
    char filtered_msg[sizeof(text_scratch)];
    display.translateUTF8ToBlocks(filtered_msg, text_scratch, sizeof(filtered_msg));

    // Reserve a narrow right-edge column for the scroll indicators drawn
    // below, so a full-width line of text never collides with them.
    int text_width = display.width() - 10;
    int total_lines = renderScrolledText(display, filtered_msg, 0, 0, text_width, LINE_H, 0, 0);   // dry run: count only
    if (_scroll_line > total_lines - VISIBLE_LINES) _scroll_line = total_lines - VISIBLE_LINES;
    if (_scroll_line < 0) _scroll_line = 0;
    renderScrolledText(display, filtered_msg, 0, TEXT_TOP, text_width, LINE_H, _scroll_line, VISIBLE_LINES);

    display.setColor(DisplayDriver::GREEN);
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
    display.setColor(DisplayDriver::YELLOW);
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
        display.setColor(DisplayDriver::LIGHT);
        display.fillRect(0, y, display.width(), ROW_H);
        display.setColor(DisplayDriver::DARK);
      } else {
        display.setColor(DisplayDriver::LIGHT);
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

    display.setColor(DisplayDriver::GREEN);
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
    display.setColor(DisplayDriver::GREEN);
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
    display.setCursor(display.width() - display.getTextWidth(tmp) - 2, 0);
    display.print(tmp);

    display.drawRect(0, 11, display.width(), 1);  // horiz line

    display.setCursor(0, 14);
    display.setColor(DisplayDriver::YELLOW);
    char filtered_origin[sizeof(p->origin)];
    display.translateUTF8ToBlocks(filtered_origin, p->origin, sizeof(filtered_origin));
    display.print(filtered_origin);

    display.setCursor(0, 25);
    display.setColor(DisplayDriver::LIGHT);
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
  dummy = new DummyScreen(this);

  contact_detail = new ContactDetailScreen(&_nav, this);
  contact_list = new ContactListScreen(&_nav, (ContactDetailScreen*)contact_detail, &rtc_clock);
  contact_messages = new ContactMessagesScreen(&_nav, this);
  channel_messages = new ChannelMessagesScreen(&_nav, this);
  channel_list = new ChannelListScreen(&_nav, (ChannelMessagesScreen*)channel_messages, this);
  text_editor = new HierarchicalTextEditorScreen(&_nav, this, node_prefs);
  font_test = new FontTestScreen(this);   // TEMPORARY -- remove once PolishFont5x7 is confirmed correct

  static MenuItem root_items[] = {
    { T(Str::MENU_CONTACTS),    nullptr,       nullptr,          nullptr },   // target filled in below (contact_list not known until now)
    { T(Str::MENU_CHANNELS),    nullptr,       nullptr,          nullptr },   // target filled in below (channel_list not known until now)
    { T(Str::MENU_ADVERTS),     nullptr,       act_adverts,      this },
    { T(Str::MENU_RADIO),       nullptr,       act_radio,        this },
    { T(Str::MENU_BLUETOOTH),   nullptr,       act_bluetooth,    this },
    { T(Str::MENU_TIME),        nullptr,       act_time,         this },
    { T(Str::MENU_SYSTEM),      nullptr,       act_system,       this },
    { T(Str::MENU_RENAME_NODE), nullptr,       act_rename_node,  this },
    { T(Str::MENU_TOOLS),       nullptr,       act_tools,        this },
    { T(Str::MENU_SHUTDOWN),    nullptr,       act_shutdown,     this },
  };
  root_items[0].target = contact_list;   // Contacts goes straight into the list now -- no "View all" submenu layer (mirrors Channels below)
  root_items[1].target = channel_list;   // Channels goes straight into the list now -- no "View all" submenu layer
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

void UITask::gotoDummyScreen(const char* title) {
  ((DummyScreen *) dummy)->setTitle(title);
  setCurrScreen(dummy);
}

void UITask::gotoRenameNode() {
  auto* ed = (HierarchicalTextEditorScreen*) text_editor;
  ed->reset(HierarchicalTextEditorScreen::Purpose::RENAME_NODE, _node_prefs->node_name, sizeof(_node_prefs->node_name) - 1);
  _nav.push(text_editor);
}

void UITask::gotoAddHashtagChannel() {
  auto* ed = (HierarchicalTextEditorScreen*) text_editor;
  ed->reset(HierarchicalTextEditorScreen::Purpose::ADD_HASHTAG_CHANNEL, nullptr, 25);   // "#" + up to 25 chars still fits ChannelDetails::name[32]-1
  _nav.push(text_editor);
}

void UITask::gotoComposeChannelMessage(uint8_t channel_idx) {
  auto* ed = (HierarchicalTextEditorScreen*) text_editor;
  ed->reset(HierarchicalTextEditorScreen::Purpose::COMPOSE_CHANNEL_MESSAGE, nullptr, 64);
  ed->setChannelIdx(channel_idx);
  _nav.push(text_editor);
}

void UITask::gotoComposeContactMessage(const ContactInfo& recipient) {
  auto* ed = (HierarchicalTextEditorScreen*) text_editor;
  ed->reset(HierarchicalTextEditorScreen::Purpose::COMPOSE_CONTACT_MESSAGE, nullptr, 64);
  ed->setRecipient(recipient);
  _nav.push(text_editor);
}

void UITask::gotoContactMessages(const ContactInfo& contact) {
  ((ContactMessagesScreen *) contact_messages)->setContact(contact, MyMesh::makeContactMsgLogKey(contact));
  _nav.push(contact_messages);
}

void UITask::gotoFontTest() {   // TEMPORARY -- remove once PolishFont5x7 is confirmed correct
  setCurrScreen(font_test);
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
  // wants it (e.g. the text editor's root menu) -- keeps every other OK
  // press in the UI resolving instantly instead of paying the multi-click
  // window's delay. See UIScreen::wantsOkDoubleClick()/KEY_ENTER_DOUBLE.
  UIScreen* topScreen = _nav.current();
  user_btn.setMultiClickWindow(topScreen && topScreen->wantsOkDoubleClick()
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
      if (millis() < _alert_expiry) {  // render alert popup
        _display->setTextSize(1);
        int y = _display->height() / 3;
        int p = _display->height() / 32;
        _display->setColor(DisplayDriver::DARK);
        _display->fillRect(p, y, _display->width() - p*2, y);
        _display->setColor(DisplayDriver::LIGHT);  // draw box border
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
          _display->setColor(DisplayDriver::RED);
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
