#pragma once

// Board-specific display driver: identical to SSD1306Display, except it
// activates PolishFont5x7 (see examples/companion_radio/ui-handheld/
// PolishFont5x7.h) instead of Adafruit_GFX's classic built-in font. That
// font is a drop-in geometric replacement (same 6px advance, top-left
// origin) covering standard ASCII plus all 18 Polish diacritic letters, so
// nothing else in the UI needs to change to benefit from it.
//
// begin() intentionally hides (not overrides) the base -- DISPLAY_CLASS is
// used as a concrete type throughout this codebase (extern DISPLAY_CLASS
// display;), never through a DisplayDriver*/& , so static dispatch here is
// sufficient; no virtual/override needed.

#include <helpers/ui/SSD1306Display.h>
#include "../../examples/companion_radio/ui-handheld/PolishFont5x7.h"
#include "../../examples/companion_radio/ui-handheld/CompactPolishFont.h"

class PolishSSD1306Display : public SSD1306Display {
public:
  PolishSSD1306Display(RefCountedDigitalPin* peripher_power = NULL)
    : SSD1306Display(peripher_power) { }

  bool begin() {
    bool ok = SSD1306Display::begin();
    display.setFont(&PolishFont5x7);
    return ok;
  }

  // Overrides the base's NULL (classic font) restore-point with
  // &PolishFont5x7, this board's actual normal font (set in begin() above).
  // The compact font is CompactPolishFont (TomThumb-sized, with the same
  // 18 Polish letters as PolishFont5x7 appended at 0x80-0x91) -- it renders
  // contact names and message text too now, not just short English/ASCII
  // hint lines (see plans/message-header-redesign.md).
  void setCompactFont(bool enable) override {
    display.setFont(enable ? &CompactPolishFont : &PolishFont5x7);
  }

  // Overrides the base class's generic UTF-8-to-block-character fallback:
  // decodes the 18 two-byte UTF-8 sequences for Polish diacritics into
  // PolishFont5x7's single-byte 0x80-0x91 codepoints (see that header) so
  // real Polish text (contact names, messages) renders as actual letters
  // instead of solid block placeholders. Anything else falls back to the
  // base behaviour (ASCII passthrough, block char for unsupported UTF-8).
  void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) override {
    struct Mapping { uint8_t b1, b2; char out; };
    static const Mapping table[] = {
      { 0xC4, 0x85, '\x80' }, // ą
      { 0xC4, 0x84, '\x81' }, // Ą
      { 0xC4, 0x87, '\x82' }, // ć
      { 0xC4, 0x86, '\x83' }, // Ć
      { 0xC4, 0x99, '\x84' }, // ę
      { 0xC4, 0x98, '\x85' }, // Ę
      { 0xC5, 0x82, '\x86' }, // ł
      { 0xC5, 0x81, '\x87' }, // Ł
      { 0xC5, 0x84, '\x88' }, // ń
      { 0xC5, 0x83, '\x89' }, // Ń
      { 0xC5, 0x9B, '\x8A' }, // ś
      { 0xC5, 0x9A, '\x8B' }, // Ś
      { 0xC5, 0xBA, '\x8C' }, // ź
      { 0xC5, 0xB9, '\x8D' }, // Ź
      { 0xC5, 0xBC, '\x8E' }, // ż
      { 0xC5, 0xBB, '\x8F' }, // Ż
      { 0xC3, 0xB3, '\x90' }, // ó
      { 0xC3, 0x93, '\x91' }, // Ó
    };

    size_t j = 0;
    for (size_t i = 0; src[i] != 0 && j < dest_size - 1; i++) {
      unsigned char c = (unsigned char)src[i];
      if (c == '\n') {
        // Real line feed -- see DisplayDriver::translateUTF8ToBlocks()'s
        // base-class comment: it's neither printable-ASCII nor a UTF-8
        // lead byte, so without this case it silently vanished here too,
        // flattening every multi-line message onto one line.
        dest[j++] = (char)c;
        continue;
      }
      if (c >= 32 && c <= 126) {
        dest[j++] = (char)c;  // ASCII printable
        continue;
      }
      if (c >= 0x80) {
        unsigned char c2 = (unsigned char)src[i + 1];
        const Mapping* found = nullptr;
        for (auto& m : table) {
          if (m.b1 == c && m.b2 == c2) { found = &m; break; }
        }
        if (found) {
          dest[j++] = found->out;
          i++;  // consume the second UTF-8 byte
        } else {
          // PolishFont5x7 has no 0xDB (CP437 block) glyph -- that fallback
          // only exists in the classic font. Use 0x7F instead (see that
          // header): the only in-range codepoint repurposed as a solid
          // block, so unmapped UTF-8 (emoji, other scripts) shows as a
          // visible placeholder instead of silently vanishing.
          dest[j++] = '\x7F';
          while (src[i + 1] && ((unsigned char)src[i + 1] & 0xC0) == 0x80)
            i++;  // skip remaining UTF-8 continuation bytes
        }
      }
    }
    dest[j] = 0;
  }

  // Inverse of translateUTF8ToBlocks(): PolishFont5x7's single-byte
  // 0x80-0x91 codepoints back to their two-byte UTF-8 sequences. Needed
  // because TextFieldWidget (Charset::FULL) stores typed Polish letters as
  // these codepage bytes directly -- composed message text must be
  // converted back to real UTF-8 before it goes out over the mesh or into
  // persisted message history, otherwise other MeshCore clients (e.g. the
  // Android companion app) receive raw single bytes that aren't valid
  // UTF-8 and render as mojibake / '?'.
  void translateBlocksToUTF8(char* dest, const char* src, size_t dest_size) override {
    struct Mapping { uint8_t b1, b2; char in; };
    static const Mapping table[] = {
      { 0xC4, 0x85, '\x80' }, // ą
      { 0xC4, 0x84, '\x81' }, // Ą
      { 0xC4, 0x87, '\x82' }, // ć
      { 0xC4, 0x86, '\x83' }, // Ć
      { 0xC4, 0x99, '\x84' }, // ę
      { 0xC4, 0x98, '\x85' }, // Ę
      { 0xC5, 0x82, '\x86' }, // ł
      { 0xC5, 0x81, '\x87' }, // Ł
      { 0xC5, 0x84, '\x88' }, // ń
      { 0xC5, 0x83, '\x89' }, // Ń
      { 0xC5, 0x9B, '\x8A' }, // ś
      { 0xC5, 0x9A, '\x8B' }, // Ś
      { 0xC5, 0xBA, '\x8C' }, // ź
      { 0xC5, 0xB9, '\x8D' }, // Ź
      { 0xC5, 0xBC, '\x8E' }, // ż
      { 0xC5, 0xBB, '\x8F' }, // Ż
      { 0xC3, 0xB3, '\x90' }, // ó
      { 0xC3, 0x93, '\x91' }, // Ó
    };

    size_t j = 0;
    for (size_t i = 0; src[i] != 0; i++) {
      unsigned char c = (unsigned char)src[i];
      const Mapping* found = nullptr;
      if (c >= 0x80 && c <= 0x91) {
        for (auto& m : table) {
          if (m.in == (char)c) { found = &m; break; }
        }
      }
      if (found) {
        if (j + 2 >= dest_size) break;
        dest[j++] = (char)found->b1;
        dest[j++] = (char)found->b2;
      } else if (c < 0x80) {
        if (j + 1 >= dest_size) break;
        dest[j++] = (char)c;
      } else {
        // 0x7F block placeholder or any other stray high byte: the original
        // UTF-8 it may have replaced (see translateUTF8ToBlocks()) is gone,
        // so emit '?' rather than an invalid/undefined byte.
        if (j + 1 >= dest_size) break;
        dest[j++] = '?';
      }
    }
    dest[j] = 0;
  }
};
