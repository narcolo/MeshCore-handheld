#pragma once

// English strings for every Str value declared in Lang.h. Included only
// from Lang.h itself -- don't include this directly.

inline const char* T(Str s) {
  switch (s) {
    case Str::MENU_CONTACTS:    return "Contacts";
    case Str::MENU_CHANNELS:    return "Channels";
    case Str::MENU_ADVERTS:     return "Adverts";
    case Str::MENU_RADIO:       return "Radio";
    case Str::MENU_BLUETOOTH:   return "Bluetooth";
    case Str::MENU_TIME:        return "Time";
    case Str::MENU_SYSTEM:      return "System";
    case Str::MENU_RENAME_NODE: return "Rename node";
    case Str::MENU_TOOLS:       return "Tools";
    case Str::MENU_SHUTDOWN:    return "Shutdown";
    case Str::MAIN_MENU:        return "Main menu";

    case Str::CHANNELS_TITLE:   return "Channels";
    case Str::ADD_CHANNEL_ROW:  return "+ Add channel";
    case Str::ADD_CHANNEL_TITLE: return "Add channel";
    case Str::ENTER_A_NAME:     return "Enter a name";
    case Str::NAME_TOO_LONG:    return "Name too long";
    case Str::ALREADY_JOINED:   return "Already joined";
    case Str::CHANNELS_FULL:    return "Channels full";
    case Str::CHANNEL_ADDED:    return "Channel added";
    case Str::SAVE_FAILED:      return "Save failed";
    case Str::NO_MESSAGES_YET:  return "No messages yet";

    case Str::CONTACT_TITLE:    return "Contact";
    case Str::NO_CONTACTS_YET:  return "No contacts yet";
    case Str::FIELD_NAME:       return "Name";
    case Str::FIELD_TAG:        return "Tag";
    case Str::ACTION_SAVE:      return "Save";
    case Str::ACTION_CANCEL:    return "Cancel";

    case Str::TYPE_LABEL:       return "Type: %s";
    case Str::TYPE_CHAT:        return "chat";
    case Str::TYPE_REPEATER:    return "repeater";
    case Str::TYPE_ROOM:        return "room";
    case Str::TYPE_SENSOR:      return "sensor";
    case Str::TYPE_UNKNOWN:     return "unknown";
    case Str::PATH_FLOOD:       return "Path: flood";
    case Str::PATH_HOPS:        return "Path: %d hop(s)";
    case Str::LAST_ADVERT:      return "Last advert: %s ago";

    case Str::CONNECTED:        return "< Connected >";
    case Str::TOGGLE_PREFIX:    return "toggle: ";
    case Str::ADVERT_PREFIX:    return "advert: ";
    case Str::PRESS_ENTER:      return "press Enter";
    case Str::LONG_PRESS:       return "long press";
    case Str::LOW_BATTERY:      return "Low Battery.";
    case Str::SHUTTING_DOWN:    return "Shutting Down!";
    case Str::HIBERNATING:      return "hibernating...";
    case Str::HIBERNATE_PREFIX: return "hibernate:";

    case Str::GPS_ON:           return "gps on";
    case Str::GPS_OFF:          return "gps off";
    case Str::GPS_OFF_HW:       return "gps off(hw)";
    case Str::GPS_OFF_SW:       return "gps off(sw)";
    case Str::GPS_NO_ACCESS:    return "Can't access GPS";
    case Str::GPS_FIX:          return "fix";
    case Str::GPS_NO_FIX:       return "no fix";
    case Str::GPS_SAT:          return "sat";
    case Str::GPS_POS:          return "pos";
    case Str::GPS_ALT:          return "alt";
    case Str::GPS_ENABLED:      return "GPS: Enabled";
    case Str::GPS_DISABLED:     return "GPS: Disabled";

    case Str::BUZZER_ON:        return "Buzzer: ON";
    case Str::BUZZER_OFF:       return "Buzzer: OFF";
    case Str::ADVERT_SENT:      return "Advert sent!";
    case Str::ADVERT_FAILED:    return "Advert failed..";

    case Str::SENSOR_VOLTAGE:     return "voltage";
    case Str::SENSOR_CURRENT:     return "current";
    case Str::SENSOR_TEMPERATURE: return "temperature";
    case Str::SENSOR_HUMIDITY:    return "humidity";
    case Str::SENSOR_PRESSURE:    return "pressure";
    case Str::SENSOR_ALTITUDE:    return "altitude";
    case Str::SENSOR_POWER:       return "power";
    case Str::SENSOR_UNKNOWN:     return "unk";
    case Str::SENSOR_GPS:         return "gps";

    case Str::COMPOSE_TITLE:    return "New message";
    case Str::FIELD_MESSAGE:    return "Message";
    case Str::ACTION_SEND:      return "Send";
    case Str::ENTER_A_MESSAGE:  return "Enter a message";
    case Str::MESSAGE_SENT:     return "Message sent";
    case Str::SEND_FAILED:      return "Send failed";

    case Str::TEXT_FULL:        return "Text full";
    case Str::MODE_LOWER:       return "abc";
    case Str::MODE_UPPER:       return "ABC";
    case Str::MODE_DIGITS:      return "123";
    case Str::MODE_PUNCT:       return "?!";

    case Str::RADIO_QUICK_SETUP: return "Quick setup";
    case Str::RADIO_ADVANCED:    return "Advanced";
    case Str::RADIO_APPLY_PRESET: return "Apply preset?";
    case Str::RADIO_APPLY:       return "Apply";
    case Str::RADIO_APPLIED:     return "Applied";
  }
  return "?";
}

inline const char* monthAbbrev(int month) {
  static const char* names[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
  };
  return (month >= 1 && month <= 12) ? names[month - 1] : "???";
}
