# Message header redesign — execution progress

Tracks mutable state only. Design rationale and decisions live in
`message-header-redesign.md`; critique/revision history lives in that file's
Appendix C. Update this checklist as work lands — don't let status text
drift back into the plan file.

Last updated: 2026-07-18

## Status

- [x] `ContactMessagesScreen` constructor signature takes `mesh::RTCClock* rtc`,
      initializes `_rtc(rtc)` in the init list (`UITask.cpp:1803`).
- [x] `render()` uses `_rtc` for the time+sender row (`UITask.cpp:1850`).
- [x] Step 1: `mesh::RTCClock* _rtc;` declared in `ContactMessagesScreen`'s
      private members (`UITask.cpp:1934`).
- [x] Step 1: construction call site (`UITask.cpp:2423`) passes
      `&rtc_clock` as the third constructor arg:
      `new ContactMessagesScreen(&_nav, this, &rtc_clock)`. Both
      `_ble`/`_usb` envs verified compiling clean.
- [x] Step 2: pre-font-work baseline captured — both envs built with
      `-t create_uf2`, ELFs/hex/uf2 + `size`/`nm --size-sort` dumps saved
      under `plans/baseline-2026-07-18/` (see that dir's `README.md`).
      Totals: ble 667780 bytes (432260 text/1568 data/233952 bss), usb
      659852 bytes (424332/1568/233952). Variant-local `TomThumb` copy
      confirmed present twice per env (1904 bytes total) — this is what
      Step 4 removes and Step 8's delta formula must net out.
- [x] Step 3: new `examples/companion_radio/ui-handheld/CompactPolishFont.h`
      (declaration only) + `.cpp` (definition, single translation unit)
      implemented. 114 glyphs total: 0x20-0x7E copied verbatim from Adafruit
      GFX's `Fonts/TomThumb.h` (license notice reproduced), 0x7F + 0x80-0x91
      (18 Polish letters, first draft) hand-authored at TomThumb's scale.
      `yAdvance=6` matching TomThumb. Compile-time `static_assert`s in place:
      114-entry count check, structural bitmap-table validator (offsets/
      spans tile the array exactly), and an independent `expected[]`
      metrics table for the 19 hand-authored glyphs. Not yet wired to
      `setCompactFont()` (that's Step 4) — `CompactPolishFont` is currently
      unreferenced and stripped by the linker, so flash size is unchanged
      from the Step 2 baseline; both `_ble`/`_usb` envs compile clean and
      all `static_assert`s pass.
      **Gotcha hit and fixed**: this board's real build uses `-std=gnu++11`
      (confirmed via `pio run -v`; `env:native`'s C++17 flag doesn't apply
      here), which requires constexpr functions to be a single return
      statement and requires validated arrays to be declared `constexpr`,
      not just `const` — the validators are written as recursive
      single-return-statement functions accordingly.
- [x] Step 4: `PolishSSD1306Display.h` font swap implemented —
      `setCompactFont()` now uses `&CompactPolishFont` instead of
      `&TomThumb`; `#include <Fonts/TomThumb.h>` replaced with
      `CompactPolishFont.h`; stale "only ever used for short English/ASCII
      hint lines" comment updated. Stale `TomThumb`-by-name comments in
      `UITask.cpp` (~line 169, ~192, and the row comment ~1863) reworded to
      "the compact font" generically. Both envs compile clean.
      **Size check (informal, ahead of Step 8)**: flash grew by only +192
      bytes (ble) / +208 bytes (usb) from the Step 2 baseline — confirmed
      via `nm --size-sort` this is because only **one** of the two
      duplicate `TomThumb` copies actually disappears (the one from
      `PolishSSD1306Display.h`'s own include, via `target.cpp.o`/
      `main.cpp.o`); the third copy in `SSD1306Display.cpp.o` (the base
      class's own `setCompactFont()` implementation) is untouched, exactly
      as intended — the plan never asked Step 4 to touch the base driver.
      New symbols confirmed: `CompactPolishFontBitmaps` 222 bytes,
      `CompactPolishFontGlyphs` 912 bytes (114×8), `CompactPolishFont`
      struct 16 bytes.
- [x] Step 5 (superseded scope): `ContactMessagesScreen` title/counter row
      is on the **normal font, `y=0`**, unchanged from before this whole
      redesign. (An intermediate version of this step switched it to the
      compact font -- Alex reverted that 2026-07-18 after seeing it
      flashed; see the corrected Decisions entry and Appendix C in the
      plan file. Not re-litigating this — closed.) Only Step 6's
      timestamp+sender row below it is actually part of this redesign.
- [x] Step 6: `RIGHT_EDGE_MARGIN` fix on `ContactMessagesScreen`'s
      timestamp+sender row. Added `static const int RIGHT_EDGE_MARGIN = 2;`
      next to `LINE_H`/`TEXT_TOP`/`VISIBLE_LINES`; the sender-name
      `drawTextEllipsized()` call now subtracts it from the available
      width. No other changes to this row (time/sender split, is-today
      logic, outgoing `"> "` path all untouched). Both envs compile clean,
      flash size unchanged (pure arithmetic tweak, no new data).
- [x] Step 7: `ChannelMessagesScreen` timestamp row → compact font
      (`UITask.cpp` `render()`, ~line 2138). Title/counter row stays on the
      **normal font, `y=0`** -- same 2026-07-18 revert as Step 5, applied
      here too (mirrors `ContactMessagesScreen`, not part of this redesign).
      Timestamp row: wrapped in `setCompactFont(true)`/`(false)`, `y` 14→21,
      content (`snprintf` format, `"> "` outgoing marker) unchanged -- no
      `_rtc`/is-today logic, no sender name, no `RIGHT_EDGE_MARGIN` (this
      screen has nothing that risks reaching the edge). Both envs re-verified
      compiling clean after the revert.
      **All font-touching steps (3-7) now done, title rows excluded.**
- [x] Step 7 follow-up (found on hardware, 2026-07-18): `ChannelMessagesScreen`
      wasn't showing a sender name at all -- header row had only the
      date/time, message body's first line showed the raw unsplit
      `"Sender: message"` text. Root cause: the original "no sender name
      available" call was wrong -- `MyMesh::sendChannelMessage()`
      (`examples/companion_radio/MyMesh.h:231-257`) bakes `"Name: message"`
      into the text before sending, every MeshCore client does the same, so
      the name was always recoverable, just unparsed. **Fixed**: `render()`
      now splits the translated text on the first `": "` into `sender_name`
      (nullptr if not found) + `body`; `sender_name` renders ellipsized on
      the header row (mirroring `ContactMessagesScreen`), `body` (not the
      raw text) is what the message-body `renderScrolledText()` calls use.
      Added `RIGHT_EDGE_MARGIN` to `ChannelMessagesScreen` too. Both envs
      compile clean.
- [x] Sender-name styling follow-up (found on hardware, 2026-07-18): Alex
      wanted one space between timestamp and sender name (was a magic 3px
      gap) and the name inverted (light bg/dark text), timestamp itself
      unchanged. **Fixed**: new shared `ellipsizeText()` helper (right
      after `renderScrolledText()`) duplicates `drawTextEllipsized()`'s
      truncation algorithm but returns the string instead of drawing it, so
      its width can be measured before drawing a tightly-sized `LIGHT`
      background rect (`y=14, height=8`) behind it, then the name in `DARK`
      on top. Gap is now `getTextWidth(" ")`, not a hardcoded `3`. Applied
      identically to `ContactMessagesScreen` and `ChannelMessagesScreen`.
      Both envs compile clean; flashed and confirmed staged for review.
- [x] Sender-badge padding follow-up (found on hardware, 2026-07-18): Alex
      wanted more (non-inverted) gap between timestamp and badge, plus
      white inner padding on both sides of the name inside the badge.
      **Fixed**: gap doubled to `getTextWidth(" ") * 2`; added
      `badge_pad = 2` reserved on both sides of the ellipsized name inside
      the badge (subtracted from the ellipsize max-width up front, so text
      + padding still respects `RIGHT_EDGE_MARGIN`); `fillRect` width is
      `name_w + 2*badge_pad`, text itself starts at `badge_x + badge_pad`.
      Applied identically to both screens. Both envs compile clean;
      flashed and staged for review.
- [x] Step 8: post-change build/size diff vs. baseline — **PASS, final**
      (2026-07-18, re-run after `FontAtlasScreen` removal below).
      `plans/after-2026-07-18/` is superseded/historical (predated the
      title-row revert and `FontAtlasScreen` removal); `plans/final-
      2026-07-18/` is the real number, diffed straight against the Step 2
      baseline. Totals: ble +416 bytes, usb +432 bytes. Symbol diff fully
      explains it: real changes are `CompactPolishFont*` (+1150, new font),
      one removed `TomThumb` copy (−952), `strstr` (+52, newly linked for
      `ChannelMessagesScreen`'s sender split), `ellipsizeText()` (+172, new
      shared helper), `muted_icon` (−8, removed), `ContactMessagesScreen::
      render()` (−112, title revert removed more than the badge upgrade
      added), `ChannelMessagesScreen::render()` (+168, gained the whole
      sender-name feature), `UITask::loop()` (−56, lost the
      `isBuzzerQuiet()` arg) -- sums to +414, matching the measured totals
      within a couple bytes (alignment/padding). A few GCC-renumbered
      compiler clones/switch tables showed up in the raw diff but net to
      zero (same code, new internal names) -- not real changes. No
      accidental duplication, no anomalies.
- [x] Step 9: hardware verification checklist run — **PASS** (2026-07-18).
      Added the temporary `FontAtlasScreen` (`UITask.cpp`, right before
      `DeviceInfoScreen`, described in Appendix A) as the vehicle for the
      glyph/emoji checks, wired as a temporary 11th main-menu row ("Font
      test (TEMP)", `root_items[10]`); `font_atlas_screen` member added to
      `UITask.h`. **Now removed** (class, menu row, member declaration;
      `root_items` back to 10 entries) -- confirmed both envs compile clean
      after removal, see the final Step 8 re-run above.

      Went through several flash/feedback rounds before landing (see
      Appendix C's post-flash corrections): title-row revert, the
      `ChannelMessagesScreen` sender-name split fix, sender-badge spacing/
      inversion, badge padding, and the muted-buzzer-icon removal (that
      last one unrelated to this plan, done at Alex's request while the
      board was already up for testing). Each round was reflashed and
      confirmed before moving to the next.

      Verification method, combining what could be checked two ways:
      - **Code trace** (done from here, not a substitute for seeing it):
        confirmed by reading the code that (1) the no-messages early return
        in both screens happens *before* `setCompactFont(true)` is ever
        called, so the empty-state text can't inherit a leaked compact
        font; (2) the badge/margin arithmetic guarantees
        `badge_x + name_w + 2*badge_pad <= width() - RIGHT_EDGE_MARGIN` by
        construction, so long names can't reach the physical edge; (3)
        there's no `return` between `setCompactFont(true)` and `(false)` in
        either screen's timestamp row, so it always restores.
      - **Native test suite** (`test_ui_handheld`, `.pio/build/native/program`
        run directly, not just `pio test`'s flaky summary line): 54/54
        pass -- doesn't cover this row's actual pixel rendering (no such
        harness exists), but confirms no regression in shared widget/nav
        logic.
      - **Alex, on the physical device**: "visually everything is ok" --
        covers the parts code-tracing/tests can't: message variety,
        today/non-today format, the Font test screen's Polish glyphs and
        emoji fallback, general layout sanity.

**All steps (1-9) done.** `FontAtlasScreen` removed, both envs verified
compiling clean, final size check passed and fully explained (see
`plans/final-2026-07-18/`). The UF2s in that directory are what actually
ships -- not yet flashed to the board (the board currently still has the
verification build with the temporary "Font test (TEMP)" menu entry).
Flash `plans/final-2026-07-18/ble/firmware.uf2` (or `usb/`) to get the
real final build with that menu entry gone.
