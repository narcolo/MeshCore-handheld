# Implementation Progress: Hashtag Channels + Persistent Message History

Tracks actual code implemented against `channels-and-message-history.md`
(currently v3.35, thirty-six critique rounds). Nothing in this file has
been committed to git — all changes below are uncommitted working-tree
edits, left for review.

**Verification method throughout**: real firmware compiles (`pio run`)
against the two `wio-tracker-l1-promicro` companion-radio envs (BLE/USB),
plus cross-platform sanity builds (a non-wio nRF52 variant, and ESP32 for
the unhardened branch), and the native GoogleTest suite (`pio test`).

**Hardware validation (2026-07-13)**: flashed the BLE build
(`WioTrackerL1Promicro_companion_radio_ble`) to a real ProMicro nRF52840
via UF2. Confirmed on-device: the "Channels" menu shows the new "View
all"/"Add hashtag channel" submenu; adding a hashtag channel (`#bot`)
through `AddHashtagChannelScreen` succeeds, and the channel is still
present after a full reboot — this is the end-to-end confirmation that
both the Channel UI flow (validate → hash → duplicate-check →
`setChannelAndSave()`) and the `saveChannels()` durability fix (temp
-write/verify/atomic-rename) actually work on real flash, not just in
compiled/unit-tested theory.

## Done

### Revised implementation order, step 1 — build flags
- `ENABLE_MESSAGE_HISTORY` and `ENABLE_ADVERT_RECONCILIATION` added to
  `variants/wio-tracker-l1-promicro/platformio.ini`'s `_ble`/`_usb` envs.
- New `[env:native_history]` in root `platformio.ini`, defining both
  flags, isolated from `[env:native]` via `test_ignore`/directory split.
- `test/test_history/test_feature_flag.cpp`: a `#error`-gated compile-time
  proof that both flags are actually defined in `env:native_history` and
  absent from `env:native` — stronger than a runtime `#ifdef` assertion.
- Confirmed via `pio run`: both wio-tracker envs, `Heltec_mesh_solar_
  companion_radio_ble` (a different nRF52 variant), and
  `Station_G3_ESP32_companion_radio_ble` (unhardened-branch platform) all
  still build.

### Revised implementation order, step 2 — TextFieldWidget charset mode
- `examples/companion_radio/ui-handheld/Widgets.h`: added
  `enum class Charset { FULL, ASCII_ONLY }`, a constructor parameter
  (default `FULL`, backward-compatible), `fullCharset()`/
  `asciiOnlyCharset()` as public static accessors, `charset()` now an
  instance method dispatching on the stored mode.
- Tests in `test/test_ui_handheld/test_widgets.cpp`: `ASCII_ONLY`
  contains no byte `>= 0x80`; default (no charset arg) still reaches a
  Polish glyph byte (regression guard for `RenameNodeScreen`).

### `saveChannels()` durability hardening (shared, portable-scope fix)
Matches the plan's Part A item 3 mandatory-fix spec.
- `DataStore::saveChannels()` (`DataStore.h`/`.cpp`): signature changed
  `void` → `bool`. On `NRF52_PLATFORM`/`STM32_PLATFORM`: write to
  `/channels2.tmp`, verify **by content** (re-derive the same record
  sequence from the host a second time and byte-compare against what was
  read back from the reopened temp file — not size-only), then
  `rename()` onto `/channels2`. The canonical file is never deleted,
  truncated, or opened for write until a verified-good replacement
  exists; any failure at any step leaves it untouched. Other platforms:
  unchanged behavior, now reporting `bool`.
- `DataStore::begin()`: removes any stale `/channels2.tmp` on boot (an
  interrupted attempt never became the source of truth).
- `MyMesh.h`: `saveChannels()` wrapper now returns `bool`. New public
  `setChannelAndSave(idx, details)` → `SetChannelResult{OK, BAD_INDEX,
  SAVE_FAILED}` — snapshots the slot via `getChannel()`, calls
  `setChannel()`, calls `saveChannels()`, and rolls the slot back to its
  snapshot if the save fails. One shared helper, not two independent
  copies.
- `MyMesh.cpp`: `CMD_SET_CHANNEL` handler now uses `setChannelAndSave()`
  and reports `ERR_CODE_NOT_FOUND` (bad index) vs `ERR_CODE_FILE_IO_ERROR`
  (save failed) distinctly. CLI `rebuild` handler now checks
  `saveChannels()`'s result instead of unconditionally printing success.

**Not done**: `saveContacts()` needs the identical hardening (same
destructive delete-before-write bug, explicitly flagged in the plan as
belonging alongside this fix) — not implemented this session.
**Not done**: the plan's full `checkCapacity()`-gated tri-state
(`SAVED`/`IO_ERROR`/`NO_SPACE`) result and the migration/salvage engine
around it — this hardening is the core atomicity fix only, without the
capacity-preflight layer the fuller design calls for.

### Channel UI (Part A)
All in `examples/companion_radio/ui-handheld/UITask.cpp`/`.h`.
- `ChannelDetailScreen`: read-only, `FormScreen`/`LabelWidget` (mirrors
  `ContactDetailScreen`) — name, 128/256-bit secret length, hex routing
  hash.
- `ChannelListScreen`: mirrors `ContactListScreen`, but tracks each
  populated **slot index** separately from its visual row position
  (channels can have holes; contacts currently can't) — `ENTER` opens
  the tracked slot, not the row ordinal. Manually traced against the
  plan's exact test scenario (slots 0/3/7 populated, row 1 → slot 3);
  not exercised by an automated test yet (would need a fake `MyMesh`,
  which doesn't exist — see Known Gaps).
- `AddHashtagChannelScreen`: `TextFieldWidget` with `Charset::ASCII_ONLY`
  (never the default — avoids hashing/storing PolishFont5x7's private
  codepage bytes as if they were UTF-8). Save flow: trim → reject empty
  → defensive leading-`#` stripping (currently unreachable from on-device
  typing, kept for robustness per the plan's own note) → build
  `"#" + tag`, **reject** (don't truncate) if it exceeds 31 bytes →
  `sha256()` → 16-byte secret → duplicate check (name or derived secret)
  → first-empty-slot scan → "channels full" if none → `setChannelAndSave()`
  → alert + pop on success, alert + stay on failure (rollback already
  happened inside the helper).
- Menu wiring: replaced the old `act_channels` → `gotoDummyScreen`
  dummy with a real 2-item `ListMenuScreen` ("View all" /
  "Add hashtag channel"), same pattern as the existing `contacts_menu`.

## Known gaps / explicitly deferred

- **Preference-recovery state machine** (`PrefsLoadResult`,
  `_prefs_load_degraded`/`_prefs_reset_reboot_pending`, `CMD_RESET_PREFS`,
  the `FIRMWARE_VER_CODE`/byte-82 platform capability guard,
  `ResetPreferencesScreen`) — **not implemented**. This is the most
  heavily-revised part of the design (rounds ~28–36) and the critique's
  own "Implementation Readiness" note explicitly says to resolve the
  platform-capability contract and identity-recovery status before
  landing it. Implementing it now, autonomously, without the same
  cross-checking rigor the plan itself went through, was judged too
  risky for code that governs a real device's boot/identity behavior.
- **Message-history storage/migration engine** (Part B/C: durable
  record format, `adv_blobs`/`contacts3`/`channels2` migration and
  salvage, the CRC32-manifest transaction system, the filesystem adapter
  abstraction for host-testable fault injection, pending-sync/in-flight
  retry) — **not implemented**. This is the largest remaining piece of
  the plan by far.
- **On-device message history UI** (Part D) — depends on the above.
- **BLE/USB transport completion work** (Part C: `writeFrameChecked()`,
  `tryEnqueue()`, completion FIFO, the three pinned timing constants,
  identity-recovery CLI) — **not implemented**; still design-only in the
  plan doc.
- **`saveContacts()` hardening** — flagged above, same pattern as
  `saveChannels()`, mechanical but not yet done.
- **`ChannelListScreen`'s slot-mapping test** — logic manually verified
  against the plan's exact scenario but not covered by an automated test;
  would need a fake/mockable `MyMesh` (the native test env doesn't
  compile `MyMesh.cpp`/`UITask.cpp` at all today).
- No hardware-in-the-loop testing was performed — all verification is
  compile success + native unit tests.

## Suggested next steps, in order

1. `saveContacts()` hardening (mechanical repeat of `saveChannels()`'s
   fix, already scoped in the plan).
2. Part C's transport completion work (`writeFrameChecked()`/
   `tryEnqueue()`/completion FIFO) — self-contained, no dependency on
   the contested preference state machine.
3. The filesystem adapter abstraction (plan step 3's remaining half) —
   unlocks host-testable fault injection for everything in Part B and
   for a real `ChannelListScreen` slot-mapping test.
4. Resolve the platform-capability guard and identity-recovery status
   for preferences (critique round 36), then implement the reset state
   machine.
5. Part B (message-history store) once the adapter exists.
