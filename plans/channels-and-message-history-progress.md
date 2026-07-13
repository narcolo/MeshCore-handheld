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
compiled/unit-tested theory. Follow-up rounds on the same hardware
reworked navigation (Channels opens straight into the list, "Messages"
menu removed), added a full EN/PL localization layer (`Lang.h`/
`Lang_EN.h`/`Lang_PL.h`), and fixed a real user-visible bug (message
timestamp shown against the wrong clock — see Lang/localization section
below).

**Part B (persistent message history) hardware-confirmed (2026-07-13).**
`MsgLog.h`/`.cpp` (pure record format/CRC32/encode-decode) +
`DataStore`'s file-I/O layer (3-phase torn-write, ring eviction, header
validation) are wired into `onMessageRecv`/`onChannelMessageRecv`, and
`ChannelMessagesScreen` reads from the real persistent store instead of
the earlier RAM-only ring buffer. Compiles clean on all representative
targets and passes the native test suite (`env:native_history`'s
`test_history` — CRC32 fixture, encode/decode round-trip,
flags-not-CRC-covered, corruption/validation rejection). **Confirmed on
real hardware**: a message received from another node, shown in
`ChannelMessagesScreen`, survives a full reboot and is still there
afterward — the same durability bar `saveChannels()` was held to. This
is the core milestone the whole plan's persistent-history goal was
about.

**On-device channel message compose/send, hardware-confirmed
(2026-07-13).** Not part of the original plan doc (which only specified
receiving/browsing) — added per direct request. `ComposeChannelMessageScreen`
(`TextFieldWidget` + Send/Cancel, `Charset::FULL`) reachable by pressing
ENTER inside `ChannelMessagesScreen`; sends via
`MyMesh::sendChannelMessage()`, the same `BaseChatMesh::
sendGroupMessage()` primitive the existing `CMD_SEND_CHANNEL_TXT_MSG`
companion-protocol handler already uses. **Confirmed on real hardware**:
typed and sent a message from the device itself.

**Contact message compose/send + browse, and outgoing-message storage
unification, hardware-confirmed (2026-07-13).** Added
`MyMesh::sendContactMessage()` (mirrors `sendChannelMessage()`, no text
prefix since `sendMessage()`'s pairing already carries identity) and
`ComposeContactMessageScreen`, reachable via a new `ContactMessagesScreen`
(mirrors `ChannelMessagesScreen`, keyed by the contact's raw `pub_key`)
that now sits between `ContactDetailScreen` and compose — closing the gap
this file used to list as "Contact-message UI — not added." Per an
explicit design decision, a sent message (channel or contact) is now
appended to the SAME per-source message-history log as received ones,
marked with a new `MSG_LOG_FLAG_OUTGOING` bit and sharing the same
per-source cap of 20 — reversing this file's earlier "sent messages are
deliberately NOT added" note. Reuses the pre-existing `offline_queue`/
`CMD_SYNC_NEXT_MESSAGE` app-sync pipeline (`queueChannelMessageForAppSync()`
/`queueContactMessageForAppSync()`, extracted from the receive-path
handlers as shared helpers) so a message sent while the phone is
disconnected still reaches the companion app once it reconnects and
polls — without needing to touch the Android app itself, since it
already understands the existing `RESP_CODE_CHANNEL_MSG_RECV`/
`RESP_CODE_CONTACT_MSG_RECV` wire frames.

**Bug found and fixed while wiring this**: the new app-sync helpers were
initially declared behind `#ifdef ENABLE_MESSAGE_HISTORY` in `MyMesh.h` —
would have broken (or silently regressed) companion-app message delivery
on every non-`ENABLE_MESSAGE_HISTORY` companion-radio variant. Caught
before hardware testing by re-inspecting the gating, fixed by making both
helpers unconditional (they're shared, portable-scope functionality, not
part of the message-history feature), and re-verified via `pio run` on
`Heltec_mesh_solar_companion_radio_ble` and `Station_G3_ESP32_companion_radio_ble`
— RAM usage matched their pre-existing baselines exactly.

**Bug found and fixed via hardware testing**: Polish diacritics typed
in `TextFieldWidget` (`Charset::FULL`) are stored as PolishFont5x7's
private single-byte codepage (0x80-0x91), not UTF-8 — sending that buffer
directly over the mesh produced mojibake ("Cześć" → "Cze??") on the
Android companion app. Fixed by adding `DisplayDriver::
translateBlocksToUTF8()` (inverse of the existing `translateUTF8ToBlocks()`),
overridden in `PolishSSD1306Display` with the reverse of its own decode
table, called on the composed text in both compose screens' `doSend()`
right before it reaches `sendChannelMessage()`/`sendContactMessage()`.
**Confirmed on real hardware**: Polish text sent from the device now
displays correctly on another node's Android companion app, and received
messages/contact browsing/compose-and-send all confirmed working
end-to-end.

**App-sync redone to serve directly from persistent MsgLog, hardware-confirmed
(2026-07-13).** Hardware testing surfaced two real problems with the
original app-sync design (a RAM-only 16-slot `offline_queue`, drained by
`CMD_SYNC_NEXT_MESSAGE`, that `queueChannelMessageForAppSync()`/
`queueContactMessageForAppSync()` fed): (1) its eviction policy always
dropped the oldest *channel* message first, unconditionally protecting
contact messages — a bias that, once outgoing sends also started
competing for the same 16 slots, could wipe out every channel message
before the phone ever connected ("I still don't see channel messages in
app"); (2) more fundamentally, the queue was pure RAM state with no
relationship to the durable `MsgLog` store, so anything not yet delivered
was lost outright on any reboot/reflash, and per explicit direction
("persisted only until Android app connected... downloadable"), that's
backwards — the persistent store should *be* the queue, not a passive
copy sitting next to a fragile one.

Redone: `queueChannelMessageForAppSync()`/`queueContactMessageForAppSync()`
no longer enqueue into `offline_queue` at all on an `ENABLE_MESSAGE_HISTORY`
build (the `appendMessage()` record they were built from already durably
holds the message with `MSG_LOG_FLAG_PENDING_SYNC` set). New
`DataStore::getNextPendingSyncMessage()`/`countPendingSyncMessages()` scan
`MsgLog` for oldest-pending-first; new `MyMesh::buildNextPendingMessageFrame()`
builds the exact same `RESP_CODE_CHANNEL_MSG_RECV(_V3)`/
`RESP_CODE_CONTACT_MSG_RECV(_V3)` wire frames directly from a `MsgLogRecord`
(reconstructing `channel_idx` from the record's `sha256(secret)` key by
scanning channel slots; contact records already store the raw `pub_key`
as their key, so no lookup is needed there), then calls the new
`DataStore::deleteMessage()` (invalidates the record outright — `version=0`,
the same single-byte trick eviction already used) once the frame is built.
`CMD_SYNC_NEXT_MESSAGE`'s handler now tries this first, falling back to
the plain `offline_queue` (fixed to a straightforward oldest-evicted-first
FIFO, no more channel-message bias) only for traffic that was never part
of message history to begin with (`RESP_CODE_CHANNEL_DATA_RECV` — raw
channel data, not chat text). Non-`ENABLE_MESSAGE_HISTORY` builds are
completely unaffected — `queueChannelMessageForAppSync()`/
`queueContactMessageForAppSync()` still build+enqueue exactly as before on
those variants, verified via the usual Heltec/ESP32 sanity builds (RAM
matched baseline exactly both times).

One accepted behavior change: the app-sync frame's timestamp field is now
always this device's own local receive/send time (`MsgLogRecord.timestamp`),
not the sender-embedded timestamp the original `onChannelMessageRecv()`
path used to forward verbatim — `MsgLogRecord` never stored the
sender-embedded value in the first place (a deliberate earlier fix for
this GPS-less board's unsynced-RTC bug), so building the frame from the
persisted record loses that distinction. Judged an acceptable, arguably
more-consistent tradeoff (the on-device display and the app now agree on
one timestamp source) rather than adding a second stored timestamp field
to recover it.

**Confirmed on real hardware**: sent/received channel and contact
messages while the phone was disconnected, confirmed both appear in
on-device history, then connected the app and confirmed both message
types download to it and disappear from on-device history immediately
afterward.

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

### Navigation rework + localization (post-hardware-test follow-up)
- Removed the root "Messages" menu entry (it only ever showed
  recently-heard adverts, not message content — a pre-existing naming
  mismatch, not something introduced this session) and `HomePage::RECENT`
  (ui-handheld-local only; `MyMesh::getRecentlyHeard()`/`AdvertPath`
  untouched since `ui-tiny`/`ui-new` still use them).
- "Channels" now opens `ChannelListScreen` directly — no "View all"
  submenu layer. "Add hashtag channel" folded into the same list as a
  synthetic trailing "+ Add channel" row.
- `ChannelDetailScreen` replaced by `ChannelMessagesScreen`: selecting a
  channel shows its message history (newest-first, UP/DOWN to scroll),
  not static name/secret/hash info.
- `Lang.h` (shared `Str` enum) + `Lang_EN.h`/`Lang_PL.h` (per-language
  `T(Str)`/`monthAbbrev()`): every user-visible string in `UITask.cpp`
  localized, selected via `LANG_PL` (enabled for this board). Found and
  fixed a real bug while writing the Polish strings: C++ `\x` escapes are
  greedy and consume any following hex-digit character (`0-9`,`a-f`,
  `A-F`), so `"\x84dzia"` silently corrupts into a bogus multi-digit
  escape that eats the `d` — every diacritic is now isolated in its own
  adjacent string literal (`"\x84" "dzia"`), verified byte-for-byte via a
  standalone host compile+dump against both language files.
- Fixed a real timestamp bug found via hardware testing: `MyMesh` was
  persisting the message's *sender*-embedded timestamp (decoded from the
  packet payload) rather than local receive time, so a message's "age"
  could go negative ("unknown") the moment the two devices' clocks
  disagreed — this board has no GPS, so its RTC may never be
  time-synced. Fixed to always use `getRTCClock()->getCurrentTime()` at
  receipt, matching the pre-existing `MsgPreviewScreen` convention. Per
  a later request, the display itself now shows an absolute
  `HH:MM D MMM` time rather than relative "X ago" math.

### Part B — durable per-source message history
New files `examples/companion_radio/MsgLog.h`/`.cpp`; changes to
`DataStore.h`/`.cpp`, `MyMesh.h`/`.cpp`, `UITask.cpp`.
- **Record format**: 253 bytes, field-by-field on-disk layout exactly as
  specified in the plan (`version`/`crc32`/`flags`/`type`/`record_id`/
  `source_id`/`timestamp`/`path_len`/`txt_type`/`snr`/`extra`/`origin`/
  `text`). CRC32 (standard CRC-32/ISO-HDLC, pinned fixture
  `crc32("123456789") == 0xCBF43926`) covers `type`..`text` only —
  deliberately excludes `version`/`crc32` itself/`flags`, so
  `clearPendingSync()`'s single-byte flag mutation never needs to
  recompute a checksum. `MsgLog.h`/`.cpp` has zero `Adafruit_LittleFS`
  dependency — pure structs + encode/decode/CRC32 — specifically so it
  can run under `env:native_history` without the filesystem adapter
  abstraction the plan's Part E calls for (still not built; see gaps).
- **Key scheme**: `MsgLogKey{type, id[32]}` — contact keys are the raw
  `pub_key`; channel keys are `sha256(channel.secret)` (the digest, not
  the raw secret, so the history file never duplicates real key material
  already in `/channels2`). `MyMesh::makeContactMsgLogKey()`/
  `makeChannelMsgLogKey()` are the only facade UI code should ever call.
- **Storage**: one file (`/msg_log` on `ExtraFS`), preallocated ring,
  9-byte header (magic/format-version/record_size/slot_count) +
  `MSG_LOG_SLOT_COUNT` fixed slots. **Slot count set to 24** — the plan's
  own "Storage sizing" section explicitly left this open and suggested
  "20-30 slots" over a previously-floated 100 (which it showed doesn't
  fit alongside contacts/channels/adv_blobs in the 100 KiB `ExtraFS`
  partition); 24 was picked as a product decision, **not yet confirmed
  against real on-hardware free-space measurement** — see gaps.
  Per-source visible cap = 20 (independent of, smaller than, the
  file-wide slot count).
- **Write path**: `DataStore::appendMessage()` does the plan's exact
  3-phase torn-write (invalidate `version=0` first, write everything
  else, commit `version` last), each phase `flush()`ed and length
  -checked. `record_id` is a monotonic `u64` consumed unconditionally
  even if the write then fails (rescanned to `max+1` on every boot via
  `msgLogScanMaxRecordId()`). Eviction is the plan's two-mechanism
  policy: per-source cap (evict this key's own oldest cleared-then-any
  visible record) takes priority over "is there a free slot," then
  global slot-pressure eviction in strict order (cleared CLI → pending
  CLI → cleared visible → pending visible, last resort) once neither of
  the above applies.
- **Read path**: `DataStore::getVisibleMessagePage()` — one full-file
  scan per call, returns a page **and** the total visible count from the
  same snapshot, ordered `record_id` descending, excludes
  `TXT_TYPE_CLI_DATA` inside the API itself. `MyMesh::
  getVisibleMessagePage()` is the UI-facing facade (`UITask` holds no
  `DataStore*`).
- **Wiring**: `MyMesh::onChannelMessageRecv()`/`queueMessage()` (covers
  `onMessageRecv`/`onCommandDataRecv`/`onSignedMessageRecv`) call
  `appendMessage()` synchronously in the receive callback, exactly as the
  plan specifies for now — a failure is silently ignored at the call
  site (live delivery must never depend on flash succeeding). Both use
  local receive time (`getRTCClock()->getCurrentTime()`), not the
  sender-embedded timestamp — see the timestamp-bug fix above.
- **UI**: `ChannelMessagesScreen` (ui-handheld) reads from
  `getVisibleMessagePage()` directly, replacing the earlier RAM-only ring
  buffer entirely. `ContactMessagesScreen` (added later, see below) reads
  the same way for contacts.
- **Fixed a real stack-overflow risk while building this**: the read
  path's local "collect every match, sort" buffer
  (`MsgLogRecord matches[MSG_LOG_SLOT_COUNT]`) is ~6 KiB — too large for
  an embedded task stack, especially several frames deep inside a UI
  render call. Moved to `static` storage (safe here specifically because
  it's a non-reentrant leaf call in single-threaded firmware, not a
  general thread-safety guarantee).
- **Tests**: `test/test_history/test_msglog.cpp` — CRC32 fixture,
  channel/contact record round-trip, version-zero-means-empty,
  corrupted-CRC rejection, flags-excluded-from-CRC (the
  `clearPendingSync()` precondition), unknown-flag-bit rejection,
  invalid-type/extra_len-mismatch rejection. **Not tested**: the file-I/O
  layer itself (header creation/validation, 3-phase write, eviction
  selection) — this would need the filesystem adapter abstraction (still
  not built) to run under `env:native_history`; today it's verified only
  by real-firmware compilation and manual review, not fault-injected unit
  tests.

### Channel message compose/send (not in the original plan doc)
- `MyMesh::sendChannelMessage(channel_idx, text)` — thin facade over the
  existing `BaseChatMesh::sendGroupMessage()`, using this device's own
  local time (no remote timestamp exists for an on-device compose).
- `ComposeChannelMessageScreen` (ui-handheld): `TextFieldWidget` with
  `Charset::FULL` + Send/Cancel `ActionWidget`s, buffer sized `char[64]`.
  Reached via `KEY_ENTER` inside `ChannelMessagesScreen` (previously
  unused there). `ChannelMessagesScreen::setChannel()` now also takes
  the raw `channel_idx` alongside the `MsgLogKey`, since sending needs
  the real slot/`ChannelDetails`, not the key's sha256 digest.
- New `Lang.h`/`Lang_EN.h`/`Lang_PL.h` entries: `COMPOSE_TITLE`,
  `FIELD_MESSAGE`, `ACTION_SEND`, `ENTER_A_MESSAGE`, `MESSAGE_SENT`,
  `SEND_FAILED`.
- Superseded by the outgoing-message-storage unification below: a sent
  message is now persisted into the same message-history store as
  received ones (`MSG_LOG_FLAG_OUTGOING`), and does appear in
  `ChannelMessagesScreen`/`ContactMessagesScreen` afterward (with a `> `
  marker distinguishing it from received messages, since a b/w display
  can't use color for this).

### Contact message compose/send + browse, and outgoing-message storage
### unification (not in the original plan doc)
- `MSG_LOG_FLAG_OUTGOING` (`MsgLog.h`) marks a locally-composed/sent
  message; `DataStore::appendMessage()` takes a new `bool outgoing`
  parameter setting this bit. Per explicit design decision, outgoing
  messages share the exact same per-source ring/cap as received ones
  (not a separate store), so history is now consolidated into one
  conversation view.
- `MyMesh::sendChannelMessage()`/`sendContactMessage()` both now: send
  via the existing `BaseChatMesh` primitive, append the sent text to
  `MsgLog` with `outgoing=true`, and queue it via
  `queueChannelMessageForAppSync()`/`queueContactMessageForAppSync()` —
  shared helpers extracted out of `onChannelMessageRecv()`/`queueMessage()`
  reusing the pre-existing `offline_queue`/`CMD_SYNC_NEXT_MESSAGE`
  mechanism, so a sent message reaches the companion app on its next
  connect even if it was offline at send time. These helpers are
  deliberately NOT gated behind `ENABLE_MESSAGE_HISTORY` (see the bug
  note above) — they're portable-scope, needed by every companion-radio
  variant regardless of whether message history is enabled.
- `MyMesh::sendContactMessage(recipient, text)`: thin facade over
  `BaseChatMesh::sendMessage()`, no text prefix (unlike the channel path,
  direct-message identity comes from the encrypted pairing itself, not a
  `"Name: "` string).
- `ContactMessagesScreen` (ui-handheld): mirrors `ChannelMessagesScreen`
  exactly, keyed by `MyMesh::makeContactMsgLogKey()`. `ContactDetailScreen`'s
  `KEY_ENTER` now opens this screen (previously went straight to compose);
  `ContactMessagesScreen`'s own `KEY_ENTER` reaches
  `ComposeContactMessageScreen` — mirrors the channel-side
  list→messages→compose nesting exactly.
- `ComposeContactMessageScreen` (ui-handheld): `TextFieldWidget` +
  Send/Cancel, holds a `ContactInfo` by value (copied at selection time,
  not re-looked-up by index — contacts don't have channels' "stable slot"
  guarantee).

### Outgoing text UTF-8 transcoding fix (found via hardware testing)
- `TextFieldWidget` (`Charset::FULL`) stores typed Polish letters as
  PolishFont5x7's private single-byte codepage (0x80-0x91), not UTF-8 —
  sending that buffer as-is over the mesh produced mojibake on receiving
  MeshCore clients (confirmed: "Cześć" arrived as "Cze??" in the Android
  companion app).
- Added `DisplayDriver::translateBlocksToUTF8()` (base: passthrough) and
  overrode it in `PolishSSD1306Display` with the exact inverse of its
  existing `translateUTF8ToBlocks()` decode table (single codepage byte →
  its two-byte UTF-8 sequence; any other high byte, e.g. a stray `0x7F`
  block placeholder, maps to `'?'` since the original UTF-8 it may have
  replaced is unrecoverable).
- Both compose screens' `doSend()` now convert the trimmed typed buffer
  through this before it reaches `sendChannelMessage()`/
  `sendContactMessage()`.

## Known gaps / explicitly deferred

- **Slot count (24) is a stated product decision, not yet confirmed**
  against real on-hardware free-space measurement
  (`getStorageUsedKb()`/`getStorageTotalKb()`) with contacts/channels/
  adv_blobs also populated near their own compiled maxima — the plan's
  own explicit prerequisite for finalizing this number.
- **The flash-latency/endurance benchmark gate the plan requires before
  wiring synchronous `appendMessage()` calls into the receive path was
  skipped** — this needs real hardware measurement I can't perform
  autonomously. The wiring is in place; its worst-case latency and
  flash-wear impact on live radio/BLE handling is unverified.
- **Part C, partially superseded**: `record_id` IS now wired into the
  app-sync path (see "App-sync redone" above) — `CMD_SYNC_NEXT_MESSAGE`
  serves directly from `MsgLog`'s `PENDING_SYNC` set and deletes each
  record once delivered, which covers the core "don't lose messages
  before the app connects" goal without the rest of Part C's machinery.
  Still **not implemented**: `writeFrameChecked()`/`tryEnqueue()`/a
  completion-tracking FIFO with the three pinned timing constants, or any
  retry/ack-confirmation semantics — delivery here is "handed to
  `_serial->writeFrame()` once, then deleted," not confirmed-received by
  the app. `clearPendingSync()` (a softer "mark synced, keep the record"
  primitive Part C's fuller design was built around) still exists but is
  unused — deletion was chosen instead per explicit direction that
  on-device history should not outlive the app's copy of it.
- **Filesystem adapter abstraction** (plan Part E) — still not built;
  this is why the message-history file-I/O layer (header validation,
  3-phase write, eviction selection) has no fault-injected unit tests,
  only the pure record-format logic in `MsgLog.cpp` does.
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
- **`saveContacts()` hardening** — same pattern as `saveChannels()`,
  mechanical but not yet done.
- **`ChannelListScreen`'s slot-mapping test** — logic manually verified
  against the plan's exact scenario but not covered by an automated test;
  would need a fake/mockable `MyMesh` (the native test env doesn't
  compile `MyMesh.cpp`/`UITask.cpp` at all today).

## Suggested next steps, in order

1. Confirm the slot-count (24) decision against real
   `getStorageUsedKb()`/`getStorageTotalKb()` measurement with the other
   three ExtraFS stores populated, and adjust if needed.
2. `saveContacts()` hardening (mechanical repeat of `saveChannels()`'s
   fix, already scoped in the plan).
3. The filesystem adapter abstraction (plan Part E) — unlocks
   fault-injected tests for the message-history file-I/O layer itself
   (not just the pure record format) and a real `ChannelListScreen`
   slot-mapping test.
4. Part C's remaining transport completion work
   (`writeFrameChecked()`/`tryEnqueue()`/a completion-tracking FIFO with
   retry) — self-contained, no dependency on the contested preference
   state machine. Note: the core "don't lose a message before the app
   connects" goal is now covered (`CMD_SYNC_NEXT_MESSAGE` serves directly
   from `MsgLog`'s `PENDING_SYNC` set, deleting each record once handed to
   `_serial->writeFrame()`); what's still missing is confirming the app
   actually *received* it before deleting — today a message is deleted
   optimistically the moment it's written to the wire, not on any ack.
5. Resolve the platform-capability guard and identity-recovery status
   for preferences (critique round 36), then implement the reset state
   machine.
