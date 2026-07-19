#pragma once

// Localization seam for every user-visible string in UITask.cpp. Str is
// the shared enum every language must implement; T(Str) and monthAbbrev()
// are defined per-language in Lang_EN.h/Lang_PL.h. Select a language by
// defining LANG_PL in the variant's platformio.ini (defaults to English
// otherwise). Add a new language by adding a Lang_XX.h implementing the
// same T(Str)/monthAbbrev() signatures and a branch below -- the enum
// itself only needs to change once, here, for every language at once.

enum class Str {
  MENU_CONTACTS, MENU_CHANNELS, MENU_ADVERTS, MENU_RADIO, MENU_BLUETOOTH,
  MENU_TIME, MENU_SYSTEM, MENU_RENAME_NODE, MENU_TOOLS, MENU_SHUTDOWN,
  MAIN_MENU,

  CHANNELS_TITLE, ADD_CHANNEL_ROW, ADD_CHANNEL_TITLE, ENTER_A_NAME, NAME_TOO_LONG,
  ALREADY_JOINED, CHANNELS_FULL, CHANNEL_ADDED, SAVE_FAILED, NO_MESSAGES_YET,

  CONTACT_TITLE, NO_CONTACTS_YET, FIELD_NAME, FIELD_TAG,
  ACTION_SAVE, ACTION_CANCEL,

  TYPE_LABEL, TYPE_CHAT, TYPE_REPEATER, TYPE_ROOM, TYPE_SENSOR, TYPE_UNKNOWN,
  PATH_FLOOD, PATH_HOPS, LAST_ADVERT,

  CONNECTED, TOGGLE_PREFIX, ADVERT_PREFIX, PRESS_ENTER, LONG_PRESS,
  LOW_BATTERY, SHUTTING_DOWN, HIBERNATING, HIBERNATE_PREFIX,

  GPS_ON, GPS_OFF, GPS_OFF_HW, GPS_OFF_SW, GPS_NO_ACCESS,
  GPS_FIX, GPS_NO_FIX, GPS_SAT, GPS_POS, GPS_ALT,
  GPS_ENABLED, GPS_DISABLED,

  BUZZER_ON, BUZZER_OFF, ADVERT_SENT, ADVERT_FAILED,

  SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_TEMPERATURE, SENSOR_HUMIDITY,
  SENSOR_PRESSURE, SENSOR_ALTITUDE, SENSOR_POWER, SENSOR_UNKNOWN, SENSOR_GPS,

  COMPOSE_TITLE, FIELD_MESSAGE, ACTION_SEND, ENTER_A_MESSAGE,
  MESSAGE_SENT, SEND_FAILED,

  TEXT_FULL, MODE_LOWER, MODE_UPPER, MODE_DIGITS, MODE_PUNCT,

  RADIO_QUICK_SETUP, RADIO_ADVANCED, RADIO_APPLY_PRESET, RADIO_APPLY, RADIO_APPLIED,
};

// T(Str)/monthAbbrev() are defined (inline) in exactly one of these two
// files -- callers just #include "Lang.h" and call them without caring
// which language file actually backs them.
#ifdef LANG_PL
  #include "Lang_PL.h"
#else
  #include "Lang_EN.h"
#endif
