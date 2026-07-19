# Message header redesign: time + sender, compact font, ellipsized

## Context

`ContactMessagesScreen` (`examples/companion_radio/ui-handheld/UITask.cpp`)
currently draws a message's timestamp on its own line (y=14, normal font)
and never shows a per-message sender name — the contact's name only appears
once, in the screen's title bar. Alex wants the timestamp line redesigned to
also carry the sender, in a smaller font, with the sender name ellipsized if
it doesn't fit the row.

Investigation (via Explore agent) surfaced a real protocol constraint: on
`ChannelMessagesScreen`, `MsgLogRecord.origin` is always the *channel* name —
there's no per-sender-identity field anywhere in the group-message wire
format (`BaseChatMesh::onGroupDataRecv()` decodes only
`[timestamp][txt_type][text]`).

**Correction (2026-07-18, found on hardware, not by re-reading the wire
format):** that investigation was read as "no sender name is recoverable at
all" and the plan was built on that basis (see the now-superseded Decisions
entry below) — but a sender name *is* recoverable, just via a text
convention rather than a dedicated field. `MyMesh::sendChannelMessage()`
(`examples/companion_radio/MyMesh.h:231-257`) bakes the sender's own
`node_name` into the message text itself as `"Name: message"` before it
ever goes out (its own comment confirms this exactly reconstructs what
`BaseChatMesh`'s `sendGroupMessage()` already does internally to the
over-the-air packet) — every MeshCore client does this when composing to a
channel, since a channel broadcast has no other field to carry identity in.
So `msg.text` for a channel message is always `"Name: message"`, and Alex
confirmed (after seeing the un-split form rendered on real hardware — date
alone on the header row, `"Sender: message"` swallowed into the message
body) that the name must be split back out: `"Name"` moves up to the header
row next to the timestamp, and only the actual message remains in the body.
See the corrected Decisions entry and Step 7 below.

Execution progress is tracked separately in
`plans/message-header-redesign-progress.md` — update that file as steps
land, not this one.

## Decisions (settled — do not reopen)

- **Sender label = current contact name (`_title`), not persisted `origin`.**
  `_title` is refreshed in `setContact()` and already UTF-8-translated.
  Renaming a contact relabels all of their past messages in this view —
  accepted tradeoff, chosen for simplicity and because `_title` needs no
  extra re-translation work. If this looks wrong on hardware, the
  alternative is documented in Appendix B.
- **`ChannelMessagesScreen` shows a sender name too (corrected 2026-07-18)
  — superseding the original "no sender name, nothing real to show"
  decision**, which was based on an incomplete reading of the investigation
  above (see the corrected Context). The name is recovered by splitting
  `msg.text` on the first `": "` — the part before is the sender name
  (moved to the header row, ellipsized, same primitive as
  `ContactMessagesScreen`), the part after is the actual message body (what
  the message-body lines render — never the raw unsplit text, which would
  otherwise repeat the name inside the body too). No `": "` found (malformed/
  unexpected data) falls back to no sender name, whole text as body. No
  is-today/HH:MM shortening still applies — this screen doesn't take a
  `mesh::RTCClock*` and doesn't need one, only the font/split logic above.
- **Outgoing messages** keep today's `"> "` marker, no name.
- **Incoming messages** show `HH:MM <contact name, ellipsized>`; if the
  message's calendar date matches today (via the injected `mesh::RTCClock`),
  show `HH:MM` only, else `"HH:MM D Mon"` — the sender name gets whatever
  width remains after that.
- **Sender name styling (corrected 2026-07-18, second and third hardware
  rounds):** separated from the timestamp by **two spaces' worth of plain,
  non-inverted gap** (`getTextWidth(" ") * 2` in the compact font, not an
  arbitrary pixel constant — round 2 used one space, round 3 added a
  second after Alex asked for more room), and drawn as an **inverted
  badge** — light-color fill behind it, dark text on top, same "cuts out
  of the bar" technique used elsewhere in this UI (e.g. the text editor's
  hint bar) — so it reads as a distinct sender tag rather than a
  continuation of the timestamp. The badge also has **2px of inner white
  padding on both the left and right of the text** (round 3) — the light
  fill extends past the text on both sides rather than wrapping it
  tightly, so the name doesn't look jammed against its own background
  edge. **Only the sender name/badge is inverted** — the timestamp and the
  gap before the badge stay plain (GREEN on background). Applies
  identically on both `ContactMessagesScreen` and `ChannelMessagesScreen`.
  The badge's background rectangle is sized to the *actual ellipsized text
  width plus the padding* (measured via a new shared `ellipsizeText()`
  helper, not `DisplayDriver::drawTextEllipsized()` directly, since that
  method doesn't expose what it printed) — not the full available column
  width, so short names get a tight badge and long ones get a wide one,
  never an oversized blank box.
- **Compact font must render Polish text.** The font itself doesn't decode
  UTF-8 — `PolishSSD1306Display::translateUTF8ToBlocks()` decodes UTF-8 into
  the private single-byte codepage first; the font only maps codepage bytes
  to glyphs. Scope: mirror `PolishFont5x7`'s architecture exactly at the
  smaller pixel size — same 18-glyph closed codepage (`0x80`-`0x91`), same
  transcode step (unchanged), same `0x7F` solid-block placeholder for
  anything else unrenderable. Not an attempt at full Unicode coverage.
- **Title row keeps the normal font, unchanged (corrected 2026-07-18,
  post-hardware-flash).** Earlier drafts of this plan (Steps 5/7) also
  switched the title/contact-name row's font to compact, reasoning it
  shares its vertical band with the battery icon and the accepted tradeoff
  above (staying unbounded, no `BATTERY_GUTTER_WIDTH`/ellipsis) only
  covered content, not font size. **Alex corrected this directly after
  seeing it flashed on hardware**: the title row (the screen's first line —
  contact/channel name) is not part of this redesign at all and must stay
  exactly as it always was, normal font, `y=0`. Only the message's own
  first line — the timestamp+sender row below the `y=11` divider — gets
  the compact font. This is now the settled scope; do not reopen it. See
  Appendix C for the reverted Steps 5/7 history.
- The row that gets the `RIGHT_EDGE_MARGIN` right-edge fix is the
  timestamp+sender row below the `y=11` divider (step 6), which is
  unrelated to the battery icon and to the title row above.

## Execution Plan

Strict linear order. Each step lists its done criteria; don't start a step
until the previous one's done criteria are met.

**Files touched:** `examples/companion_radio/ui-handheld/PolishFont5x7.h`
(reference only, not modified) · new
`examples/companion_radio/ui-handheld/CompactPolishFont.h` + `.cpp` ·
`variants/wio-tracker-l1-promicro/PolishSSD1306Display.h` ·
`examples/companion_radio/ui-handheld/UITask.cpp` (`ContactMessagesScreen`
~line 1801 + construction site ~line 2422; `ChannelMessagesScreen` ~line
2046, construction site unchanged).

### Step 1 — Fix `ContactMessagesScreen`'s RTC wiring

- Add `mesh::RTCClock* _rtc;` to the private members (constructor already
  initializes it via `_rtc(rtc)`).
- Fix construction call site (`UITask.cpp:2422`):
  `new ContactMessagesScreen(&_nav, this, &rtc_clock)`.
- **Done when:** both `_ble`/`_usb` envs compile clean.

### Step 2 — Capture the pre-font-work baseline

- With step 1's fix in and before touching the font: build both
  `WioTrackerL1Promicro_companion_radio_ble` and `_usb` with `-t
  create_uf2`; record flash/RAM totals for each; retain the two ELFs (or
  their `size`/symbol-map output).
- This is the only point where an honest "before" binary exists — the tree
  can't produce one once font files are added, and a stray pre-session
  `.pio` artifact isn't a trustworthy substitute.
- **Done when:** baseline numbers + ELFs recorded in the progress note.

### Step 3 — New compact Polish-capable font

Replaces stock `TomThumb` for this board only (shared base `SSD1306Display`
keeps stock `TomThumb`; scoped to the `PolishSSD1306Display` subclass, same
pattern `PolishFont5x7` established).

- **Definition split, not header-only.**
  `examples/companion_radio/ui-handheld/CompactPolishFont.h` (new) contains
  only `extern const GFXfont CompactPolishFont;`. The bitmap array, glyph
  table, and `GFXfont` struct are defined exactly once in a new `.cpp`
  sibling. (`PolishFont5x7`/stock `TomThumb` both currently emit their data
  from two translation units each — confirmed via the `#include` graph;
  don't repeat that.) No build-system change needed — the existing
  `ui-handheld/*.cpp` PlatformIO source filter already includes new `.cpp`
  files here in both Wio builds.
- Copy `TomThumbBitmaps[]`/`TomThumbGlyphs[]` verbatim for codepoints
  `0x20`-`0x7E` from Adafruit GFX's `Fonts/TomThumb.h` (`TomThumb` is
  variable-width, per-glyph metrics, baseline-anchored — unlike
  `PolishFont5x7`'s fixed 5x8 cells).
- **License requirement.** `TomThumb.h` carries a 3-clause BSD notice (Brian
  J. Swetland / Vassilii Khachaturov, 1999). Reproduce it verbatim at the
  top of the new header, and note in-file which glyphs are copied-as-is
  (`0x20`-`0x7E`) vs. locally authored (`0x7F`, `0x80`-`0x91`).
- **Exact glyph metric contract** (define `width`/`height`/`xAdvance`/
  `xOffset`/`yOffset` explicitly for every one of these 19 glyphs — none
  implicit/eyeballed):
  - `0x7F`: solid-block placeholder (same codepoint `PolishFont5x7`
    repurposes for this).
  - `0x80`-`0x91`: the same 18 Polish letters as `PolishFont5x7`,
    hand-authored at this font's smaller scale. Six-pixel-tall glyphs are
    allowed where an accent/descender needs the row — re-check that gives
    clear room at `y≈7` (title row) and `y≈21` (timestamp row) against the
    y=11 rule.
  - **First-draft flag**: diacritics are harder to render distinctly at
    this size than at `PolishFont5x7`'s 5x7; some letters may be hard to
    distinguish from their unaccented base until reviewed on hardware.
  - `GFXfont` struct: `first=0x20, last=0x91`, **`yAdvance=6`** (matching
    `TomThumb`'s own value — required for the "drop-in, same geometry"
    property and for `translateUTF8ToBlocks()`/`translateBlocksToUTF8()` to
    need zero changes).
- **Compile-time size check**: `static_assert` in `CompactPolishFont.cpp`
  that the glyph table has exactly `0x91 - 0x20 + 1 = 114` entries. Enforced
  by both hardware builds (`_ble`/`_usb`), **not** `pio test -e native`
  (that env compiles only `src/Utils.cpp` against googletest, no Adafruit
  GFX dependency, can't see this header — confirmed against
  `platformio.ini:158-171`). Don't try to make this native-reachable.
- **Automated bitmap-table validator, checked against an independent
  source of truth.** The validator must not check the built table against
  prose written alongside the same initializers it's meant to catch a typo
  in — a hand-transcription error made once is equally likely to be copied
  into both places. Instead: author one small, separately-declared
  expected-metrics table (e.g. a `constexpr Expected expected[] = { {0x7F,
  w,h,xa,xo,yo}, {0x80, ...}, ... }` block, physically apart from the real
  glyph array — a plain data table, not a copy-pasted duplicate of the
  `GFXglyph` initializers) and assert the built font's data against *that*,
  not against this document's prose. For every glyph `0x20`-`0x91`, verify:
  - codepoints appear in strictly increasing order with no gaps;
  - each glyph's bitmap offset is monotonically non-decreasing from the
    previous one, and its byte span equals `ceil(width * height / 8)`;
  - the final glyph's offset plus its span equals the total bitmap array
    length exactly;
  - the metric tuple for `0x7F` and all 18 Polish codepoints matches the
    independent `expected[]` table above, not the bullet list in this
    document (that list is what `expected[]` is transcribed from once,
    at authoring time — the validator never re-reads it).
- **Done when:** both static checks pass and both hardware envs compile
  clean with the new font linked in (not yet wired to `setCompactFont` —
  that's step 4).

### Step 4 — Wire the font swap

- `PolishSSD1306Display.h`: change `setCompactFont()` from
  `display.setFont(enable ? &TomThumb : &PolishFont5x7)` to
  `display.setFont(enable ? &CompactPolishFont : &PolishFont5x7)`; swap the
  `#include <Fonts/TomThumb.h>` for the new header.
- Update the stale comment claiming the compact font is "only ever used for
  short English/ASCII hint lines, never for contact names or message text"
  (no longer true).
- Update stale `TomThumb`-specific comments in `UITask.cpp` (around lines
  169-192, and the row comment at line 1862) to say "the compact font"
  generically.
- No changes needed to `translateUTF8ToBlocks()`/`translateBlocksToUTF8()`,
  or any existing `setCompactFont(true)` call site (hint bars in
  `TimeScreen`/`RadioScreen`/`ToolsScreen`/the editor) — they keep the same
  y-anchors since the new font matches `TomThumb`'s geometry exactly.
- **Done when:** both hardware envs compile clean with the swap in place.

### Step 5 — `ContactMessagesScreen` title row: reverted, stays normal font

**Superseded 2026-07-18** (post-hardware-flash correction, see the Decisions
entry above and Appendix C). This step originally switched the title row
to the compact font as two scopes (title, then counter) around the
no-messages early return. Alex reverted that after seeing it flashed: the
title row is **not** part of this redesign — it's back to exactly its
original form, normal font, `y=0`, no `setCompactFont()` calls at all.

- Title: `setColor(YELLOW)`, `setCursor(0, 0)`, `print(_title)` — plain,
  no font change.
- Message lookup and no-messages early return unaffected.
- Counter: `setColor(GREEN)`, `setCursor(width - BATTERY_GUTTER_WIDTH -
  getTextWidth(tmp), 0)`, `print(tmp)` — plain, no font change.
- **Done when:** builds clean. (Confirmed reverted 2026-07-18 — both envs
  compile clean.)

### Step 6 — Timestamp+sender row: `RIGHT_EDGE_MARGIN` fix

The row itself (y≈21, RTC-driven is-today logic, outgoing `"> "` +
timebuf, incoming `timebuf` + ellipsized `_title`) is already applied and
correct except for one gap: the ellipsis max-width runs the sender name
flush to the physical right edge with zero margin.

- Add `static const int RIGHT_EDGE_MARGIN = 2;` next to `LINE_H`/
  `TEXT_TOP`/`VISIBLE_LINES` (mirrors the existing `display.width() - 10`
  margin already used a few lines below for the message body's
  scroll-indicator gutter).
- Change the ellipsis call to `display.drawTextEllipsized(time_w + gap,
  row_y, display.width() - time_w - gap - RIGHT_EDGE_MARGIN, _title)`.
- **Done when:** builds clean; this is the only change this row needs.

### Step 7 — `ChannelMessagesScreen`: timestamp+sender row, title reverted

**Title-row portion superseded 2026-07-18** — same correction as Step 5:
title/counter row is plain, normal font, `y=0`, no `setCompactFont()`
calls, matching Step 5's reverted `ContactMessagesScreen` title row exactly.

**Timestamp row gained a sender name, corrected 2026-07-18** (see the
corrected Context/Decisions above — the original "no sender name" call was
based on an incomplete reading, not a real protocol limit):

- Move the `msg.text` copy+`translateUTF8ToBlocks()` block (previously
  after the timestamp row) to *before* it — the timestamp row now needs
  the sender name split out of that text first.
- Split the translated text on the first `": "`: the part before is
  `sender_name` (`nullptr` if no `": "` found), the part after is `body`
  (falls back to the whole text if no split point found).
- Timestamp row: wrap in `setCompactFont(true)`/`(false)`, move `y` from
  `14` to `y≈21`. Keep the existing `snprintf(timebuf, ...,
  "%s%02d:%02d %d %s", ...)` content and `"> "` marker exactly as-is — no
  `_rtc`/is-today logic (this screen doesn't take a `mesh::RTCClock*` and
  doesn't need one). If `sender_name` is non-null, draw it ellipsized right
  after `timebuf` — same `drawTextEllipsized(time_w + gap, row_y, width -
  time_w - gap - RIGHT_EDGE_MARGIN, sender_name)` call `ContactMessagesScreen`
  uses for its sender name.
- **`RIGHT_EDGE_MARGIN` needed here after all** — added a matching
  `static const int RIGHT_EDGE_MARGIN = 2;` to this class too (the earlier
  "not needed, no sender name" reasoning no longer holds).
- Message body: both `renderScrolledText()` calls (dry-run count + real
  render) use `body`, not the raw translated text — otherwise the sender
  name would render a second time, inside the message body.
- **Done when:** both envs compile clean; sender name shows on the header
  row instead of swallowed into the message body. (Confirmed 2026-07-18.)

### Step 8 — Post-change build & size check

- `cd ~/MeshCore && pio run -e WioTrackerL1Promicro_companion_radio_ble -t
  create_uf2` and the `_usb` equivalent. Compare against the step-2
  baseline.
- **This is a net change, not a pure addition** — step 4 removes the
  variant-local `TomThumb` link (`PolishSSD1306Display.h`'s
  `#include <Fonts/TomThumb.h> `+ `setCompactFont()`'s `&TomThumb`
  reference), so the step-2 baseline already contains one copy of
  `TomThumb`'s bitmap/glyph/`GFXfont` data that the step-8 build no longer
  has. A pure-addition formula predicts a bigger delta than what actually
  happens and misdirects the root-cause step below if the real number comes
  in lower.
- **Acceptance threshold**: expected delta = (size of the new
  `CompactPolishFont` symbols) − (size of the removed variant-local
  `TomThumb` symbols: bitmap + glyph table + `GFXfont` object) + a small
  constant for the changed call sites. Compute both sides from **actual
  symbol sizes in the step-2 and step-8 ELFs** (`nm --size-sort` on each,
  diffed by symbol name), not from source array sizes/`sizeof()` estimates
  — the source-level estimate is only a sanity check, not the acceptance
  number. Allow ±50-100 bytes tolerance for compiler/linker padding.
- **Done when:** delta is within tolerance, or — if not — root-caused via
  `nm --size-sort` on the ELF before proceeding (most likely cause: an
  accidental second copy of the new font data, exactly what step 3's
  single-translation-unit rule exists to prevent).

### Step 9 — Hardware verification

See the must-pass checklist below. Flash via RST↔GND bootloader entry.

## Verification (must-pass)

- [ ] **No-messages state**, both screens: compact font does not leak into
      the empty-state text or the next-rendered screen (catches an
      early-return that skipped its restore).
- [ ] **Sender ellipsis + margin** (`ContactMessagesScreen` only): short,
      exact-fit, and maximum-length sender names never touch the physical
      right edge, for both a today (`HH:MM`) and non-today (`HH:MM D Mon`)
      timestamp.
- [ ] **Message variety**: an outgoing message, an incoming message from a
      short-named contact, and an incoming message from a long-named
      contact requiring ellipsis.
- [ ] **Today vs. non-today timestamp** format, using real test data or a
      temporary RTC adjustment via `TimeScreen`.
- [ ] **Font restore across navigation**: leaving each tested screen/branch
      renders the next screen in the normal font, not the compact one.
- [ ] **Unmapped/emoji fallback**: using the temporary atlas screen
      (Appendix A), print an unmapped/emoji string through the compact font
      and confirm the `0x7F` solid-block placeholder shows, not a vanished
      character. `0x7F` is a load-bearing feature of Step 3 (the whole
      reason the codepage has a placeholder glyph), and the atlas screen
      already exists for the glyph-correctness check below, so this costs
      nothing extra once that screen is built — not conditional on "if
      possible."
- [ ] **Build/size check** (step 8) passed or root-caused.

Optional/diagnostic checks (glyph atlas eyeball, Polish end-to-end via a
second node, hint-bar regression) are in Appendix A — useful but not
blocking for a go/no-go call.

## Appendix

### A. Diagnostic / optional verification

- **Glyph correctness in isolation, and the vehicle for the fallback check
  above**: a temporary screen, pushed onto `NavStack` from a spare menu
  entry for the duration of this verification pass, that prints the raw
  one-byte codepoints `0x20`-`0x91` directly with the compact font active
  (bypassing `translateUTF8ToBlocks()` entirely, so this isolates
  glyph-table correctness from the transcoder), split across two-plus
  lines since the 18 Polish letters plus ASCII don't fit one line, followed
  by a line containing an unmapped/emoji UTF-8 string run through the
  normal transcode path to exercise the must-pass fallback check above.
  Remove this screen before the final build — it's a temporary
  verification aid, not part of the shipped UI.
- **UTF-8 transcoding correctness**: separately confirm
  `translateUTF8ToBlocks()`/`translateBlocksToUTF8()` still produce the
  right codepoints for a real Polish UTF-8 string — doesn't need the
  compact font, just confirms the transcoder is unaffected (it should be;
  it never changes in this plan).
- **Real contact/channel path, end to end**: on-device typing can't produce
  a *contact* name with Polish letters to test with — `RenameNodeScreen`
  only renames this device's own name (`UITask.cpp:2575`), not a contact's,
  and 18 Polish letters (36 UTF-8 bytes) don't fit the 32-byte
  `ContactInfo::name`/`ChannelDetails::name` buffers anyway. Use a second
  physical node (rename *its* own name via *its* `RenameNodeScreen`, let it
  advert, confirm this device's contact list picks up the Polish name) or
  an injected/mocked `ContactInfo` fixture if a second node isn't
  available.
  - **Cheap supplementary check, no second node needed**:
    `AddHashtagChannelScreen` now goes through `HierarchicalTextEditorScreen`
    with the default `KB_LANG_POLISH` map (`TextInputState.h:48`) — it is
    not the old ASCII-only path. Creating a hashtag channel with one or two
    Polish letters in its name is a real, on-device way to partially
    exercise `ChannelMessagesScreen`'s title-row rendering (a full 18-letter
    string still won't fit the 32-byte name buffer, so this only covers a
    couple of glyphs, not the full set — the second-node/fixture path above
    is still needed for full coverage).
- **Hint bar regression**: confirm existing bottom hint bars (Time/Radio/
  Tools/editor) still render correctly — plain ASCII, should be visually
  unaffected, just confirms no regression from the font swap.

### B. Alternative considered — sender label source

If `_title`-as-sender-label (Decisions, above) turns out wrong once seen on
hardware: copy exactly `origin_len` bytes from the `MsgLogRecord` into a
NUL-terminated scratch buffer and run `translateUTF8ToBlocks()` on that
before ellipsizing, instead of using the live `_title`.

### C. Critique/revision history

Kept for provenance; none of this affects the Execution Plan above, which
is the current source of truth.

- **Round 1** (critique 2026-07-17): four high-priority findings + six
  design/verification gaps folded in. At the time: the old Progress section
  undercounted the compile-blocking gap (two missing RTC edits, not one),
  the title-row/counter bracket was split into two immediately-restored
  scopes, step 0 gained exact glyph-metric/license/assertion requirements,
  Verification gained both build envs + firmware-size tracking + a fuller
  hardware matrix.
- **Correction made directly with Alex after round 1**: the critique had
  proposed ellipsizing the *title* row against the counter/battery
  boundary. Alex clarified the title row is left exactly as-is (unbounded)
  since it only ever shares the top line with the battery icon — the
  defensive width-capping instead belongs on the timestamp+sender row below
  the y=11 divider. This is now the accepted-tradeoff decision recorded
  above, not open for reopening.
- **Round 2** (critique, re-reviewed 2026-07-17): confirmed the
  title/battery correction as settled, not reopened. Five more issues
  addressed, each checked against the actual codebase rather than taken on
  the critique's word alone: firmware-size baseline must be captured before
  font work starts (`env:native` build config); the glyph-count assertion
  is enforced by the BLE/USB builds, not `pio test -e native` (verified: no
  Adafruit GFX dependency there); the new font's data must be defined in
  one `.cpp`, not header-copied (verified against `PolishFont5x7`/
  `TomThumb`'s real include graph — active duplication, not hypothetical);
  `yAdvance` pinned to `6` to match `TomThumb`'s own struct; the
  Polish-glyph hardware test needed a real setup since `RenameNodeScreen`
  only renames this device's own name (`UITask.cpp:2575`) and 18 Polish
  letters don't fit one 32-byte name field.
- **Round 3** (critique, 2026-07-18): plan judged technically strong but
  too execution-fragile for handoff — historical narrative mixed into
  execution steps, hard-to-execute step numbering (`0`, `2b`), mutable
  progress embedded in the durable doc, verification overloaded without a
  clear must-pass/optional split, and the "title unbounded" tradeoff stated
  but not explicitly marked as a non-goal. This rewrite: separated Decision
  Log / Execution Plan / Verification / Appendix, moved progress tracking
  to `message-header-redesign-progress.md`, renumbered steps 1-9 linearly
  with done criteria, split must-pass verification from diagnostics, and
  marked the title/battery decision as an explicit accepted tradeoff.
- **Round 4** (critique re-read, 2026-07-18): structure confirmed
  execution-ready and progress-tracking confirmed matching the tree exactly
  (both missing `_rtc` edits still absent at `UITask.cpp:1931-1938` and
  `:2422`, verified again this round). Four concrete fixes made, all
  verified against the current tree rather than taken on the critique's
  word alone: Step 8's flash-delta formula now nets out the variant-local
  `TomThumb` copy that Step 4 removes (confirmed still present at
  `PolishSSD1306Display.h:16`/`:36`) instead of pure addition, and switches
  the acceptance number to actual ELF symbol sizes (`nm --size-sort`) rather
  than source-level estimates; the bitmap-table validator now checks an
  independently-declared `expected[]` metrics table instead of the same
  prose it was meant to catch typos in; the dangling `MEMORY.md`/
  `FontTestScreen` citation (confirmed absent from this repo via search) was
  replaced with a direct description of the temporary atlas screen; the
  `0x7F` unmapped/emoji fallback check was promoted from optional ("if
  possible") to the must-pass checklist, using that same atlas screen as
  its vehicle. Minor addition: a hashtag-channel Polish-name check noted as
  a cheap no-second-node supplementary path, since `AddHashtagChannelScreen`
  now goes through `KB_LANG_POLISH` (`TextInputState.h:48`) rather than the
  old ASCII-only widget.
- **Post-flash correction, direct from Alex (2026-07-18)**: Steps 1-8 were
  implemented and flashed to real hardware. Alex reported the title row's
  font change was wrong — it was never meant to be part of this redesign.
  **Reverted**: `ContactMessagesScreen`/`ChannelMessagesScreen`'s title
  (and, for Contact, counter) row is back to the normal font at `y=0`,
  exactly as it was before Step 5/7 touched it — see the corrected
  Decisions entry and Steps 5/7 above. Only the timestamp+sender row (the
  message's own first line) keeps the compact font, which is what this
  redesign was actually about. Both envs re-verified compiling clean after
  the revert; Step 8's size numbers in `plans/after-2026-07-18/README.md`
  now reflect less code than before the revert (smaller title-row
  `render()` bodies) and should be treated as superseded until re-measured.
- **Second post-flash correction, direct from Alex (2026-07-18)**: after
  reflashing the title-row revert above, Alex reported `ChannelMessagesScreen`
  wasn't showing a sender name at all — the header row showed only the
  date/time, and the message body's first line showed `"Sender: message"`
  (the raw stored text, unsplit). Investigated and confirmed: the original
  "no sender name available" call (Context/Decisions, both corrected above)
  was wrong — `MyMesh::sendChannelMessage()` bakes `"Name: message"` into
  the text before it's ever sent, so the name was always there, just
  unparsed. **Fixed**: `ChannelMessagesScreen::render()` now splits the
  translated message text on the first `": "`, moves the sender name to the
  header row (ellipsized, mirroring `ContactMessagesScreen`), and renders
  only the remainder in the message body — see the corrected Step 7 above.
  Added a `RIGHT_EDGE_MARGIN` constant to this class too (needed now that
  it draws a variable-length name). Both envs compile clean.
- **Third post-flash correction, direct from Alex (2026-07-18)**: sender
  name styling feedback after seeing the split-out name rendered — wanted
  it separated from the timestamp by one space, and inverted (light
  background, dark text), name only, not the date/time. **Fixed**: added a
  shared `ellipsizeText()` helper (right after `renderScrolledText()`) that
  computes the same truncated string `DisplayDriver::drawTextEllipsized()`
  would draw but returns it instead of drawing it immediately, so its width
  can be measured first — `drawTextEllipsized()` itself doesn't expose what
  it printed. Both `ContactMessagesScreen` and `ChannelMessagesScreen` now:
  measure a one-space gap via `getTextWidth(" ")` (not a magic pixel
  constant); ellipsize the name via the new helper; fill a `LIGHT`
  rectangle sized to the ellipsized text's actual width at `(y=14, height=8)`
  behind it; then print the name in `DARK` on top. Both envs compile clean.
- **Fourth post-flash correction, direct from Alex (2026-07-18)**: wanted
  more separation between the timestamp and the badge (extra plain/
  non-inverted space), plus inner white padding on both sides of the name
  inside the badge itself (text was touching the badge's own edges).
  **Fixed**: `gap` doubled to `getTextWidth(" ") * 2` (was one space); added
  `const int badge_pad = 2;` reserved on both sides — the `ellipsizeText()`
  max-width calc now subtracts `2 * badge_pad` up front so the text plus
  padding still fits within `RIGHT_EDGE_MARGIN`; the `fillRect` badge is
  `name_w + 2*badge_pad` wide starting at `badge_x`; the text itself prints
  at `badge_x + badge_pad`, i.e. indented into the badge rather than flush
  with its left edge. Both envs compile clean.
- **Step 9 closed, plan complete (2026-07-18)**: after the fourth
  post-flash correction, Alex confirmed the visual result was correct on
  the physical device. Verification combined a code trace (no-messages
  early return happens before either screen's `setCompactFont(true)`, so
  it can't inherit a leaked compact font; the badge/margin arithmetic
  guarantees the right edge is never reached by construction; no `return`
  sits between `setCompactFont(true)`/`(false)` in either screen), the
  native test suite (`test_ui_handheld`, 54/54, run directly against
  `.pio/build/native/program` rather than trusting `pio test`'s flaky
  summary line — doesn't cover this screen's actual pixel output, but
  confirms no regression in shared widget/nav logic), and Alex's own eyes
  on the device for what neither of those can check (message variety,
  today/non-today format, the atlas screen's glyphs/emoji fallback).
  `FontAtlasScreen` (class + its temporary main-menu row + the
  `font_atlas_screen` member) was then removed, both envs re-verified
  compiling clean, and Step 8 was re-run for real against that final
  build — see `plans/final-2026-07-18/README.md`: totals ble +416/usb +432
  bytes vs. the Step 2 baseline, fully explained symbol-by-symbol (new
  font net, `strstr`/`ellipsizeText` linkage from the sender-name work,
  `muted_icon` removal, and a `render()` size shift in each message
  screen), no anomalies. All 9 steps done.
