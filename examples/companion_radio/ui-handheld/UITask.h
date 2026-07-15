#pragma once

#include <MeshCore.h>
#include <helpers/ui/DisplayDriver.h>
#include <helpers/ui/UIScreen.h>
#include <helpers/SensorManager.h>
#include <helpers/BaseSerialInterface.h>
#include <Arduino.h>
#include <helpers/sensors/LPPDataHelpers.h>

#ifndef LED_STATE_ON
  #define LED_STATE_ON 1
#endif

#ifdef PIN_BUZZER
  #include <helpers/ui/buzzer.h>
#endif
#ifdef PIN_VIBRATION
  #include <helpers/ui/GenericVibration.h>
#endif

#include "../AbstractUITask.h"
#include "../NodePrefs.h"
#include "Nav.h"

struct ContactInfo;

class UITask : public AbstractUITask {
  DisplayDriver* _display;
  SensorManager* _sensors;
#ifdef PIN_BUZZER
  genericBuzzer buzzer;
#endif
#ifdef PIN_VIBRATION
  GenericVibration vibration;
#endif
  unsigned long _next_refresh, _auto_off;
  NodePrefs* _node_prefs;
  char _alert[80];
  unsigned long _alert_expiry;
  int _msgcount;
  unsigned long ui_started_at, next_batt_chck;
  int next_backlight_btn_check = 0;
#ifdef PIN_STATUS_LED
  int led_state = 0;
  int next_led_change = 0;
  int last_led_increment = 0;
#endif

#ifdef PIN_USER_BTN_ANA
  unsigned long _analogue_pin_read_millis = millis();
#endif

  UIScreen* splash;
  UIScreen* home;
  UIScreen* msg_preview;
  UIScreen* menu;
  UIScreen* dummy;
  UIScreen* contact_list;
  UIScreen* contact_detail;
  UIScreen* contact_messages;
  UIScreen* channel_list;
  UIScreen* channel_messages;
  // Single shared hierarchical joystick text editor (HierarchicalTextEditorScreen)
  // -- reused for renaming this node, adding a hashtag channel, and composing
  // a channel/contact message, each configured via a distinct goto*() below
  // rather than one separate near-duplicate screen class per use.
  UIScreen* text_editor;
  UIScreen* font_test;   // TEMPORARY debug screen -- remove once PolishFont5x7 is confirmed correct
  UIScreen* curr;

  NavStack _nav;   // real push/pop navigation for the Contacts submenu tree (see Nav.h)

  void userLedHandler();

  // Button action handlers
  char checkDisplayOn(char c);
  char handleLongPress(char c);
  char handleDoubleClick(char c);
  char handleTripleClick(char c);

  void setCurrScreen(UIScreen* c);

  // NavStack::ApplyFn trampoline -- static so it can be passed as a plain
  // function pointer, but still a member so it can reach private setCurrScreen().
  static void applyScreen(void* ctx, UIScreen* screen);

public:

  UITask(mesh::MainBoard* board, BaseSerialInterface* serial) : AbstractUITask(board, serial), _display(NULL), _sensors(NULL) {
    next_batt_chck = _next_refresh = 0;
    ui_started_at = 0;
    curr = NULL;
  }
  void begin(DisplayDriver* display, SensorManager* sensors, NodePrefs* node_prefs);

  void gotoHomeScreen() { setCurrScreen(menu); }   // the vertical main menu IS the home screen
  void gotoMenuScreen();
  void gotoHomePage(uint8_t page);
  void gotoDummyScreen(const char* title);
  void gotoRenameNode();
  void gotoAddHashtagChannel();
  void gotoComposeChannelMessage(uint8_t channel_idx);
  void gotoComposeContactMessage(const ContactInfo& recipient);
  void gotoContactMessages(const ContactInfo& contact);
  void gotoFontTest();   // TEMPORARY -- remove once PolishFont5x7 is confirmed correct
  void showAlert(const char* text, int duration_millis);
  int  getMsgCount() const { return _msgcount; }
  bool hasDisplay() const { return _display != NULL; }
  bool isButtonPressed() const;

  bool isBuzzerQuiet() { 
#ifdef PIN_BUZZER
    return buzzer.isQuiet();
#else
    return true;
#endif
  }

  void toggleBuzzer();
  // TODO: GPS not planned for this board — strip getGPSState()/toggleGPS() and the
  // SENSORS-page GPS toggle once the sensors page is revisited.
  bool getGPSState();
  void toggleGPS();


  // from AbstractUITask
  void msgRead(int msgcount) override;
  void newMsg(uint8_t path_len, const char* from_name, const char* text, int msgcount) override;
  void notify(UIEventType t = UIEventType::none) override;
  void loop() override;

  void shutdown(bool restart = false);
};
