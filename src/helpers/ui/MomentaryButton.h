#pragma once

#include <Arduino.h>

#define BUTTON_EVENT_NONE        0
#define BUTTON_EVENT_CLICK       1
#define BUTTON_EVENT_LONG_PRESS  2
#define BUTTON_EVENT_DOUBLE_CLICK 3
#define BUTTON_EVENT_TRIPLE_CLICK 4

class MomentaryButton {
  int8_t _pin;
  int8_t prev, cancel;
  bool _reverse, _pull;
  int _long_millis;
  int _threshold;  // analog mode
  unsigned long down_at;
  uint8_t _click_count;
  unsigned long _last_click_time;
  int _multi_click_window;
  bool _pending_click;

  bool isPressed(int level) const;

public:
  static const int DEFAULT_MULTI_CLICK_WINDOW_MS = 280;

  MomentaryButton(int8_t pin, int long_press_mills=0, bool reverse=false, bool pulldownup=false, bool multiclick=true);
  MomentaryButton(int8_t pin, int long_press_mills, int analog_threshold);
  void begin();
  int check(bool repeat_click=false);  // returns one of BUTTON_EVENT_*
  void cancelClick();  // suppress next BUTTON_EVENT_CLICK (if already in DOWN state)
  uint8_t getPin() { return _pin; }
  bool isPressed() const;

  // Runtime toggle for double/triple-click detection, on top of whatever
  // 'multiclick' the constructor was given. Lets a caller arm the window
  // only while some particular screen is showing (see UIScreen::
  // wantsOkDoubleClick()) instead of paying the click-delay cost for every
  // press for this button's whole lifetime. 0 disables detection (clicks
  // resolve immediately); DEFAULT_MULTI_CLICK_WINDOW_MS restores it.
  void setMultiClickWindow(int ms) { _multi_click_window = ms; }
};
