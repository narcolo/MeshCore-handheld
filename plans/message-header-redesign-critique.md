# Critique: `message-header-redesign.md` (2026-07-18, round 5 re-read)

Re-checked against the current working tree — `UITask.cpp`,
`PolishSSD1306Display.h`, `PolishFont5x7.h`, `TextInputState.h`, and the
actual Adafruit GFX headers vendored under `.pio/libdeps/*/Adafruit GFX
Library/{gfxfont.h,Fonts/TomThumb.h}` (not just the plan's prose description
of them).

## Round-4 findings: all confirmed fixed

All four issues from the previous critique round are folded into the plan and
verified correct against source, not just re-read:

- **Step 8 flash-delta formula** (`message-header-redesign.md:239-254`) now
  nets out the removed variant-local `TomThumb` symbols and requires actual
  ELF symbol sizes (`nm --size-sort`), not source estimates.
- **Bitmap-table validator** (`:134-152`) now checks an independently-declared
  `expected[]` table, not prose in the same step.
- **`MEMORY.md`/`FontTestScreen` citation** is gone; Appendix A now describes
  the temporary atlas screen directly (`:296-308`).
- **Emoji/`0x7F` fallback check** is promoted to the must-pass checklist
  (`:280-287`), no longer "if possible."
- **Minor opportunity** (`AddHashtagChannelScreen` as a cheap Polish-entry
  path) was also added to Appendix A (`:322-331`), correctly caveated that it
  only covers one or two glyphs, not full coverage.

`message-header-redesign-progress.md` still accurately reflects the tree: the
two `_rtc` compile-blockers are still open at `UITask.cpp:1931-1938` (member
not declared) and `:2422` (call site missing the third arg) — nothing here
has silently drifted out of sync.

## This round's additional verification

Went a level deeper than prose this time, checking claims the plan makes
about third-party code:

- **`GFXglyph`/`GFXfont` field names and layout** (`gfxfont.h`) match exactly
  what Step 3 assumes: `GFXglyph{bitmapOffset, width, height, xAdvance,
  xOffset, yOffset}`, `GFXfont{bitmap, glyph, first, last, yAdvance}`.
- **`TomThumbBitmaps[]`'s "compressed" bitmap packing** (the comment in
  `TomThumb.h` about a Jan 2020 fix): traced actual offset deltas in
  `TomThumbGlyphs[]` (e.g. `0x20`→`0x21`: offset 0→1, `w×h=1×1`, `ceil(1/8)=1`;
  `0x23`→`0x24`: offset 3→5, `w×h=3×5`, `ceil(15/8)=2`) — the plan's validator
  formula (`ceil(width*height/8)` bytes per glyph, no row padding) matches the
  real data exactly. Not a hidden RLE/compression scheme that would break the
  validator's assumption.
- **Step 4's stale-comment line references** (`UITask.cpp:169-192`): read
  directly — still an accurate description of the `TomThumb`-naming comments
  that need updating to "the compact font."

No new defects found. Two rounds in a row (this one and round 4) turned up
nothing beyond what was already caught, which is a reasonable signal the plan
has converged.

## Round 6 (2026-07-18, re-read)

`message-header-redesign.md` is byte-for-byte unchanged since round 5 (same
md5sum, mtime predates this critique's previous write). The working tree is
also unchanged: the two `_rtc` compile-blockers `message-header-redesign-progress.md`
tracks are still exactly where they were — no `mesh::RTCClock* _rtc;` member
in `ContactMessagesScreen`'s private section (`UITask.cpp:1931-1938`) and the
construction site still reads `new ContactMessagesScreen(&_nav, this)`
(`UITask.cpp:2422`, missing the third arg).

Nothing to re-review that wasn't already reviewed in rounds 4-5. Re-running
the same critique against an unchanged document doesn't manufacture new
findings — see those rounds' verified detail above. Re-critique once the plan
or tree actually changes (e.g. once Step 1's `_rtc` fix lands).

## Verdict

Implementation-ready as written. No changes requested this round.
