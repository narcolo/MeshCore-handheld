#pragma once

// Polish strings for every Str value declared in Lang.h. Included only
// from Lang.h itself -- don't include this directly.
//
// Polish letters render through PolishFont5x7's private 0x80-0x91 codepage
// (see that header), NOT UTF-8 -- every diacritic below is written as a
// single-byte \xNN escape, matching Widgets.h's charset() convention,
// since these strings are printed directly without going through
// DisplayDriver::translateUTF8ToBlocks() (that's only for mesh-sourced
// text -- contact/channel names, message bodies -- not static UI chrome).
//
// IMPORTANT: C++ \xNN escapes are greedy -- they consume every following
// hex-digit character (0-9, a-f, A-F), not just two digits. "\x84dzia"
// does NOT mean "0x84 then dzia"; the 'd' gets swallowed into the escape
// too, corrupting the value. Always isolate an escape in its own adjacent
// string literal, e.g. "Narz" "\x84" "dzia", never "Narz\x84dzia".
//
// Byte map (see PolishSSD1306Display.h's translateUTF8ToBlocks() table):
//   \x80 a-ogonek(a)   \x81 A-ogonek(A)   \x82 c-acute(c)    \x83 C-acute(C)
//   \x84 e-ogonek(e)   \x85 E-ogonek(E)   \x86 l-stroke(l)   \x87 L-stroke(L)
//   \x88 n-acute(n)    \x89 N-acute(N)    \x8A s-acute(s)    \x8B S-acute(S)
//   \x8C z-acute(z)    \x8D Z-acute(Z)    \x8E z-dot(z)      \x8F Z-dot(Z)
//   \x90 o-acute(o)    \x91 O-acute(O)
//
// Technical/radio abbreviations (FQ, SF, BW, CR, TX, Pin, IP, noise floor,
// "fix"/"sat" GPS jargon) are deliberately left as-is -- translating RF/GPS
// engineering shorthand adds little and risks confusing readers already
// used to the English abbreviations.
//
// Translations are a good-faith best effort, not reviewed by a native
// Polish speaker -- if wording matters, please correct entries here freely.

inline const char* T(Str s) {
  switch (s) {
    case Str::MENU_CONTACTS:    return "Kontakty";
    case Str::MENU_CHANNELS:    return "Kana" "\x86" "y";
    case Str::MENU_ADVERTS:     return "Adverty";
    case Str::MENU_RADIO:       return "Radio";
    case Str::MENU_BLUETOOTH:   return "Bluetooth";
    case Str::MENU_TIME:        return "Czas";
    case Str::MENU_SYSTEM:      return "System";
    case Str::MENU_RENAME_NODE: return "Zmie" "\x88" " nazw" "\x84";
    case Str::MENU_TOOLS:       return "Narz" "\x84" "dzia";
    case Str::MENU_SHUTDOWN:    return "Wy" "\x86" "\x80" "cz";
    case Str::MAIN_MENU:        return "Menu g" "\x86" "\x90" "wne";

    case Str::CHANNELS_TITLE:   return "Kana" "\x86" "y";
    case Str::ADD_CHANNEL_ROW:  return "+ Dodaj kana" "\x86";
    case Str::ADD_CHANNEL_TITLE: return "Dodaj kana" "\x86";
    case Str::ENTER_A_NAME:     return "Podaj nazw" "\x84";
    case Str::NAME_TOO_LONG:    return "Nazwa zbyt d" "\x86" "uga";
    case Str::ALREADY_JOINED:   return "Ju" "\x8E" " do" "\x86" "\x80" "czono";
    case Str::CHANNELS_FULL:    return "Brak wolnych kana" "\x86" "\x90" "w";
    case Str::CHANNEL_ADDED:    return "Dodano kana" "\x86";
    case Str::SAVE_FAILED:      return "B" "\x86" "\x80" "d zapisu";
    case Str::NO_MESSAGES_YET:  return "Brak wiadomo" "\x8A" "ci";

    case Str::CONTACT_TITLE:    return "Kontakt";
    case Str::NO_CONTACTS_YET:  return "Brak kontakt" "\x90" "w";
    case Str::FIELD_NAME:       return "Nazwa";
    case Str::FIELD_TAG:        return "Tag";
    case Str::ACTION_SAVE:      return "Zapisz";
    case Str::ACTION_CANCEL:    return "Anuluj";

    case Str::TYPE_LABEL:       return "Typ: %s";
    case Str::TYPE_CHAT:        return "czat";
    case Str::TYPE_REPEATER:    return "przeka" "\x8C" "nik";
    case Str::TYPE_ROOM:        return "pok" "\x90" "j";
    case Str::TYPE_SENSOR:      return "czujnik";
    case Str::TYPE_UNKNOWN:     return "nieznany";
    case Str::PATH_FLOOD:       return "Trasa: zalewowa";
    case Str::PATH_HOPS:        return "Trasa: %d skok(i)";
    case Str::LAST_ADVERT:      return "Advert: %s temu";

    case Str::CONNECTED:        return "< Po" "\x86" "\x80" "czono >";
    case Str::TOGGLE_PREFIX:    return "prze" "\x86" "\x80" "cz: ";
    case Str::ADVERT_PREFIX:    return "advert: ";
    case Str::PRESS_ENTER:      return "naci" "\x8A" "nij Enter";
    case Str::LONG_PRESS:       return "przytrzymaj";
    case Str::LOW_BATTERY:      return "S" "\x86" "aba bateria.";
    case Str::SHUTTING_DOWN:    return "Wy" "\x86" "\x80" "czanie!";
    case Str::HIBERNATING:      return "hibernacja...";
    case Str::HIBERNATE_PREFIX: return "hibernacja:";

    case Str::GPS_ON:           return "gps w" "\x86" ".";
    case Str::GPS_OFF:          return "gps wy" "\x86" ".";
    case Str::GPS_OFF_HW:       return "gps wy" "\x86" ".(hw)";
    case Str::GPS_OFF_SW:       return "gps wy" "\x86" ".(sw)";
    case Str::GPS_NO_ACCESS:    return "Brak dost" "\x84" "pu do GPS";
    case Str::GPS_FIX:          return "fix";
    case Str::GPS_NO_FIX:       return "brak fix";
    case Str::GPS_SAT:          return "sat";
    case Str::GPS_POS:          return "poz";
    case Str::GPS_ALT:          return "wys";
    case Str::GPS_ENABLED:      return "GPS: W" "\x86" "\x80" "czone";
    case Str::GPS_DISABLED:     return "GPS: Wy" "\x86" "\x80" "czone";

    case Str::BUZZER_ON:        return "Brz" "\x84" "czyk: W" "\x87";
    case Str::BUZZER_OFF:       return "Brz" "\x84" "czyk: WY" "\x87";
    case Str::ADVERT_SENT:      return "Advert wys" "\x86" "any!";
    case Str::ADVERT_FAILED:    return "B" "\x86" "\x80" "d advertu..";

    case Str::SENSOR_VOLTAGE:     return "napi" "\x84" "cie";
    case Str::SENSOR_CURRENT:     return "pr" "\x80" "d";
    case Str::SENSOR_TEMPERATURE: return "temperatura";
    case Str::SENSOR_HUMIDITY:    return "wilgotno" "\x8A" "\x82";
    case Str::SENSOR_PRESSURE:    return "ci" "\x8A" "nienie";
    case Str::SENSOR_ALTITUDE:    return "wysoko" "\x8A" "\x82";
    case Str::SENSOR_POWER:       return "moc";
    case Str::SENSOR_UNKNOWN:     return "unk";
    case Str::SENSOR_GPS:         return "gps";

    case Str::COMPOSE_TITLE:    return "Nowa wiadomo" "\x8A" "\x82";
    case Str::FIELD_MESSAGE:    return "Wiadomo" "\x8A" "\x82";
    case Str::ACTION_SEND:      return "Wy" "\x8A" "lij";
    case Str::ENTER_A_MESSAGE:  return "Podaj wiadomo" "\x8A" "\x82";
    case Str::MESSAGE_SENT:     return "Wiadomo" "\x8A" "\x82 wys" "\x86" "ana";
    case Str::SEND_FAILED:      return "B" "\x86" "\x80" "d wysy" "\x86" "ki";

    case Str::TEXT_FULL:        return "Tekst pe" "\x86" "ny";
    case Str::MODE_LOWER:       return "abc";
    case Str::MODE_UPPER:       return "ABC";
    case Str::MODE_DIGITS:      return "123";
    case Str::MODE_PUNCT:       return "?!";

    case Str::RADIO_QUICK_SETUP: return "Szybka konfiguracja";
    case Str::RADIO_ADVANCED:    return "Zaawansowane";
    case Str::RADIO_APPLY_PRESET: return "Zastosowa" "\x82" " profil?";
    case Str::RADIO_APPLY:       return "Zastosuj";
    case Str::RADIO_APPLIED:     return "Zastosowano";
  }
  return "?";
}

inline const char* monthAbbrev(int month) {
  static const char* names[] = {
    "Sty", "Lut", "Mar", "Kwi", "Maj", "Cze",
    "Lip", "Sie", "Wrz", "Pa" "\x8C", "Lis", "Gru"   // Pa+\x8C = "Paz" with the PolishFont5x7 'z with dot above' glyph
  };
  return (month >= 1 && month <= 12) ? names[month - 1] : "???";
}
