#pragma once

#include "DisplayDriver.h"

#define KEY_LEFT           0xB4
#define KEY_UP             0xB5
#define KEY_DOWN           0xB6
#define KEY_RIGHT          0xB7
#define KEY_SELECT           10
#define KEY_ENTER            13
#define KEY_CANCEL           27   // Esc
#define KEY_HOME           0xF0
#define KEY_NEXT           0xF1
#define KEY_PREV           0xF2
#define KEY_CONTEXT_MENU   0xF3
// Distinct long-press codes for OK/Back -- a screen that cares about the
// short/long distinction (e.g. a hierarchical text editor) checks for
// these; one that doesn't can ignore them (handleInput() just returns
// false, same as any other unrecognized code). Long-press on the four
// directions intentionally still collapses to the same code as a short
// press (see UITask::handleLongPress()) -- nothing in this codebase needs
// that distinction today.
#define KEY_ENTER_LONG     0xF4
#define KEY_CANCEL_LONG    0xF5
// Double-click on OK. UITask only arms the button's multi-click detection
// (which delays every plain OK click by up to ~280ms while armed) for
// screens that opt in via wantsOkDoubleClick() below, so this key code is
// only ever produced while such a screen is on top of the nav stack --
// everywhere else in the UI, OK still resolves instantly.
#define KEY_ENTER_DOUBLE   0xF6

class UIScreen {
protected:
  UIScreen() { }
public:
  virtual int render(DisplayDriver& display) =0;   // return value is number of millis until next render
  virtual bool handleInput(char c) { return false; }
  virtual void poll() { }

  // True if this screen wants OK's double-click detection armed right now
  // (see KEY_ENTER_DOUBLE above). Checked by UITask every loop() -- a
  // screen whose double-click affordance is state-dependent (e.g. only at
  // the root of a hierarchical editor) can flip this per-call rather than
  // paying the click-delay cost for its entire lifetime.
  virtual bool wantsOkDoubleClick() const { return false; }
};

