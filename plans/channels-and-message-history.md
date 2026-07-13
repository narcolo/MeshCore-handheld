# Plan: Hashtag Channels + Persistent Message History (v3.35)

Branch: `wio-tracker-l1-promicro`. Scope: ui-handheld variant + shared
companion_radio infra (`MyMesh.cpp`, `DataStore.cpp`) it depends on.

This document has been through thirty-six critique rounds
(`channels-and-message-history-critique.md`, re-read and re-verified
against source fresh each round — most recently 2026-07-13). The body
above reflects the current design. Several "Changes from ..."/"Critique
of ..." sections are preserved near the bottom as an audit trail of how
it got here — **they describe superseded designs, not current
guidance**; if anything below conflicts with the main body above it, the
main body wins.

## Goals

1. Make the "Channels" menu item real (currently `gotoDummyScreen`): list
   configured channels, and let the user join a public/topic "hashtag
   channel" on-device without typing a raw secret.
2. Give the device a flash-persisted **received**-message history — **up
   to 20 visible messages per contact/channel, subject to a shared global
   record cap** across all sources combined (corrected wording, critique
   high-priority #4: with the global cap now materially smaller than
   originally assumed — see "Storage sizing" — an unqualified "last 20
   per contact/channel" is not actually deliverable once more than a
   handful of sources are simultaneously active; two busy sources can
   evict each other's history well before either individually reaches
   20. The per-source cap is a ceiling this design enforces, not an
   independent guarantee immune to how many other sources exist) — see
   Part B's scope decision: incoming only, not outgoing sends — so
   standalone (no-phone) use has something to browse, and it survives
   reboot — unlike the current RAM-only buffers. This is **durable
   history that outlives a phone sync**, not a delete-on-sync backlog
   (see "Changes from v1" #1).
3. When a phone app connects, backlog accumulated while standalone (and
   specifically: backlog whose only copy was in RAM before a reboot wiped
   it) should flow to it through the **existing** BLE pull command —
   **up to the same shared global record cap**, not the RAM
   `offline_queue`'s full 256-frame capacity (corrected wording, critique
   high-priority #4: a 20-30-slot global file can only ever hold a small
   fraction of what the existing 256-entry RAM queue can, so "survives
   reboot" is bounded by the much smaller flash store's size, not by the
   RAM queue's — a device that accumulates a large standalone backlog
   before rebooting recovers a **policy-selected bounded subset** of it,
   not simply "the most recent slice" — corrected wording, since Part B's
   history-first eviction is value/type-based, not pure recency: a newer
   pending CLI record can be evicted before an older pending visible
   message, so what survives is whatever the eviction tiers left behind,
   not strictly "whatever arrived last"),
   unchanged. No new wire protocol.

## Feature gating — build-flag scoped, not portable-everywhere (decision)

**A real gap in every prior round of this plan**: `examples/companion_radio/
MyMesh.*` and `DataStore.*` are shared source, compiled into *every*
companion-radio variant (ESP32, RP2040, STM32, and other nRF52 boards),
not just `WioTrackerL1Promicro`. But this plan's design is scoped to this
one variant specifically — the `ExtraFS` sizing math (Storage sizing),
the `File` API assumptions (Adafruit_LittleFS's `flush()`/`close()`
returning `void`), and the whole feature's premise depend on details this
plan investigated for *this* board only. Every prior round added fields,
methods, and receive-path writes to these shared files **unconditionally**
— meaning, as written, this plan would change RAM usage and receive-path
behavior for every companion-radio variant, not just this one, and
target-specific `File` API assumptions might not even compile on other
platform branches (ESP32/RP2040/STM32 use different filesystem headers
entirely, per `DataStore.cpp`'s own `#if defined(...)` branches elsewhere
in that file).

**Decision: add an `ENABLE_MESSAGE_HISTORY` build flag**, defined only in
the two **firmware** environments —
`wio-tracker-l1-promicro/platformio.ini`'s `_ble` and `_usb` envs — **plus
one explicit, named exception: the dedicated `env:native_history` test
environment** (Part E) also defines it, since that environment's entire
purpose is compiling and exercising the guarded code on the host. Every
*other* environment — every other companion-radio firmware variant, and
the existing `env:native`/`test_ui_handheld` — compiles exactly as it
does today with the flag undefined. (Stated as "firmware environments
plus the one named native exception," not just "defined only in the two
Wio environments," specifically so a literal implementation doesn't
accidentally omit the define from `env:native_history` and leave Part
E's own test list without anywhere to run — the omission this wording
fix prevents.) Guard every new field, method, and receive-path/sync-path
behavior change in `MyMesh.*`/`DataStore.*` behind
`#ifdef ENABLE_MESSAGE_HISTORY`. Every other companion-radio variant
compiles exactly as it does today — no new fields in `Frame`, no new
`DataStore` methods, no behavior change in `onMessageRecv`/
`onChannelMessageRecv`/`CMD_SYNC_NEXT_MESSAGE` — when the flag isn't
defined. (The alternative — implement the store portably for every
filesystem backend and run a full companion-radio build/test matrix — is
a much larger undertaking than this feature's actual scope calls for, and
wasn't what was asked for; the build-flag approach matches the stated
scope directly.)

**Test matrix consequence**: add at minimum one target build with
`ENABLE_MESSAGE_HISTORY` defined (this variant, both envs) and confirm at
least one *other* companion-radio variant still builds successfully with
the flag undefined (i.e., unaffected) — in addition to the native tests
already planned. This should be an explicit step in "Revised
implementation order," not assumed to follow automatically from careful
`#ifdef` placement.

**Explicit exception to "every other variant compiles exactly as it does
today": the shared filesystem-hardening fixes are not gated by
`ENABLE_MESSAGE_HISTORY` at all, and this section's promise above needs
to say so rather than contradict Part B's own scope decisions** (design
correction #4, critique round nineteen — this plan separately and
repeatedly decided that `saveChannels()` hardening, the per-store
migration/reconciliation/salvage redesign, the shared CRC32 utility, and
both `getBlobByKey()` fixes are shared, portable-scope bug fixes on the
`NRF52_PLATFORM`/`STM32_PLATFORM` branch — deliberately *not* behind
`ENABLE_MESSAGE_HISTORY`, since the bugs they fix predate and are
independent of this feature. That is correct and intentional, but this
section's blanket "no `DataStore` API or behavior changes... when the
flag isn't defined" promise, as stated, is simply false for those fixes —
`saveChannels()`'s and `getBlobByKey()`'s signatures change, migration
behavior changes, and a new static RAM allocation is added, on every
nRF52/STM32 `ExtraFS`/QSPI variant, regardless of the flag): every other
companion-radio variant compiles exactly as it does today **for the
message-history-specific additions** (no new `Frame` fields, no new
`DataStore` message-history methods, no behavior change in
`onMessageRecv`/`onChannelMessageRecv`/`CMD_SYNC_NEXT_MESSAGE`) — but
**does** pick up the independently-justified shared hardening fixes on
any variant sharing the `NRF52_PLATFORM`/`STM32_PLATFORM` branch, exactly
as each of those fixes' own sections already state. State the two
categories separately here so the scope and the required build matrix
agree: the message-history-specific build matrix needs only one
`ENABLE_MESSAGE_HISTORY`-defined build plus one unaffected-variant build
(above); the shared-hardening build matrix needs the broader
representative-nRF52/STM32-variant coverage each hardening fix's own
section already requires.

**A third category, narrower than "shared hardening": `adv_blobs`
reconciliation specifically is gated behind its own flag,
`ENABLE_ADVERT_RECONCILIATION`, defined only for
`wio-tracker-l1-promicro` and `env:native_history`** (critique
high-priority #3, two rounds back — this piece alone carries a permanent
≈18 KiB static RAM cost, and this plan has only confirmed that cost is
affordable on this variant's 256 KiB nRF52840; every other
`NRF52_PLATFORM`/`STM32_PLATFORM` `ExtraFS`/QSPI variant keeps
`adv_blobs`'s **current, unfixed** behavior — including the known
`checkAdvBlobFile()`-runs-first ordering bug — until it is individually
reviewed, RAM-mapped on real hardware against the 32 KiB minimum free
-headroom threshold (design correction #2, this round), and explicitly
added to this flag's definition). Every other shared-hardening fix
(`saveChannels()`, contacts/channels branch 1/2/3, `getBlobByKey()`, the
CRC32 utility, `checkCapacity()`) has no comparable fixed RAM cost and
stays on the broader `NRF52_PLATFORM`/`STM32_PLATFORM` scope. The
shared-hardening build matrix therefore needs: one other real
`NRF52_PLATFORM`/`STM32_PLATFORM` `ExtraFS`/QSPI variant confirming the
*non*-`adv_blobs`-reconciliation fixes compile and behave correctly with
`ENABLE_ADVERT_RECONCILIATION` undefined (confirming the static table is
genuinely absent, not just untested); plus this variant's own build with
the flag defined, RAM-mapped per "Storage sizing."

## Current state (verified in source)

- `ContactListScreen`/`ContactDetailScreen`/`RenameNodeScreen` in
  `examples/companion_radio/ui-handheld/UITask.cpp` establish the
  NavStack/FormScreen/TextFieldWidget/ActionWidget patterns to mirror.
- Channels backend already exists: `BaseChatMesh::getChannel/setChannel/
  addChannel` (`src/helpers/BaseChatMesh.h/.cpp`), `MAX_GROUP_CHANNELS=40`
  for this variant (`variants/wio-tracker-l1-promicro/platformio.ini`).
  `getChannel(idx, dest)` returns any slot in `[0, MAX_GROUP_CHANNELS)`
  regardless of population; empty slots have `name[0]==0`.
- `MyMesh::saveChannels()` already exists (`MyMesh.h:203`,
  `void saveChannels() { _store->saveChannels(this); }`) and is exactly
  what `CMD_SET_CHANNEL` calls after `setChannel()`
  (`MyMesh.cpp:1706-1707`). `AddHashtagChannelScreen` should follow the
  identical `setChannel()` → `saveChannels()` sequence, not invent a new
  persistence path.
- "Public" channel is pre-configured at boot with a hardcoded well-known
  secret (`MyMesh.cpp:961`, `addChannel("Public", PUBLIC_GROUP_PSK)`) —
  zero typing needed, already works.
- **Hashtag Channels are a real, documented MeshCore mechanism**
  (`docs/companion_protocol.md`, "Channel Management" section): secret =
  first 16 bytes of `sha256(name)`, e.g. `sha256("#test")` →
  `9cd8fcf22a47333b591d96a2b848b73f` (verified by direct computation).
  Interoperable with other MeshCore apps since it's a documented
  algorithm, unlike a custom passphrase scheme would be.
- `mesh::Utils::sha256(hash, hash_len, msg, msg_len)` (`src/Utils.h/.cpp`)
  already used this way elsewhere (`BaseChatMesh::addChannel`).
- **Channel identity is the secret, not the slot index.**
  `BaseChatMesh::findChannelIdx()` (`src/helpers/BaseChatMesh.cpp:904`)
  re-derives `channel_idx` at runtime by `memcmp`-ing `channel.secret`
  against every configured slot — it's how `onChannelMessageRecv` gets its
  `channel_idx` in the first place (`MyMesh.cpp:554`). The slot index is a
  transient lookup result, not a stable identity; storing history keyed by
  index would let messages appear under the wrong channel after a
  clear/replace/reorder. `mesh::GroupChannel::hash` (`src/Mesh.h:9`) is
  only **`PATH_HASH_SIZE` = 1 byte** (`src/MeshCore.h:18`) — a compact
  over-the-air routing hash, far too collision-prone (256 possible values)
  to double as a durable local identity. The correct stable *runtime*
  identity is the 32-byte `channel.secret` itself (`PUB_KEY_SIZE = 32`,
  `src/MeshCore.h:8`) — the same field `findChannelIdx` already compares.
  **Two distinct terms are used throughout this document, and code should
  keep them distinct too**: *channel runtime identity* = raw
  `channel.secret` (used by `findChannelIdx()` and encryption, never
  written to the message-history file); *message-store source key* =
  `sha256(channel.secret)` (used only in `MsgLogKey.source_id`, Part B —
  see that section for why the digest, not the raw secret, is stored).
- Message content today is **not** persisted anywhere:
  - `MyMesh::offline_queue` (`MyMesh.h:63`, `Frame offline_queue[
    OFFLINE_QUEUE_SIZE]`) — RAM-only FIFO of raw wire frames, drained by
    the existing `CMD_SYNC_NEXT_MESSAGE` (`0x0A`) BLE pull command.
    **`OFFLINE_QUEUE_SIZE` is overridden to 256 for this variant**
    (`variants/wio-tracker-l1-promicro/platformio.ini:33,56`), not the
    `MyMesh.h:63` default of 16 — this matters for both capacity planning
    and the duplicate-delivery fix below. Present regardless of
    connection state (`queueMessage()`/`onChannelMessageRecv()` call
    `addToOfflineQueue()` unconditionally — `MyMesh.cpp:456,567`); oldest
    **channel** messages evicted first on overflow (`MyMesh.cpp:218`,
    `addToOfflineQueue`). **A third, structurally distinct call site
    exists**: `onChannelDataRecv()` (`MyMesh.cpp:589-615`,
    `RESP_CODE_CHANNEL_DATA_RECV`) also calls `addToOfflineQueue()`
    unconditionally, carrying binary channel-data-datagram payloads
    (`data_type` u16 + raw bytes up to `MAX_CHANNEL_DATA_LENGTH`) — a
    genuinely different frame shape from the `txt_type`+text messages Part
    B/C are built around, not something the current record format could
    hold without a real redesign. **Explicitly out of scope for this
    pass** (see Part C's scope note) — channel data datagrams remain
    RAM-only/`offline_queue`-only, same as today, not covered by
    persistence or reboot-survival. A dev-namespace feature
    (`DATA_TYPE_DEV`, per `docs/companion_protocol.md`), not the chat-text
    use case this plan targets.
  - `MsgPreviewScreen::unread[]` (`UITask.cpp:772`, 32-slot ring) — the
    handheld's own on-device "recent messages" preview. Also RAM-only.
  - Contacts/Channels themselves (identity/config, not message bodies)
    **are** flash-persisted via `DataStore::saveContacts/saveChannels`
    (LittleFS/CustomLFS, full-file-rewrite pattern, lazy-debounced).
  - `DataStore`'s `getBlobByKey/putBlobByKey` (`adv_blobs` file) looked
    reusable but isn't the right shape: it's a **shared pool of
    `MAX_BLOBRECS` slots total across all keys** (100 on this variant,
    since `EXTRAFS` is defined — corrected from an earlier draft's stale
    "20," which was the fallback value for builds *without* `EXTRAFS`/
    `QSPIFLASH`, not this one; see "Storage sizing" for the full,
    corrected capacity math), global-oldest eviction — built for advert
    dedup, not a per-source ring. Its *technique* (fixed-size records in
    one file, `seek(slot); write(...)` in place) is what we reuse, not
    the structure itself.
  - `MAX_TEXT_LEN = 10 * CIPHER_BLOCK_SIZE = 160` bytes
    (`src/helpers/BaseChatMesh.h:8`, `src/MeshCore.h:14`) — the real,
    enforced cap on message body length (both direct messages and the
    combined `"sender: text"` channel format). Confirmed via
    `BaseChatMesh.cpp`'s `sendMessage()` bounds checks, not just the
    comment.
  - Signed messages carry a 4-byte sender prefix ahead of the text:
    `onSignedMessageRecv()` calls `queueMessage(from, TXT_TYPE_SIGNED_PLAIN,
    pkt, sender_timestamp, sender_prefix, 4, text)` (`MyMesh.cpp:539`),
    and `queueMessage()` writes those `extra`/`extra_len` bytes into the
    frame before the text (`MyMesh.cpp:446-449`). A persisted record must
    carry this too, or a drained signed message won't be byte-identical
    to a live one.
  - **Corrected filesystem-location claim** (an earlier draft got this
    backwards): this variant's build uses a custom linker script,
    `boards/nrf52840_s140_v6_extrafs.ld`
    (`variants/wio-tracker-l1-promicro/platformio.ini:24,48`) — and
    `EXTRAFS` **is** defined here, via `extends = nrf52_base`
    (`variants/wio-tracker-l1-promicro/platformio.ini:2`) which sets
    `-D EXTRAFS=1` (root `platformio.ini:92`). `main.cpp:21-24` then
    constructs `CustomLFS ExtraFS(0xD4000, 0x19000, 128)` — a **second**
    LittleFS-style filesystem region carved out of the same internal
    nRF52840 flash chip (still no external SPI/QSPI chip, that part was
    right — just not "no second partition") — and passes it as `_fsExtra`
    to `DataStore`. `DataStore::_getContactsChannelsFS()` returns
    `_fsExtra` whenever it's non-null (`DataStore.h:54`), so contacts,
    channels, and `adv_blobs` **already live on `ExtraFS`, not
    `InternalFS`**, today. The message-history file, using the same
    `_getContactsChannelsFS()` accessor, will land on `ExtraFS` too —
    correctly, since that's already the established location for this
    class of data, but the plan's earlier prose describing *why* was
    wrong and needs correcting alongside this.
  - **`ExtraFS`'s total size is known exactly, not just "check on
    hardware"**: `0x19000 = 102,400 bytes` (100 KiB) for the *entire*
    partition, shared with contacts, channels, and `adv_blobs`
    (`MAX_BLOBRECS=100` when `EXTRAFS` is defined, per
    `DataStore.cpp:4-8` — **not 20**, an earlier miscalculation in this
    plan; the fallback-to-20 branch only applies when `EXTRAFS`/
    `QSPIFLASH` are *not* defined, which isn't this variant's case). See
    "Storage sizing" below for the exact per-store byte math — the short
    version: contacts + channels + `adv_blobs` **alone** (the three
    *existing* stores, before message history adds anything) already
    reach roughly 72.2 KiB of the 100 KiB partition at their compiled
    maxima (corrected misattribution: an earlier draft attributed the
    combined total *including* the proposed 100-slot history file —
    ≈99,229 bytes ≈ 96.9 KiB — to "the three existing stores alone,"
    which was the wrong subset; the three existing stores by themselves
    are ≈73,920 bytes ≈ 72.2 KiB, and it's *adding* the history file on
    top of that which reaches the ≈96.9 KiB combined total, leaving only
    ≈3.2 KiB of raw margin — the capacity conclusion is unchanged, just
    correctly attributed now), so a preallocated message-history file
    cannot safely be sized from "today's free space" the way earlier
    drafts assumed; it needs a deliberate headroom policy instead.
    `DataStore::getStorageUsedKb()`/`getStorageTotalKb()` already measure
    whichever filesystem
    `_getContactsChannelsFS()` returns (i.e., already `ExtraFS`, not
    `InternalFS`), so they're measuring the right partition — the gap was
    in how the resulting number should be interpreted, not in which
    number was being read.
  - `UITask` currently holds no `DataStore*`/message-store reference
    (`examples/companion_radio/ui-handheld/UITask.h`). History-browsing UI
    needs a narrow read-only facade on `MyMesh` (e.g.
    `getMessagesForSource(key, out[], max)`), not direct `DataStore`
    access from UI code — keeps storage internals out of the UI layer,
    same separation already used for contacts/channels.
  - **`InternalFS` (`_fs`) is tiny — 28 KiB, not an "independent budget"
    large enough to stage anything near a full contacts/adv_blobs
    copy** (critique high-priority #1, a real gap in an earlier round's
    reasoning: it correctly noted `_fs` and `_fsExtra` are separate
    filesystem instances, but never checked `_fs`'s actual size before
    proposing to stage full-size scratch files there). Confirmed directly:
    `InternalFileSystem.cpp:34`, `#define LFS_FLASH_TOTAL_SIZE
    (7*FLASH_NRF52_PAGE_SIZE)`, and `flash_nrf5x.h:30`,
    `#define FLASH_NRF52_PAGE_SIZE 4096` → `7 × 4096 = 28,672` bytes (28
    KiB) total for the *entire* primary filesystem — already shared with
    `/_main.id` (identity) and `/new_prefs`/`/node_prefs` (preferences)
    before any migration/reconciliation/salvage work touches it. A
    contacts scratch file up to ≈53.2 KiB, or an `adv_blobs` scratch up to
    ≈18 KiB sitting *beside* its own already-present ≈18 KiB source file,
    cannot fit here regardless of how the rest of this design is
    sequenced — any recovery design that stages a full-size copy on `_fs`
    is invalid by construction for this variant.
  - **`Adafruit_LittleFS` allows only one open file per filesystem
    instance at a time** — confirmed directly, `Adafruit_LittleFS.h:48`,
    the doc comment on `open()`: "Note that currently only one file can
    be open at a time." This is per-`Adafruit_LittleFS`-instance (each of
    `_fs`/`_fsExtra` has its own `_mutex`/`lfs_t`), which is why the
    *existing* `migrateToSecondaryFS()` code can already hold a source
    (`_fs`) and destination (`_fsExtra`) open simultaneously — different
    instances — but it means **no design in this plan may hold two files
    open on the *same* filesystem instance at once** (e.g. reading a
    primary-FS source while writing a primary-FS scratch file is not
    executable on real hardware, even though a permissive test fake that
    doesn't enforce this could make such a test pass anyway).

## Part A — Hashtag Channels UI

New/changed files: `UITask.cpp` (new screens + menu wiring).

1. **`ChannelListScreen`** (mirrors `ContactListScreen`): iterates
   `idx = 0..MAX_GROUP_CHANNELS-1`, skips `name[0]==0` slots, shows
   populated channel names. **ENTER must map the selected visual row back
   to its actual physical slot index, not assume they're the same** (a
   real bug: `ContactListScreen`'s own list is dense — contacts don't
   currently have holes — but channels can. Deletion via this plan's
   on-device UI is out of scope this pass, but channel deletion already
   exists via the *existing* BLE protocol —
   `CMD_SET_CHANNEL` with an empty name/secret,
   `docs/companion_protocol.md:459-460` — so a device with slots 0, 3,
   and 7 populated and 1/2/4/5/6 empty is a real scenario this screen
   will encounter, not a hypothetical one). Concretely: while iterating
   to build the visible list, track each populated *slot index* alongside
   its visual row position; ENTER passes the tracked slot index (not the
   row ordinal) to `ChannelDetailScreen`. Test: slots 0, 3, and 7
   populated — selecting visual row 1 (the second populated row) must
   open slot 3, not slot 1.
2. **`ChannelDetailScreen`** (mirrors `ContactDetailScreen`, read-only for
   now): name, secret length (128/256-bit), maybe hex of the routing
   hash. (Will later gain a "View messages" entry — see Part D.)
3. **`AddHashtagChannelScreen`** (mirrors `RenameNodeScreen`, but **must
   not reuse `TextFieldWidget`'s default charset as-is** — critique
   high-priority #1, a real interop bug caught before implementation):
   `TextFieldWidget::charset()` (`Widgets.h:291-306`) is not ASCII-only —
   its Polish letters are single-byte custom font codepoints `0x80-0x91`,
   and the source's own comment says explicitly "NOT UTF-8." If
   `AddHashtagChannelScreen` used the same `TextFieldWidget` unmodified, a
   user could select a Polish glyph while typing the hashtag name, and
   this plan's hashing code would `sha256()` those raw private-encoding
   bytes directly — deriving a secret from bytes no other MeshCore client
   would ever produce (a real client hashes the actual UTF-8 channel
   name), and storing a channel `name` that isn't valid UTF-8 for any
   companion app either. **Fix**: give `TextFieldWidget` a charset-mode
   parameter (e.g. `TextFieldWidget(label, buf, bufSize, Charset::ASCII_ONLY)`
   vs. the existing default `Charset::FULL` used by `RenameNodeScreen` and
   kept backward-compatible), and have `AddHashtagChannelScreen`
   explicitly request `ASCII_ONLY` — restricting hashtag entry to
   documented, interoperable ASCII is simpler than converting the custom
   glyph bytes back to UTF-8 after the fact, and matches this plan's own
   stated expectation that hashtag names are plain alnum text. Add a test
   confirming the `ASCII_ONLY` charset contains no byte `>= 0x80`.

   With that fixed, one `TextFieldWidget` for the hashtag name (user types
   e.g. `test`; we always prepend `#` when computing/storing, so the field
   itself doesn't need to fight cursor-position-0 edge cases). Save
   action:
   - Validate first: reject an empty (post-trim) name outright. **Note on
     reachability** (critique lower-priority #2): neither the existing
     charset nor the new `ASCII_ONLY` variant above includes a literal
     `#` character, so a handheld user physically cannot type a leading
     `#` through this screen today — the strip-and-renormalize handling
     below is therefore defensive-only, for a hypothetical future
     programmatic/BLE-set entry point into the same save logic, not a
     case reachable from on-device typing right now. Kept rather than
     removed, since the save logic should be robust to whatever it's
     called with, but described accurately as currently-unreachable
     defense, not a live user-facing behavior. If it does ever become
     reachable: normalize by **stripping all leading `#`s** before
     re-adding exactly one ("strip only one" would be ambiguous — it
     would store `##test` as `#test`, silently reinterpreting a name a
     user might have meant literally as two hashes; stripping all and
     re-adding one is at least a single, predictable rule).
   - `full_name = "#" + trimmed_buffer`. **Reject, don't truncate, if this
     exceeds 31 bytes** (`ChannelDetails::name[32]`, minus the null
     terminator) (critique high-priority #3, first point — this was a
     real interop bug in the previous draft: truncating before hashing
     makes the *locally stored* name and hash input consistent with each
     other, but silently joins the hash of a **different, shorter** name
     than what the user actually typed. Another MeshCore client hashing
     the user's full, un-truncated entry would compute a different secret
     entirely and never see the same channel — "making it internally
     consistent" doesn't fix the external mismatch, it just hides it).
     Show a validation error and leave the channel table unchanged;
     require the user to enter a shorter name instead.
   - `mesh::Utils::sha256(secret, 16, (const uint8_t*)full_name,
     strlen(full_name))` → first 16 bytes.
   - **Duplicate check**: scan existing populated channels first — same
     `name` or same derived secret means "already joined," don't consume
     another slot; show the existing one instead (or a simple "already
     joined" message).
   - Find first empty slot: loop `idx` calling `the_mesh.getChannel(idx,
     tmp)`, first `tmp.name[0]==0` wins (matches
     `docs/companion_protocol.md`'s own "Channel Lifecycle" section).
     **If no empty slot exists** (all `MAX_GROUP_CHANNELS=40` populated —
     previously unspecified, critique design correction #3): show a
     "channels full" result and **do not call** `setChannel()` or
     `saveChannels()` at all, same as the duplicate-check and
     overlong-name rejections above — no partial/silent failure path.
   - Build `ChannelDetails{ name: full_name, channel.secret: {secret[0..15],
     zeros[16..31]} }`, call `the_mesh.setChannel(idx, details)` (derives
     the routing hash correctly for a 16-byte secret — zero-tail triggers
     the 128-bit branch in `BaseChatMesh::setChannel`), then
     `the_mesh.saveChannels()` — this is the **exact same two-call
     sequence `CMD_SET_CHANNEL` already uses** (`MyMesh.cpp:1706-1707`),
     confirmed against source, not a new persistence path.

     **This existing sequence cannot currently report failure, and this
     on-device add flow makes that a direct feature requirement, not a
     pre-existing issue we can ignore** (confirmed:
     `DataStore::saveChannels()` returns `void`; its `openWrite()` helper
     (`DataStore.cpp`'s `openWrite`) **removes the old `/channels2` file
     before opening the new one for writing**, and the write loop simply
     `break`s on a failed `write()` with no signal to the caller —
     `MyMesh::saveChannels()` (`MyMesh.h:203`) just forwards the call,
     also returning `void`). On this plan's own already-established
     near-capacity `ExtraFS` partition, this isn't a theoretical concern:
     a failed rewrite can leave the UI showing "channel added" while
     nothing durable happened, or — worse — leave the *entire previously
     saved channel set* missing or partial, since the old file is deleted
     before the new one is confirmed written.

     **Mandatory fix, exact sequence specified — not "ideal," per a
     correction to this plan's own previous round, which called the
     temp-file protocol "ideal" while leaving the actually-required
     behavior as "preserving the old file... remains optional." That
     doesn't fix the problem: detecting failure after the old file is
     already deleted cannot restore it. Durability has to come from
     never deleting the old file before the new one is confirmed good,
     not from detecting the loss after the fact.**

     `DataStore::saveChannels()`/`MyMesh::saveChannels()` change to
     return `bool`, and the write sequence becomes: write to a temporary
     file (`/channels2.tmp`), checking every `write()`'s return length;
     close it; **reopen and verify by content, mandatorily — not size
     alone** (design correction #1: size-only detects truncation but not
     a full-length wrong write, which is weaker than this fix's own
     data-preservation claim; compare the reopened temp file's bytes
     against the channel data actually intended to be written, exactly);
     only then replace the destination via `Adafruit_LittleFS::rename()`
     (confirmed available on this platform,
     `Adafruit_LittleFS.h:62` — `bool rename(char const*, char const*)`
     — nRF52/STM32-specific, matching the existing `#if defined(NRF52_PLATFORM)
     || defined(STM32_PLATFORM)` conditional pattern already used
     elsewhere in `DataStore.cpp`; other platform branches keep today's
     behavior unchanged, since a portable equivalent for every
     filesystem backend is a larger undertaking than this specific fix
     needs to take on). On any failure at any step (temp write, verify,
     or rename) — the original `/channels2` is never touched, so it's
     never at risk. This reserves extra `ExtraFS` headroom: the old and
     temporary channel files coexist briefly during a save, an
     additional ~2,720 bytes at the 40-channel maximum (`Storage sizing`
     should account for this as part of "peak transactional workspace,"
     not just steady-state totals — see the sizing note further down).

     **This is a shared, portable-scope bug fix, not something gated
     behind `ENABLE_MESSAGE_HISTORY`** — `saveChannels()` is existing
     infrastructure used by every companion-radio variant with
     `MAX_GROUP_CHANNELS` support, and the data-loss risk it carries
     isn't specific to this feature or this board; only the platform
     branch doing the hardening is scoped to nRF52/STM32, matching how
     the surrounding code already branches per-platform. **Build-check
     coverage must include a platform that actually executes this
     hardened branch, not only the ones that don't** (design correction
     #3 — the previous round's "representative build check" named
     ESP32/RP2040, which only proves the *unhardened, unchanged* code
     path still compiles and says nothing about the new nRF52/STM32
     logic itself): keep the ESP32/RP2040 compile check for the
     unhardened branches, and additionally build at least one other
     nRF52/STM32 `ExtraFS`/QSPI-using variant (not just this one) with
     this change, plus run the adapter-backed migration/`saveChannels()`
     test suite (Part E) against that variant's configuration constants
     (its own `MAX_CONTACTS`/`MAX_GROUP_CHANNELS`/`MAX_BLOBRECS`, if
     different from this variant's), so the code that actually runs on
     real devices has test coverage, not just compile coverage.

     **The existing `CMD_SET_CHANNEL` BLE handler must also check the new
     return value, AND roll back its own in-RAM mutation on failure — not
     just the new on-device UI** (a real gap: this plan's previous round
     only required rollback for `AddHashtagChannelScreen`, but
     `CMD_SET_CHANNEL` — `MyMesh.cpp:1700-1710`, currently
     `saveChannels(); writeOKFrame();` unconditionally, and which also
     handles the *deletion* case, empty name/secret — calls
     `setChannel()` first exactly like the new UI does. Without the same
     snapshot-and-restore behavior, this already-shipping BLE path would
     report an error to the phone app while leaving the failed add,
     replacement, or deletion still active in RAM until the next reboot
     silently discards it — reporting failure without actually failing).
     Both callers need the identical snapshot-before/restore-on-failure
     behavior: snapshot the affected `ChannelDetails` slot before calling
     `setChannel()`, and if `saveChannels()` then fails, restore that
     snapshot into the in-RAM slot before returning the error. This
     should be one shared helper both call sites use, not two
     independently-written copies of the same rollback logic. On
     failure, `CMD_SET_CHANNEL` reports an existing `ERR_CODE_...`
     instead of `RESP_CODE_OK`; `AddHashtagChannelScreen` does not show a
     success result.

     **A third, non-feature-facing caller also needs updating, found by
     auditing every `saveChannels()` call site rather than only the two
     already in scope** (design correction #1): the CLI `rebuild` handler
     (`MyMesh.cpp:2035-2045`) calls `_store->formatFileSystem()`, then
     `saveMainIdentity()`/`savePrefs()`/`saveContacts()`/`saveChannels()`
     in sequence, and unconditionally prints `"  > erase and rebuild
     done"` regardless of any of those calls' results. Once
     `saveChannels()` returns `bool`, check it here too and print an
     error instead of claiming success — this path has no in-RAM state to
     roll back (`formatFileSystem()` already wiped it), so it only needs
     the return-value check, not the snapshot/restore helper the other
     two callers use. Audit is by grepping every `saveChannels()` call
     site at implementation time, not by re-deriving the list from this
     document, in case another caller is added before this step lands.

     **Tests, including reboot/power-loss coverage, not just ordinary
     failure injection** (a real gap: fixtures that only check
     `rename()`'s return value don't prove the old file actually survives
     a real interruption): open failure, short write (mid temp-file
     write), reopen-verify failure (reopened temp file's content/size
     doesn't match), and rename/replace failure — each asserting the
     *original* `/channels2` remains present and readable, that no caller
     (`AddHashtagChannelScreen` or `CMD_SET_CHANNEL`) reports success,
     and that the in-RAM channel table is rolled back to its pre-attempt
     state for both callers. Additionally: a stale `/channels2.tmp` left
     over from an interrupted prior attempt — define boot-time
     cleanup/recovery for a leftover temp file (e.g. `DataStore::begin()`
     removes any stale `.tmp` file it finds, since an incomplete temp
     file is never itself the source of truth).

     **Power-loss-during-`rename()` specifically needs a different
     assertion than "must match the pre-attempt table"** (design
     correction #2 — a real bug in the test spec itself: an atomic rename
     interrupted by power loss can legitimately land on either side of
     the commit point, correctly exposing either the complete old file or
     the complete new file depending on exact timing neither this plan
     nor the test can control or predict; asserting it must *always* be
     the old, pre-attempt version would incorrectly fail a run where the
     rename had actually already committed the new file just before power
     was cut — that's not a bug, that's what a correct atomic rename is
     supposed to be able to do). Correct invariant: reconstruct
     `DataStore` post-reboot and assert `/channels2` is **exactly one
     complete, structurally valid version** — never missing, never
     partial, never a mix of old and new bytes — accepting *either* the
     old or the new content as a pass, then separately confirm the in-RAM
     channel table gets correctly rebuilt from whichever version turned
     out to be canonical (not asserted to be a specific one in advance).
4. **Menu wiring**: replace `act_channels` (currently
   `gotoDummyScreen("Channels")`) with a small `ListMenuScreen` (2 items:
   "View all" → `ChannelListScreen`, "Add hashtag channel" →
   `AddHashtagChannelScreen`), same pattern as `contacts_menu`.
5. Charset: no new *characters* are needed — `TextFieldWidget::charset()`
   in `Widgets.h` already has `0-9 - _ .` and the full alphabet, covering
   everything a hashtag name needs (the leading `#` is handled by the
   Save callback, not typed). What **is** needed, per item 3 above, is a
   restricted charset *definition/mode* (`ASCII_ONLY`) that excludes the
   existing Polish glyph codepoints from that same character set — not
   new characters, a narrower selection of the existing ones. (Clarifying
   this explicitly since an earlier draft had this item and item 3
   reading as contradictory — "no new charset entries needed" vs. "needs
   an `ASCII_ONLY` charset mode" — critique lower-priority #2.)
6. **Deletion/replacement semantics are explicitly out of scope for this
   pass** — the add flow only ever claims the first empty slot. Removing
   or reordering channels is a separate future feature; flagging now so
   it isn't silently assumed to already work. **Note, corrected**: an
   earlier draft of this plan claimed future slot compaction would
   invalidate Part B's per-message channel identity linkage — that's
   stale now that Part B keys history by `sha256(channel.secret)` rather
   than slot index (see "Current state" above); the message-store key is
   already slot-independent. Slot stability (`saveChannels()` currently
   writes every slot up to `MAX_GROUP_CHANNELS` regardless of population,
   so index is stable today) may still matter for other reasons — BLE
   client expectations around channel index, saved ordering — just not
   for message-history identity specifically. Worth keeping in mind for
   whichever future deletion design, but it's a different concern than
   originally stated here.
7. **`saveContacts()` has the identical destructive bug `saveChannels()`
   was hardened against, confirmed by reading it directly, and this
   plan's own capacity pressure on `ExtraFS` makes it more likely to
   trigger, not less** (critique high-priority #2, round twenty-one — not
   part of the Channels UI feature itself, but the same class of
   pre-existing bug, found and fixed the same way, and belongs alongside
   `saveChannels()`'s fix rather than as an unrelated afterthought):
   `DataStore::saveContacts()` (`DataStore.cpp:312-342`) calls
   `openWrite(_getContactsChannelsFS(), "/contacts3")`, and `openWrite()`
   (`DataStore.cpp:34-37`) **removes the canonical file first**, then
   opens it for writing. The per-field write loop ignores `write()`'s
   return length except to `break` out early on the *first* failure,
   leaving whatever was already written — the method returns `void`, and
   `MyMesh::loop()` (`MyMesh.cpp:2226-2229`) calls it, then unconditionally
   clears `dirty_contacts_expiry` regardless of outcome, with no retry. A
   short or failed write here doesn't just fail to save a new contact —
   it can destroy the entire previously-durable contacts table, since the
   old file is already gone by the time the new one is confirmed good (or
   not). This is a real, already-shipping bug, not introduced by this
   plan — but this plan's own "Storage sizing" section already
   establishes `ExtraFS` is close to its capacity ceiling, and adding a
   preallocated message-history file on top of that directly increases
   how likely a full contacts rewrite is to hit exactly this failure mode
   in the field.

   **Fix: give `saveContacts()` the identical hardening `saveChannels()`
   already gets** — write to a distinct temp file (`/contacts3.tmp`, not
   `/contacts3.mig.tmp`/`.salvage.tmp`, which are migration's names, not
   this write path's — the same why-they-must-differ reasoning already
   established for those names applies here too), verify by content
   (reopen-and-compare, not `write()`-length-only, same platform-ceiling
   reasoning as everywhere else in this design), gate temp creation with
   `checkCapacity(ExtraFS, expected_temp_size)` so an oversized rewrite
   fails *before* touching the canonical file rather than after, and only
   once verified atomically `rename()` the temp onto `/contacts3`. Change
   the signature to return a **tri-state result — `SAVED`, `IO_ERROR`
   (transient), `NO_SPACE` (persistent capacity exhaustion) — not a
   `bool`** (design correction #1, round twenty-two: a boolean can't tell
   `MyMesh::loop()` which of two very different retry strategies applies,
   and the previous round's fix didn't actually specify one).

   **The naive "just retry, don't clear the dirty flag" retry policy is
   itself broken, confirmed by rereading the actual loop condition**
   (critique high-priority #2, round twenty-two): `MyMesh::loop()`
   (`MyMesh.cpp:2226-2229`) runs `saveContacts()` when
   `millisHasNowPassed(dirty_contacts_expiry)` — once that deadline has
   passed, it stays passed on every subsequent call unless
   `dirty_contacts_expiry` is reassigned to a *new future* value. Simply
   "leaving it set" on failure, as the previous round's fix said, means a
   persistent failure calls `saveContacts()` (and its `checkCapacity()`
   probe) on **every single `loop()` iteration** — filesystem hammering,
   not a bounded defer — and `hasPendingWork()` (`MyMesh.cpp:2251-2253`)
   returns true for as long as `dirty_contacts_expiry != 0`, so this can
   also block the device's own idle/low-power behavior indefinitely (this
   project's own stated top priority). **Fix**: on `IO_ERROR`,
   reschedule to `futureMillis(LAZY_CONTACTS_WRITE_DELAY)` (the existing
   5-second constant already used for ordinary coalescing,
   `MyMesh.cpp:107`) — a fresh future deadline, never the stale elapsed
   one. On `NO_SPACE`, reschedule to a **longer**, separately-named,
   **pinned** constant: `#define CONTACTS_NO_SPACE_RETRY_DELAY 300000`
   (5 minutes, in milliseconds, matching `LAZY_CONTACTS_WRITE_DELAY`'s
   own units and definition style — a fixed value in the plan, not "an
   example, confirmed/revised at implementation time," so loop/backoff
   tests have a deterministic boundary to assert against, per critique
   design correction #2, round twenty-three) **and** set a distinct flag,
   `dirty_contacts_no_space`, separate from `dirty_contacts_expiry`'s
   normal "a write is due soon" meaning. **`hasPendingWork()` excludes
   the `NO_SPACE`-blocked state**: `_mgr->getOutboundTotal() > 0 ||
   (dirty_contacts_expiry != 0 && !dirty_contacts_no_space)` — staying
   non-idle while genuinely full accomplishes nothing (space doesn't
   free itself by the device staying awake) and actively costs power for
   no benefit. **`dirty_contacts_no_space` is cleared in exactly two
   places, stated explicitly** (critique design correction #2's second
   half): (1) on a `SAVED` result — the normal success path already
   clears `dirty_contacts_expiry`, and now also clears
   `dirty_contacts_no_space` alongside it, regardless of which state it
   was previously in; (2) whenever a code path removes a contact
   (shrinking what the next rewrite would need to
   write) clears `dirty_contacts_no_space` and reschedules an immediate
   -ish retry rather than waiting out the long backoff, since that's a
   real, observable signal the required temp size just got smaller.

   **State the product behavior explicitly for the case that genuinely
   can't be made to fit, rather than leaving canonical deletion as the
   silent fallback, and correct what can actually make it fit again** —
   critique high-priority #2's second, separate point, confirmed by
   checking this design's own message-history file description
   elsewhere: it is **preallocated once to a fixed slot count and
   ring-evicted in place** (overwriting existing slots, never growing or
   shrinking the file), so "retry after history eviction runs," an
   earlier draft's claim, is simply wrong — eviction frees zero `ExtraFS`
   blocks, ever. A maximum ≈53.2 KiB contacts file cannot coexist with a
   same-sized temp inside the 100 KiB `ExtraFS` partition once channels,
   `adv_blobs`, and message history are also accounted for — if
   `checkCapacity()` reports `NO_SPACE` for an ordinary contacts rewrite,
   **preserve the old table and reject/defer the update** (the new/
   updated contact is not durably saved this attempt; expose/log that
   in-RAM contact changes are not currently durable, a real,
   user-diagnosable condition, not a silently-swallowed one) — retried
   only via the long backoff above or an actual contact-removal event,
   never claimed to be resolved by anything within this design's own
   control (message-history eviction included) that doesn't actually free
   `ExtraFS` space. This is a real, stated product-level tradeoff — a
   growing contact list can eventually outrun this partition's capacity —
   not a gap left for implementation to improvise a fallback for.

   **Include ordinary contacts-rewrite peak workspace in "Storage
   sizing"** alongside the channel-save and message-history-reinit peaks
   already accounted for there — `/contacts3` + `/contacts3.tmp`
   coexisting briefly at up to ≈106.4 KiB combined at `MAX_CONTACTS` is
   the single largest transient peak this design produces, larger than
   any of the migration/salvage peaks already sized there, and the
   headroom-decision step's hardware measurement must include it.

   **Tests**, matching `saveChannels()`'s own test list: open/short
   -write/verify/rename failure, each asserting the original `/contacts3`
   survives untouched and no caller treats the attempt as successful;
   power-loss-during-`rename()` accepting either the complete old or
   complete new file (never partial/missing); a stale `/contacts3.tmp`
   boot-cleanup regression; a `checkCapacity()` `NO_SPACE` fixture at
   `MAX_CONTACTS` confirming the reject/defer product behavior rather than
   a destructive fallback; and an `IO_ERROR`-during-capacity-check
   fixture. **A repeated-loop fixture, critique's explicit ask, round
   twenty-two**: force `NO_SPACE` (or `IO_ERROR`) on repeated
   `saveContacts()` attempts across many simulated `loop()` iterations —
   assert `dirty_contacts_expiry` is re-armed to a fresh future value each
   time, never left at an already-elapsed timestamp (the actual mechanism
   of the hot-loop bug this round found), that `saveContacts()`/
   `checkCapacity()` are not called on every iteration, and that
   `hasPendingWork()` returns `false` once `NO_SPACE` is active (even
   though a save is still logically pending) so the device isn't held
   artificially non-idle by an unresolvable condition.

## Part B — Durable per-source message history

New/changed files: `DataStore.h`/`.cpp`.

This is **display/browsing history**, kept after a phone sync, evicted
only by the per-source-cap-of-20 / global-cap ring policy below — never
erased just because a phone downloaded it. Part C layers pending-BLE-sync
tracking on top without touching this eviction policy.

**Scope decision, made explicit (critique high-priority #3)**: this
persists **received** messages only — `queueMessage()` (incoming direct)
and `onChannelMessageRecv()` (incoming channel). It does **not** persist
outgoing sends (`CMD_SEND_TXT_MSG`/`CMD_SEND_CHANNEL_TXT_MSG`,
`MyMesh.cpp:1071,1117`), so this is **received-message history**, not a
two-way conversation log — the UI (Part D) should be labeled and
understood accordingly (e.g. "Received messages," not "Conversation" or
"Chat"). This matches the original ask (standalone browsing of what
others sent while disconnected) without doubling the wiring surface into
the outgoing-send command handlers too. Persisting sent messages as well
is a reasonable future extension, explicitly out of scope for this pass —
flagged the same way channel deletion and channel-data-datagrams already
are.

**Record** (253 bytes exactly, field-by-field:
`1+4+1+1+1+8+32+4+1+1+1+1+4+32+1+160 = 253` — see "Storage sizing" below
for why the slot *count* isn't finalized yet, even though the per-record
size now is):
```
version     u8      record format is only "valid" once this is written last
                     during appendMessage() — see torn-write note below
crc32       u32     CRC32 over IMMUTABLE fields only — type through text
                     (everything below this line in the list) — deliberately
                     EXCLUDES version, crc32 itself, and flags. See "Why
                     flags is excluded from crc32" below: this is the fix
                     for a real bug an earlier draft had (checksum covered
                     flags, so clearing PENDING_SYNC invalidated the
                     checksum on every single delivered record).
flags       u8      bit0 = PENDING_SYNC (see Part C) — actively used, not
                     reserved, and NOT covered by crc32 (see above) —
                     clearPendingSync() is a plain one-byte mutation with
                     no checksum recomputation needed. KNOWN_FLAGS =
                     PENDING_SYNC (0x01). **Policy: reject, don't mask**
                     (resolving a contradiction between two earlier
                     descriptions of this field — one said unknown bits
                     are masked/treated as noise, one said unknown bits
                     "fail the masking policy" and are rejected; only one
                     can be true. Rejecting is the chosen, consistent
                     policy: require `(flags & ~KNOWN_FLAGS) == 0` —
                     any unknown high bit set means the record is treated
                     as not present, same as a CRC/semantic-validation
                     failure, not silently masked off and trusted anyway.
                     Safer for a versioned local format — an unknown flag
                     bit might mean a future version's real state that
                     this code doesn't understand yet, which masking
                     would silently discard rather than surface — and
                     easier to test than "accept but ignore"). Accepted
                     residual risk, stated explicitly rather than glossed
                     over: corruption of bit 0 itself (the one bit that
                     IS meaningful, and that this reject policy can't
                     protect since a flipped known bit is still a valid
                     `flags` byte) can still flip a record between
                     "pending" and "not pending" incorrectly, causing a
                     duplicate delivery or a missed one — consistent
                     with, not beyond, this design's existing
                     best-effort delivery guarantee (Part C's "Net
                     effect" section).
type        u8      0 = channel, 1 = contact
reserved0   u8      padding, zeroed (see "Canonicalize unused bytes" below)
record_id   u64     monotonic local sequence number, 1-based (0 = "no record") —
                     u64, not u32: see "record_id width" below
source_id   u8[32]  contact: full pub_key; channel: sha256(channel.secret) — see below
timestamp   u32
path_len    u8      as captured at receipt (pkt->isRouteFlood() ? pkt->path_len : 0xFF)
txt_type    u8      TXT_TYPE_PLAIN / TXT_TYPE_SIGNED_PLAIN / TXT_TYPE_CLI_DATA
snr         i8      (int8_t)(pkt->getSNR() * 4), same encoding queueMessage() already uses
extra_len   u8      0, or 4 for TXT_TYPE_SIGNED_PLAIN's sender_prefix
extra       u8[4]   signed-message sender prefix; zeroed when unused (not
                     merely "unused," actively zeroed — see "Canonicalize
                     unused bytes" below)
origin      char[32] contact display name, or channel name; unused tail
                     zeroed, not left as stale bytes from a prior occupant
text_len    u8      explicit length — do not rely on NUL termination
                     (brittle for CLI data / any non-plain-text payload).
                     Must never exceed MAX_TEXT_LEN=160 — enforce/assert
                     this at the point text is written into the record,
                     not just rely on the field being wide enough to hold
                     it; if this store is ever reused for a payload class
                     larger than 160 bytes, text_len (u8, max 255) and
                     text[160] both become format limits that need
                     revisiting together.
text        char[160]  unused tail (beyond text_len) zeroed, same reasoning
                       as origin above
```

**Why `flags` is excluded from `crc32`** (critique high-priority #1 — a
real bug in the prior draft, not a style preference): the checksum
previously covered "every other byte in the record," which included
`flags`. `clearPendingSync()` legitimately mutates only `flags` (one
byte, `PENDING_SYNC` bit) — recomputing and rewriting a checksum that
covered `flags` on every single clear would need its own torn-write
protocol (a second multi-field update racing the exact same power-loss
window this design exists to guard against), and forgetting to do so
means **every successfully delivered-and-cleared record silently fails
checksum validation from that point on** — removing it from both
`getVisibleMessagePage()` (so browsing history
loses it) and the boot `record_id` max-scan (corrupting id continuity).
Excluding `flags`
from the checksum
entirely means `clearPendingSync()` stays exactly what it should be: a
single, independent one-byte write, with no torn-write story of its own
to get wrong. Content integrity (was this record's actual message data
fully and correctly written) and delivery-state integrity (has this been
synced yet) are different concerns and shouldn't share one fragile
checksum.

**Why CRC32, not the 1-byte XOR from the previous draft** (critique
high-priority #2): XOR is a weak discriminator — it misses every
even-numbered set of matching bit flips, and can accept a mixture of old
and new field bytes whenever their XOR deltas happen to cancel (roughly
1-in-256 accidental-acceptance odds, not meaningfully better than no
check at all for a field whose entire job is catching partial writes).
CRC32 costs 3 more bytes/record than the 1-byte XOR did — negligible
against a ~253-byte record in a ~100-slot file. `version = 0`
first/last-write ordering remains the commit marker (Part B's torn-write
section, unchanged); the CRC32 additionally verifies the committed
payload is internally self-consistent, which a marker byte alone cannot.

**Implementation source, pinned exactly** (critique design correction
#1): this variant's `lib_deps` does not currently include a CRC32
library — `bakercp/CRC32` is only pulled in by the e290/e213 (E-ink)
display variants elsewhere in this repo, not `wio-tracker-l1-promicro` or
`env:native`. Rather than add an external Arduino-flavored dependency to
two more build environments (and risk `env:native`'s host build not
having an equivalent), **use a small local implementation shared by both
firmware and native tests** — a standard bitwise or table-based CRC32
routine is a few lines, needs no Arduino-specific API, and guarantees the
exact same code (not just the same "CRC32" name) runs in both places,
which matters because CRC32 has multiple incompatible variants depending
on polynomial/reflection/init/final-XOR choices. **Use the standard
CRC-32/ISO-HDLC parameters** (the common "zlib/PKZIP" CRC32: polynomial
`0xEDB88320` reflected, initial value `0xFFFFFFFF`, final XOR
`0xFFFFFFFF`) and pin them with the standard check-value fixture:
CRC32 of the ASCII bytes `"123456789"` must equal `0xCBF43926`. Add this
exact fixture as a native test so firmware and test code can never
silently disagree about which CRC32 variant is in use.

Read/write this record **field-by-field** (like `DataStore::loadContacts`/
`saveContacts` already do, e.g. `DataStore.cpp:282-339`), not via a raw
`sizeof(struct)`/`memcpy` of a C++ struct — struct padding is
compiler/target-dependent and the file format shouldn't depend on it.

**Why `source_id` is 32 bytes for both types, not an 8-byte prefix**: the
v1 plan used an 8-byte pubkey prefix for contacts and a 1-byte channel
index for channels. Both were flagged: an 8-byte prefix collision would
silently merge two different contacts' histories (low probability, bad
failure mode); a channel index is actively unstable (see "Channel
identity" above). Using a full 32-byte identity for both removes the
collision risk entirely.

**Why channels use `sha256(channel.secret)`, not the raw secret
itself**: storing the raw 32-byte `channel.secret` in every message
record repeats the channel's actual private key material across up to 20
records per channel — redundant (it's already in `/channels2`) and an
unnecessary increase in the raw secret's footprint on flash. A SHA-256
digest of the secret has the same collision-resistance for identity
purposes without duplicating the key itself. At drain/lookup time,
compute `sha256(channel.secret)` for each configured channel slot
on-the-fly and compare — cheap, and only done on the (rare) lookup path,
not the hot receive path. Contacts use the raw `pub_key` unchanged — a
public key isn't a secret, no analogous concern.

**CLI data (`TXT_TYPE_CLI_DATA`) is stored uniformly, filtered by the
storage API itself, not at the UI layer** (corrected — an earlier draft
said `MessageHistoryScreen` filters CLI records at render time; that was
the source of a real bug fixed this round, see Part B's revised
eviction/API design — filtering now happens inside
`getVisibleMessagePage()` before indexing, not after). The existing live
path deliberately hides CLI data from on-device display (`should_display`
check, `MyMesh.cpp:464-468`), but it still needs correct reboot-survival/
redelivery like any other message type. Rather than a second store, all
`txt_type`s go through the same `appendMessage()`/pending-sync mechanism;
`getVisibleMessagePage()` is the one place that excludes
`txt_type == TXT_TYPE_CLI_DATA` from what it counts/returns, so protocol/
control payloads never show up looking like chat messages, and never
consume a visible index either.

**Why `record_id`**: timestamps can be zero, repeated, or affected by
clock adjustment, so they're fine for *display ordering* but not for
safely targeting a specific slot for deletion/update. `record_id` is a
monotonically increasing local counter — the drain path (Part C) uses it
to verify "is this still the same logical record I scanned earlier"
before acting on a file position, protecting against a slot being evicted
and reused by an unrelated `appendMessage()` between the scan and the
update.

**`record_id` counter must be monotonic across reboots, not just within a
session** (else a fresh counter starting back at 1 after restart could
collide with a still-live `record_id` already on flash from before the
reboot, corrupting `clearPendingSync()`'s targeting). No separate counter
file: at boot, `DataStore` does one scan of the message-history file
(already a fixed ~100-record file, cheap) to find the current maximum
`record_id` present, and resumes the in-RAM counter from `max + 1`. If
the file is empty (fresh device), start at 1 (0 stays reserved as the
"no record" sentinel).

**Explicit store-state gating, so a transient header-read failure can't
produce colliding ids** (critique high-priority #3 — a real gap: the
file-header policy above already says a transient I/O failure should
*not* trigger destructive reinitialization and should be retried later,
but hadn't defined what happens to `appendMessage()` calls *in the
meantime*, when the max-`record_id` scan hasn't actually completed yet).
`DataStore` tracks an explicit message-history store state:
- `UNINITIALIZED` — startup, before header validation has even been
  attempted.
- `READY` — header validation **and** the boot-time max-`record_id` scan
  have both completed successfully. Only in this state do
  `appendMessage()`, `getVisibleMessagePage()`,
  and the pending scans (`getOldestPendingAfter()`) operate against real
  data.
- `UNAVAILABLE` — header validation or the max-id scan failed (transient
  I/O, not a confirmed-incompatible header, which reinitializes instead
  per the file-header policy). While `UNAVAILABLE`, `appendMessage()`
  returns `false` immediately — never assigns or writes a `record_id` —
  so the existing "append failed, proceed with `record_id = 0`" live-path
  fallback (already specified in Part C's step 1) is exactly what
  happens, and no id can ever be assigned before the scan that would
  detect a collision with it has actually run.

  **Retry is one mechanical entry point, not a vague future hook**
  (critique design correction #3 — "a later retry may transition..." was
  describing an outcome without defining what causes it, which isn't
  actually implementable as stated): every public `DataStore`
  message-history operation (`appendMessage`, `getVisibleMessagePage`,
  `clearPendingSync`, `getOldestPendingAfter`)
  calls a shared `ensureMessageStoreReady()` first. This function:
  - Returns immediately if already `READY`.
  - If `UNAVAILABLE`, retries the header-read + max-id-scan sequence, but
    **only if at least N milliseconds have passed since the last attempt**
    (a simple backoff — e.g. retry at most once per 30 seconds of runtime,
    exact interval not critical, just needs to exist so a broken
    filesystem doesn't get hammered with retries on every single received
    message). Transitions to `READY` only if both steps succeed together
    in this attempt; otherwise stays `UNAVAILABLE` and the caller proceeds
    with the existing failure-path behavior for that operation (e.g.
    `appendMessage()` returning `false`).
  - `UNINITIALIZED → READY`/`UNAVAILABLE` happens once, from
    `DataStore::begin()`, via the same header-read + max-id-scan sequence
    called through this same function (not a separate code path) — one
    implementation of "try to get ready," called from both startup and
    every later retry attempt.

  **Runtime failures after `READY` — which ones drop back to
  `UNAVAILABLE`, defined explicitly** (a real gap: the state model above
  only covered startup/header/max-scan failures, not what happens if a
  store that's already `READY` hits a write failure *during* normal
  operation — e.g. a short `appendMessage()` write, a failed
  `clearPendingSync()` byte write, or a failed page read). Two classes,
  handled differently:
  - **Operation-local failures** — a single `appendMessage()`'s write
    returns short, or a single `clearPendingSync()`/read fails — do
    **not** change the store state. The store stays `READY`; that one
    operation reports failure to its own caller (matching the
    already-specified per-operation failure behavior: `appendMessage()`
    returns `false` and the live path falls back to `record_id = 0`;
    `clearPendingSync()` returning `false` leaves `PENDING_SYNC` set per
    its documented policy). A single bad write doesn't imply the whole
    file or filesystem is now unusable.
  - **Store-invalidating failures** — the underlying file/filesystem
    itself becomes inaccessible (e.g. the file handle can't be
    (re)opened at all, not just one read/write call failing) — drop the
    store from `READY` back to `UNAVAILABLE`. Any subsequent transition
    back to `READY` **must rerun the full header validation and max-id
    scan** via `ensureMessageStoreReady()` (never resume assigning
    `record_id`s from wherever the in-RAM counter happened to be when
    the store went `UNAVAILABLE` — the file may have changed or been
    reinitialized in the interim, so trusting stale in-RAM state would
    reintroduce exactly the id-collision risk this whole gating mechanism
    exists to prevent).
  - The dividing line is "can I still talk to the file at all" vs. "this
    one read/write call didn't work" — implementation should pick a
    concrete signal for the former (e.g. the open/seek call itself
    failing, not just a short read/write) and document it at the code
    level, since the exact platform-level signal wasn't investigated as
    part of this plan.

**`record_id` width is `uint64_t`, not `uint32_t` (revised)**: an earlier
draft of this plan proposed a `u32` counter with a "wrap = reset and
resume from 1" policy. That was unsafe as specified, caught by a further
critique round: it collided with the "`record_id = 0` is a reserved
sentinel, never assigned" invariant in places, and — more importantly —
`getOldestPendingAfter(after_id)`'s delivery ordering is numeric
`record_id > after_id`; immediately after a wrap, fresh low ids (1, 2,
3...) and still-present pre-wrap high ids (near `UINT32_MAX`) could
briefly coexist in the ~100-slot ring, and numeric ordering would then
put the *newer* low-numbered records ahead of the *older* high-numbered
ones — corrupting FIFO delivery order exactly during the transition
window, not a purely theoretical concern. Rather than build a
compaction/re-id migration routine to handle a state that should never
happen, **the counter is simply `uint64_t`**: at one `appendMessage()`
per message received, wrapping would take longer than the device's
physical lifetime by many orders of magnitude, so the problem is avoided
outright instead of handled. Costs 4 extra bytes/record over the earlier
`u32` estimate (reflected in "Storage sizing" below, 253 bytes total once
the `crc32` field further below is also accounted for) — a trivial price
for deleting an entire class of edge case.

**Torn-write protection in `appendMessage()`** (a write to a fixed slot
isn't atomic — power loss mid-write must not produce a record that reads
back as valid-but-garbled, corrupting the boot-time max-`record_id` scan
or the `PENDING_SYNC` scan).

**Platform limitation, stated honestly rather than assumed away**
(critique high-priority #1): `Adafruit_LittleFS::File::flush()` and
`::close()` both return `void`
(`framework-arduinoadafruitnrf52/libraries/Adafruit_LittleFS/src/Adafruit_LittleFS_File.h`,
checked directly) — there is **no way to detect a sync/durability failure
at this API layer** on this platform. `write()` does return the number of
bytes actually written (`size_t`), which the existing codebase already
checks (`DataStore.cpp`'s `loadContacts`/`saveContacts` pattern,
`file.write(...) == expected_len`) — that's the ceiling of what's
detectable here: a short `write()` is visible, a `flush()`/`close()` that
silently fails to commit to physical flash is not. Given that ceiling,
`appendMessage()`'s "success" can only mean "every `write()` call for this
record returned its full expected length," not "guaranteed physically
durable" — stated explicitly so callers/tests don't assume a stronger
guarantee than the platform can actually provide.

**Given that limitation, the record adds a `crc32` field** covering
immutable content only (never `flags` — see the record format above for
why) as a second, independent signal beyond `version` — not because it
can detect a `flush()` failure (nothing can, on this API), but because it
catches the more common real-world case: `write()` reporting full success
while the underlying buffer/cache hasn't actually reached physical flash
yet, and a *subsequent* write (the next phase) does land — leaving
`version` valid but the CRC-covered fields inconsistent with what was
actually intended. Both boot-scans (below) reject a record whose stored
`crc32` doesn't match a fresh CRC32 of its immutable fields, in addition
to checking `version`.

**Three explicit write phases per `appendMessage()` call** (checked at
each phase — verify `write()`'s return length before proceeding to the
next phase; do not assume success from a lack of visible error):
1. Write `version = 0` (invalidates the slot immediately, whether it was
   empty or held an old record — see below for why this matters for the
   overwrite case specifically), then `flush()`. Verify the `write()`
   call(s) in this phase returned their full expected length.
2. Write every other field — `crc32` (computed over the *final* immutable
   field values: `type`, `record_id`, `source_id`, `timestamp`, ...,
   `text`), `flags` (initial value, `PENDING_SYNC` set for a new
   append — see below for why later flag changes don't repeat this
   phase), `type`, `record_id`, `source_id`, and all remaining fields
   through `text` — then `flush()`. Verify write lengths.
3. Write the real `version` value **last**, then `flush()`/`close()`.
   Verify the write length. `appendMessage()` reports success only after
   phase 3's `write()` call itself reports full length — which, per the
   platform limitation above, is the strongest signal actually available,
   not an absolute durability guarantee.

**Why phase 1 (invalidate first) matters for the overwrite/eviction case
specifically, not just the fresh-empty-slot case**: a fresh slot is
already zeroed (`version == 0` already means "not present," matching the
`adv_blobs` pre-allocation pattern) — writing `version` last alone would
be sufficient there. But overwriting an *existing* record starts from a
slot holding a valid old `version`; skipping straight to phase 2 would
leave a window where a torn write shows that old, valid-looking `version`
next to a mix of old and new field bytes — genuinely corrupt-but-trusted
data, not cleanly "absent." Invalidating first (phase 1) makes both cases
behave identically: the slot only ever reads as "present" once every
field behind it, including the final `version`, is confirmed written.

**`clearPendingSync()` never touches phases 1-3 or `crc32`** — because
`flags` is deliberately outside CRC coverage, clearing `PENDING_SYNC` is
a standalone single-byte `write()` against an already-fully-committed
record, with no ordering relationship to the three phases above and no
recomputation needed. This is the whole point of excluding `flags` from
the checksum: the one mutation this design performs routinely (on every
successful delivery) stays maximally simple and cannot itself introduce a
new torn-write hazard.

**All record readers** — the `record_id` max-finding scan at boot,
`getOldestPendingAfter()`, and `getVisibleMessagePage()` (Part D's
browsing path) — **must share the same decode-and-validate routine**,
not separate ones (applying validity checks only to the delivery-path
scans would let a corrupted record still render in the UI even though
it's correctly excluded from delivery; consistently worded as "all
record readers" here, not "both boot-scans," since there are now three
readers, not two). This shared routine treats any record whose `version`
is `0` **or** whose `crc32` doesn't match a fresh CRC32 of its immutable
fields as **not present** (skip it, don't parse its other fields as
data) — so a torn write from a power-loss mid-append is simply invisible
on next boot rather than corrupt-but-trusted. This does mean a torn
write silently drops that one message rather than recovering it —
acceptable, since the alternative (the app receiving a garbled message
body) is worse.

**CRC/version validity is necessary but not sufficient — the shared
routine must also validate semantic bounds, after CRC passes and before
any record is exposed to a caller** (a real gap: a record can have a
perfectly valid CRC — i.e., it was faithfully written and faithfully
read back — while still containing a value that's out of range for what
the rest of the code expects, e.g. a corrupted `text_len` byte that
happens to still checksum correctly, or simply a bug elsewhere that wrote
an invalid value in the first place. Part D's bounded-scratch-copy fix
for `translateUTF8ToBlocks()` specifically assumes `text_len <= 160`; a
malformed length that passes CRC would recreate the exact over-read that
fix exists to prevent). After CRC verification, reject any record where:
- `type` is not `0` (channel) or `1` (contact).
- `txt_type` is not one of `TXT_TYPE_PLAIN`/`TXT_TYPE_SIGNED_PLAIN`/
  `TXT_TYPE_CLI_DATA`.
- `text_len > 160`.
- `extra_len` is not exactly `4` when `txt_type == TXT_TYPE_SIGNED_PLAIN`,
  or not exactly `0` otherwise.
- `(flags & ~KNOWN_FLAGS) != 0` — any unknown flag bit set (reject, per
  the policy established above; not masked-and-accepted).

Treat a semantically-invalid-but-CRC-valid record the same as a
CRC-invalid one: not present, skip it, don't parse it as data — this can
only happen from a bug or from CRC's inherent (small but nonzero) chance
of accepting corrupted data, and the response should be identical either
way. **Add fixtures with a deliberately recomputed *valid* CRC over
otherwise-invalid field values** (e.g. `text_len = 200` with a correctly
recalculated CRC covering that value) specifically to prove this
validation is independent of, and doesn't rely on, corruption detection
catching it first.

**A read/seek/open failure while fetching a known, in-bounds slot is a
different thing from a CRC/semantic-invalid record, and must not be
collapsed into the same "not present" outcome** — a real distinction
missing from the description above. "Not present" (CRC/version/semantic
rejection) means *the file was read successfully and its content is
invalid*; an I/O failure means *the file couldn't be read at all this
time*, which is the same "transient vs. confirmed" split already
established for the file-header check. Concretely: a short read, a
failed `seek()`, or a failed `open()` while fetching a slot that
exact-file-size validation (already performed at header-check time)
confirmed is within the file's real bounds is an **operation error**, not
"absent." This distinction must propagate through all three readers:
- **Boot-time max-`record_id` scan**: an I/O error partway through
  aborts the scan as a failure (feeds into `ensureMessageStoreReady()`'s
  existing `UNAVAILABLE` path), it does not silently treat unread slots
  as "no record found there."
- **`getVisibleMessagePage()`**: an I/O error returns `false` (already
  specified — "false if the store isn't READY **or** given invalid
  arguments" should be read as also covering an I/O failure encountered
  during this specific call, not only a store-level not-`READY` state),
  distinct from a successful scan that simply finds `text_len`-many
  visible records.
- **`getOldestPendingAfter()`**: an I/O error returns `PendingScanResult::ERROR`
  (the tri-state result added above exists precisely for this), never
  `NONE`.

Only a slot genuinely beyond the file's validated size (which shouldn't
occur given the exact-size check at header-validation time, but is the
one case where "there's nothing here" is actually a correct, non-error
conclusion) may be treated as "no record," not any other read failure.

**Hardware test requirement, corrected expected-result matrix** (critique
high-priority #1 for the requirement, high-priority #4 for a real error
in the previous draft's expected results — "absent in every case,
including after phase 3" was simply wrong: phase 3 completing is the
success path, not a failure to detect). The hardware-only test list
(Part E) must actually power-cycle the device at each point below and
confirm:
- **Power loss during/after phase 1**: slot reads back as absent
  (`version == 0`, matching a genuinely empty slot).
- **Power loss during/after phase 2** (before phase 3's `version` write
  lands): slot reads back as absent — `version` is still `0` from phase
  1, so the (possibly partially-written) other fields are correctly never
  parsed as data.
- **Phase 3 completes successfully**: the slot must contain the **exact
  new record, present and `crc32`-valid** — this is the normal success
  path, not a failure case, and must not be confused with the two
  power-loss cases above. Under the acknowledged unobservable-flush-
  failure scenario (the platform limitation noted above), an *absent*
  result here would be tolerable (data loss, not corruption) — but a
  valid-looking *mixed* old/new record must never occur, and this test
  is what confirms that.
This is exactly the class of bug that can't be caught by native/host
tests, since it depends on real flash/power behavior this platform's API
can't fully observe in software.

**`clearPendingSync()` targeting, defense-in-depth**: with `record_id`
now `uint64_t` (practically never reused), the "could clear the wrong
record after id reuse" risk from the wrap scenario is gone. Still worth
implementing defensively rather than trusting id-uniqueness alone:
`clearPendingSync(record_id)` should re-read the slot it finds and verify
the stored `record_id` still matches before mutating `flags`, not clear
based on a stale cached `file_pos`/assumption alone — cheap (one extra
field comparison already available from the scan that located the slot)
and removes any dependency on "ids are never reused" being perfectly true
forever.

**`clearPendingSync()`'s own success meaning, same platform caveat as
above** (critique lower-priority #2): its `bool` return means "the
`write()` call to clear the flag byte returned its full expected length,"
not "durably synced to physical flash" — `flush()`/`close()` return
`void` on this platform, so that stronger guarantee isn't observable here
either. A reboot immediately after a reported-successful clear could, in
principle, still find the old flag value if the write hadn't physically
landed — accepted consequence of the same platform ceiling described in
the torn-write section, not a gap specific to this one call.

**File-level format header**: a per-record `version` byte only lets a
reader reject an *individual* unknown/corrupt record — it doesn't help if
a *future* firmware update changes the record's byte stride entirely
(e.g. a wider `text` field). Scanning by the old fixed stride would
misinterpret the new layout entirely, not just reject one record. Add a
small fixed header at the start of the message-history file itself:
`magic (u32) + file_format_version (u8) + record_size (u16) + slot_count
(u16)`, written once when the file is first created. **All multi-byte
header and record fields are native little-endian** (this file is only
ever read by the firmware that wrote it — same architecture, nRF52840/ARM
Cortex-M4 — so this is a stated convention, not a portability
requirement; write raw native integers field-by-field, no manual
byte-swapping needed or wanted).

**File-creation sequence, byte-exact** (critique design correction #4 —
"preallocate slots first, then write the header" was ambiguous, since the
9-byte header (`magic(4)+file_format_version(1)+record_size(2)+
slot_count(2)`) occupies the *start* of the file, the same place
"writing the header" would naturally target; the previous wording didn't
say how "slots first" and "header at offset 0" fit together). Mechanical
sequence for creating a fresh file:
1. Create/truncate the file.
2. Write 9 zero placeholder bytes (the header's own footprint, all-zero
   — a zero `magic` is guaranteed to never match the real magic constant,
   so this placeholder itself is correctly seen as "invalid header" by
   anything that reads it before step 5 completes).
3. Append `slot_count * record_size` zero bytes (the actual message
   slots — this is the `checkAdvBlobFile()`-style pre-allocation loop,
   just starting at offset 9 instead of offset 0).
4. `flush()`.
5. Seek to offset 0, write the **real** header (`magic`,
   `file_format_version`, `record_size`, `slot_count`), `flush()`,
   `close()`.
6. Only after step 5 completes does `ensureMessageStoreReady()` (above)
   consider this file creation attempt successful and eligible to
   transition toward `READY` (subject to the max-id scan also succeeding,
   trivially finding no records in a freshly-zeroed file).

At `DataStore::begin()`/`ensureMessageStoreReady()`, validate not just
the header fields but also the **total file size**
(`header_size + slot_count * record_size`) — a file whose header looks
valid but whose actual size is short (e.g. power loss during step 3,
before the real header from step 5 was ever written — though note the
zero-magic placeholder from step 2 already makes this case
indistinguishable from "no valid header yet" even without a size check;
the size check specifically catches power loss *during* step 5's own
write, which could in principle leave a valid-looking header with a
short file behind it) must be treated the same as a confirmed-
incompatible header: reinitialize (re-run this same 6-step sequence),
don't attempt to scan past the actual end of the file. **Add power-loss
tests during initial file creation specifically** (interrupting at each
of steps 2/3/5), not only during record overwrite (Part B's existing
three-phase torn-write tests) — creation and overwrite are different
code paths with different failure windows.

**Also test the likelier real failure on this near-full partition:
`ENOSPC`, not just power loss** — given "Storage sizing" already
establishes `ExtraFS` is close to its capacity ceiling, the more probable
real-world failure during file creation is running out of space partway
through step 3's slot preallocation, not a power interruption. Test:
placeholder header (step 2) writes succeed, but slot preallocation (step
3) fails partway through due to insufficient space. Expected behavior:
the file must remain invalid (never reaches step 5's real header write,
so it's correctly still unusable per the existing validity rules); the
message-history store state becomes `UNAVAILABLE`, not `READY`; existing
contacts/channels/`adv_blobs` data must remain untouched (this failure
must not cascade into corrupting or deleting unrelated, already-working
data); and `ensureMessageStoreReady()`'s backoff (already specified
above) must prevent this from retrying on every single render/message —
confirm the retry interval is actually respected under repeated failure,
not just present in the code.

**Message-history initialization must run *after* the existing
`migrateToSecondaryFS()` call, not before**: `DataStore::begin()`
currently runs, in order, `checkAdvBlobFile()` then
`migrateToSecondaryFS()` (confirmed directly, `DataStore.cpp:49-51`) —
the latter moves any pre-existing contacts/channels/`adv_blobs` data from
the primary filesystem onto `ExtraFS` on a device upgrading from an older
build. If the new message-history file's creation/
`ensureMessageStoreReady()` sequence ran *before* that migration, it
could consume `ExtraFS` space that the migration then needs, causing
existing (and more important) contact/channel data to fail to migrate.
The message-history init call must be added to `DataStore::begin()`
**after** the existing `migrateToSecondaryFS()` call.

**This ordering alone does not make the upgrade path actually safe —
the existing migration routine itself has real, pre-existing gaps that
this plan cannot claim to have fixed just by scheduling around them**
(critique high-priority #2, found by direct inspection of
`migrateToSecondaryFS()`, `DataStore.cpp:415-436`):

- **`checkAdvBlobFile()` already breaks `adv_blobs` migration today,
  unconditionally, before this plan changes anything.** `checkAdvBlobFile()`
  runs *first* in `DataStore::begin()` and creates `/adv_blobs` on
  whatever `_getContactsChannelsFS()` returns — `ExtraFS`, on this
  variant — if it doesn't already exist. `migrateToSecondaryFS()`'s own
  adv_blobs migration is gated on
  `if (!_fsExtra->exists("/adv_blobs"))` — but by the time it runs,
  `checkAdvBlobFile()` has already created an empty one, so that
  condition is always false and any *old* advert data sitting on the
  primary filesystem is silently never migrated. This is a real bug in
  the existing codebase, not something introduced by this plan — but it
  means "adv_blobs migrates safely today" was never true to begin with.
- **Contact/channel migration doesn't verify success before deleting the
  source.** The copy loops (`DataStore.cpp:438-453` for contacts,
  similarly for channels) ignore `write()`'s return value entirely, and
  `_fs->remove(...)` (deleting the primary/source file) runs
  unconditionally after the copy attempt, regardless of whether every
  byte actually landed on the destination. On a full or failing
  `ExtraFS`, a partial destination copy can replace the only good source
  copy — a real risk given this plan's own finding that `ExtraFS` is
  already close to its capacity ceiling (see "Storage sizing").
- **`migrateToSecondaryFS()` has two more destructive branches this
  plan's redesign has never addressed — `/_main.id` and `/new_prefs`,
  migrated in the *opposite* direction (`ExtraFS` back to `_fs`, for
  devices that were once tested with `ExtraFS` enabled)** (critique
  high-priority #3, round twenty-one — found by rereading the *entire*
  function again, the same discipline that already caught the trailing
  unconditional-cleanup block for the other three stores): confirmed at
  `DataStore.cpp:472-503`, these two branches delete any existing primary
  -side file first (`if (_fs->exists(...)) _fs->remove(...)`), copy with
  the same ignored-`write()`-return-value pattern already fixed for
  contacts/channels/`adv_blobs`, and then unconditionally
  `_fsExtra->remove(...)` the `ExtraFS` source regardless of whether the
  copy actually succeeded. The trailing "remove files from where they
  should not be anymore" block (`DataStore.cpp:515-519`) — the same block
  this plan's redesign already strips of its role for the other three
  stores — **also** unconditionally re-removes `/_main.id`/`/new_prefs`
  from `ExtraFS`, the identical redundant-and-unconditional pattern
  already identified and fixed there, just never extended to these two
  files. Identity (`/_main.id` — the device's cryptographic keypair) is
  at least as valuable as any of the three stores this plan's redesign
  already protects, arguably more so: losing it is losing the node's
  identity outright, not degraded/salvageable data.

**Consequence for this plan's claims**: simply scheduling message-history
init after `migrateToSecondaryFS()` prevents the *new* file from making
migration worse, but it does **not** establish that migration completes
successfully — that guarantee doesn't currently exist in the codebase
this plan builds on.

**Third rewrite of this section — the previous two rounds' fixes were each
independently broken in ways a careful re-check now closes.** Rather than
patch again, this is a from-scratch design covering everything found so
far in one place. Three confirmed problems with the round-12 version,
verified directly against source before this rewrite:

1. **A second, unconditional cleanup block undoes the per-branch
   verify-before-remove fix.** `migrateToSecondaryFS()` (full function
   read end-to-end this round, not just the three copy branches) has a
   trailing block, *after* the three copy branches, doing `if
   (_fs->exists("/adv_blobs")) _fs->remove("/adv_blobs");` and the same
   for `/contacts3`/`/channels2` (`DataStore.cpp:505-514`, comment: "remove
   files from where they should not be anymore"). This runs regardless of
   what the earlier branches decided — even a correctly-hardened
   verify-then-remove in the per-branch logic gets overridden moments
   later by this block deleting the source anyway.
2. **The `adv_blobs` copy loop is hardcoded to 20 records, not
   `MAX_BLOBRECS`.** `while (count < 20 && ...)` (`DataStore.cpp:427`) —
   a literal `20`, not the `MAX_BLOBRECS` macro (100 on this variant).
   Moving migration to run before `checkAdvBlobFile()` (needed to fix the
   ordering bug below) means the destination file now exists after
   migration — so `checkAdvBlobFile()`'s own `if (!file.exists())`
   preallocation guard skips filling the remaining 80 slots, permanently
   truncating the store to 20 records even though the rest of the
   codebase assumes `MAX_BLOBRECS=100`.
3. **Matching `write()` byte counts doesn't prove durability, and this
   plan already knows that — it just didn't apply the lesson here.**
   `Adafruit_LittleFS::File::close()` calls `lfs_file_close()` and
   discards its return value (confirmed,
   `Adafruit_LittleFS_File.cpp:321-344`) — the exact same platform
   limitation already established and honestly stated for the
   message-history torn-write protocol (`flush()`/`close()` return
   `void`). A run of full-length `write()` returns can still be followed
   by an undetectable sync/close failure. The previous round explicitly
   called close/reopen verification "unnecessary" for migration
   specifically — inconsistent with how this same document treats the
   identical platform ceiling everywhere else.

**Fourth rewrite — a fourth round of critique found the third rewrite's
five-state model was itself broken in four ways simultaneously**: it
described whole-device states when migration is actually independent
per store (contacts/channels/adv_blobs can each be in a different
situation at once); the "trust existing destination" bootstrap case
required "present and populated," which can't distinguish a legitimately
*empty* contacts/channels store from an incomplete one; state 5 deleted
a possibly-good existing destination *before* confirming its replacement
worked, risking losing access to previously-working data for that boot
if the retry itself then failed; and the "primary source is more
trustworthy" assumption behind that same state directly contradicted
this section's own reasoning elsewhere (a downgrade-then-reupgrade could
leave the *destination* holding newer data than a stale source). Fixing
all four surfaced a simpler design than trying to patch the five-state
model further: **resolve each store independently, and never delete an
existing destination until its replacement is verified** — which turns
out to make most of the state enumeration unnecessary rather than harder.

**Per-store resolution (contacts, channels, adv_blobs each run this
independently)**:

1. **If a destination already exists for this store, validate it** — not
   by comparing to a source (which may not exist, may be stale, or may
   legitimately differ, per the downgrade case) but by checking the
   destination's own shape and content are internally consistent, via
   **one shared destination validator per store type, combining a cheap
   structural pre-check with a mandatory semantic scan** (critique
   high-priority #1, this round — a real, serious gap found by tracing
   actual read paths, not a hypothetical: a size-and-count-valid
   contacts/channels file can still contain a corrupted `out_path_len` or
   a `name` with no `NUL`, and nothing in the previous round's design
   ever checked for that on this — the trusted, fast — path. Confirmed
   directly: `DataStore::loadContacts()` (`DataStore.cpp:281-307`) reads
   `out_path_len` straight into `ContactInfo` with no bound check at all,
   and `BaseChatMesh::sendAckTo()` (`BaseChatMesh.cpp:41-54`) then passes
   that same unvalidated `dest.out_path_len` to `sendDirect()` alongside
   the fixed 64-byte `dest.out_path` buffer — a corrupted `out_path_len >
   64` is a real out-of-bounds read on an already-shipping code path this
   design would otherwise leave undefended on its own "trusted" branch.
   The previous round's semantic validator existed but was only wired
   into salvage and branch 2's source check — never into this branch,
   the one that actually decides whether a file gets trusted and loaded
   in the common case, and never into the marker precondition's
   "cheap" recheck either, which only ever repeated the structural half.
   The plan's own "semantically-invalid-but-structurally-valid salvage
   rejection" fixture was consequently unreachable — a right-sized,
   semantically-corrupt file was never routed to salvage at all, since
   branch 1 declared it valid first**):
   1. **Cheap structural pre-check, unchanged from before** — still runs
      first, still O(1)/metadata-only, no record-level I/O: contacts/
      channels must be an exact multiple of their per-record size
      (152/68 bytes respectively — an empty, zero-record file, exact
      multiple of zero records, is a legitimate pass, correctly
      distinguishing "legitimately empty" from "wrong size") and no more
      than `MAX_CONTACTS`/`MAX_GROUP_CHANNELS` records (350/40 on this
      variant); `adv_blobs` must be **exactly** `MAX_BLOBRECS *
      sizeof(BlobRec)`. If this fails, the destination is invalid — no
      need to read any record content at all.
   2. **Mandatory semantic scan, new this round, only for contacts/
      channels** (`adv_blobs`'s structural check is already exact-size
      -exact and its own reconciliation applies the shared `BlobRec`
      validator per record on every read regardless, so it doesn't need
      a separate destination-level semantic pass here) — if the
      structural pre-check passes, stream through every record once
      (read-only, no writes) applying the same per-record semantic
      validator design correction #1 already specifies for salvage:
      contact `out_path_len == OUT_PATH_UNKNOWN || <= MAX_PATH_SIZE` and
      `name[32]` contains a `NUL`; channel `name[32]` contains a `NUL`
      (empty name valid). **Any single record failing either check makes
      the whole destination invalid** — falls through to branch 3's
      invalid-destination handling exactly like a structurally-invalid
      file, not a special case.
   3. **This changes what "cheap" means for this check, and that's
      accepted, not overlooked**: the marker precondition's per-boot
      re-validation (below) now does a real read-only scan instead of an
      O(1) size/count check, which is real I/O cost on every boot — but
      it's still a bounded, read-only, no-file-creation pass, categorically
      cheaper than the migrate/reconcile/salvage work it's meant to gate,
      and it's the only way to actually catch the bug this fix exists
      for. **None of these formats carry a checksum, so this validator is
      still a sanity/safety check, not proof of historical correctness —
      state that limitation rather than treating "passes structural and
      semantic checks" as "definitely uncorrupted."**

   **If, and only if, this store's destination passes both the structural
   pre-check and (for contacts/channels) the semantic scan: this store is
   done** for contacts/channels —
   trust it, don't touch it as far as its own content goes — this single
   rule is what replaces states 1, 2, and the "destination" half of state
   5 all at once, with no separate bootstrap/trust-existing special case
   needed: an old-firmware-migrated device's destination passes this same
   structural check today, just like a freshly-migrated one would.

   **A leftover primary source next to an already-valid destination must
   be removed in the same boot that confirms the destination, not left
   "opportunistically cleaned up," which never actually converges**
   (critique high-priority #1, this round — a real contradiction between
   two parts of this same design: the marker precondition above
   invalidates the fast path on *any* boot where a primary legacy file is
   found, but this branch's earlier wording explicitly allowed a leftover
   source to sit indefinitely once its destination was already trusted.
   The combination means a device that reaches "valid destination,
   never-cleaned-up leftover source" for contacts or channels invalidates
   its marker and re-runs full per-store resolution on *every single
   boot forever*, since branch 1 keeps re-confirming the same valid
   destination without ever removing the source that keeps triggering the
   precondition check — this is a real, reachable state, not a
   hypothetical: it's exactly what happens after a normal downgrade/
   re-upgrade, or after a power loss between a successful destination
   `rename()` and source cleanup on the ordinary migration path below).
   **Fix: once this store's destination is confirmed structurally valid,
   remove any coexisting primary source in the same boot**, matching the
   post-commit cleanup `adv_blobs` reconciliation already does above —
   this is simpler than teaching the marker precondition to distinguish
   "an intentionally-retained source" from "a source that just
   reappeared," and it makes every boot after the first successful one
   converge to a stable, fast-path-eligible state instead of repeating
   migration work indefinitely. **This removal doesn't need to validate
   or read the source first** (unlike branch 2's migrate-from-source path
   below) — the destination is already confirmed good and this store's
   resolution isn't using the source's content at all, so deleting it is
   purely discarding a now-redundant file, not making any trust decision
   about its content.

   **The removal itself can fail, and that failure must be observable,
   not silently treated as "this store is done" — via an explicit result
   type, not the informal "valid/done/available" vocabulary used so far**
   (design correction #3, two rounds back, formalized by design
   correction #1, this round: an earlier draft only said failed removal
   is "coherent" without giving it a mechanical contract, and later prose
   kept using "resolved," "done," and "available" interchangeably for
   what are actually different conditions). Each store's resolution
   returns:
   ```cpp
   struct StoreResolution {
     bool destination_usable;  // this store's data can be read now
     bool cleanup_pending;     // a redundant source still needs removing
     bool error;               // resolution itself failed (e.g. I/O)
   };
   ```
   `Adafruit_LittleFS::remove()` returns `bool` (`Adafruit_LittleFS.h:59`)
   and this design must not discard that result: if `_fs->remove(source)`
   fails, return `{destination_usable: true, cleanup_pending: true, error:
   false}` — this store's *destination* is still valid and usable, so
   message-history readiness (which requires `destination_usable` true
   for all three stores) is unaffected, but `/migration_complete` creation
   additionally requires `cleanup_pending` false and no legacy source
   paths remaining for **every** store, so the marker correctly stays
   unwritten/stale until cleanup actually succeeds. **On the next boot,
   the full structural-plus-semantic destination validator must still
   re-run before retrying the removal — cleanup is not retried in
   isolation, skipping revalidation** (correcting an earlier draft's
   claim that removal alone could be retried "without re-running the full
   structural validation," which contradicts this same round's other fix
   requiring the marker precondition to always re-validate every boot
   regardless): the retry is simply "revalidate (cheap relative to
   migrate/reconcile/salvage, as already established), and if still
   valid, attempt the removal again" — not a separate, narrower code path
   that skips validation as an optimization. Test both outcomes
   independently: message history operates normally while
   `cleanup_pending` is true, and the marker stays absent/stale (with a
   correctly-still-unresolved-for-marker-purposes result) until removal
   succeeds. This applies identically to every other place this design
   removes a source after a confirmed-good destination — `adv_blobs`
   reconciliation's post-`rename()` source
   removal, and branch 2's post-migration source removal below — not
   just this branch.

   **`adv_blobs` needs one more step before "structurally valid ⇒ done"
   is safe, because that rule alone reproduces a real, already-existing
   bug** (critique high-priority #1, found by direct inspection,
   `DataStore.cpp:56,58`): `checkAdvBlobFile()` still runs *before*
   `migrateToSecondaryFS()` in `DataStore::begin()`, and unconditionally
   creates a fully-preallocated, all-zero `MAX_BLOBRECS`-record
   `/adv_blobs` on `_getContactsChannelsFS()` (`ExtraFS`) the first time
   one doesn't exist there — which is exactly the "no destination yet"
   situation on any device still carrying real advert data on the
   primary filesystem. That freshly-created file is structurally valid
   by every check above (right size, right record count), so
   "structurally valid destination ⇒ trust it, done" would silently
   accept the empty file and never look at the real data sitting in the
   primary-filesystem source — the exact bug the critique flagged, not a
   hypothetical. **Fix: when `adv_blobs`'s destination is structurally
   valid AND a primary-filesystem `/adv_blobs` source also exists,
   reconcile the two before declaring the store done**, rather than
   trusting the destination outright the way contacts/channels do.

   **One shared validator, used everywhere a `BlobRec` is read** (design
   correction #1 — reconciliation, `getBlobByKey()`, and tests must not
   drift into separate notions of "valid record"): a record is used and
   valid only if its 7-byte `key` is not all-zero **and** its `len` falls
   within the same range `putBlobByKey()` already enforces at write time
   (`DataStore.cpp:541`: `len >= PUB_KEY_SIZE+4+SIGNATURE_SIZE && len <=
   MAX_ADVERT_PKT_LEN`). A record failing either check is corrupt —
   treated as absent, never entered into the merge, never returned by a
   read.

   **Merge with an explicit, bounded-output rule** (critique
   high-priority #2 — the previous round said all one-sided keys are kept
   *and* the result stays exactly `MAX_BLOBRECS` records, which cannot
   both be true once the destination and source between them can hold up
   to 200 unique valid keys against 100 destination slots):
   1. Collect every *valid* record (per the shared validator above) from
      the destination (up to `MAX_BLOBRECS` slots) and the source (up to
      `MAX_BLOBRECS` records — the source may itself be a
      `MAX_BLOBRECS`-sized file from older firmware, not necessarily the
      legacy 20-record shape); invalid records are dropped, not merged.
   2. **Collapse duplicate keys, within each side and across both
      sides, by the same rule**: newer `BlobRec::timestamp` wins.
      **Explicit tie-break, since timestamps are not guaranteed unique or
      nonzero** (critique high-priority #2 — `ArduinoHelpers.h:12`'s
      `getCurrentTime()` returns `base_time + accumulator/1000`, which is
      `0`-valued before the clock has ever been synced, so an equal-or-
      zero timestamp on both sides is a real, reachable case, not an
      edge case the previous round was entitled to assume away): on an
      exact timestamp tie, prefer the **destination**'s record over the
      source's (arbitrary but deterministic and stated once, applied
      identically everywhere this merge runs, including in tests).
   3. **Bound the output**: after dedup, if more than `MAX_BLOBRECS`
      unique valid records remain, keep the newest `MAX_BLOBRECS` by
      `timestamp` and discard the rest (oldest evicted first; ties at the
      eviction boundary broken by the same destination-over-source rule,
      then by ascending `key` bytes if still tied, for full
      determinism). This is the plan's only advert-eviction rule that can
      fire during reconciliation — it never fires during ordinary
      `putBlobByKey()` operation, which has no merge step.
   4. Zero-pad any remaining unused slots up to exactly `MAX_BLOBRECS`
      records in the output.

   **Bounded in-RAM construction — no `_fs`-side scratch file at all**
   (critique high-priority #1 and #2, both against the previous round's
   design here: (1) `_fs` is only 28 KiB total — confirmed above — and
   the source alone (up to ≈18 KiB) already lives there, so a same-size
   `_fs`-side scratch file cannot coexist beside it, contradicting the
   previous round's "independent budget" framing, which never checked
   `_fs`'s actual size; (2) `Adafruit_LittleFS` allows only one open file
   per filesystem instance — confirmed above — so reading the `_fs`
   source while writing an `_fs` scratch file, as the previous round
   specified, cannot execute on real hardware regardless of capacity).
   The fix removes the need for any `_fs`-side file at all, by using the
   merge's own natural bound (`MAX_BLOBRECS` records, ≈18 KiB) as a fixed
   -size in-RAM working set instead of a temp file — this is also
   exactly the "streaming/bounded-memory selection algorithm... measure
   and approve the exact static/stack allocation" design correction #2
   asked for:
   1. **Allocation choice, decided now, not left as "static or stack" —
      critique high-priority #4, previous round: those are materially
      different on an embedded target, and an earlier draft's phrasing
      permitted either while only promising a later measurement, which
      doesn't prevent a stack overflow that happens before that
      measurement ever runs.** Use a **static** (file/namespace-scope, or
      a `static` local inside the reconciliation function) `MAX_BLOBRECS`
      -record table, not a stack-allocated automatic array — this
      reconciliation path already runs synchronously within
      `DataStore::begin()`/boot-time resolution, on whichever task's stack
      that is (identify and record that task's configured stack size as
      part of this step, e.g. the main/setup task on this variant, not
      assumed), and a ≈18 KiB automatic object on top of that call
      path's existing local-variable usage is a real stack-overflow risk
      this plan should not gamble on rather than simply not taking. A
      heap allocation is explicitly **not** chosen here: it would need its
      own defined out-of-memory failure path (this plan's per-store
      resolution already has no story for "allocation failed," and adding
      one is more design surface for a fixed-size, always-the-same-size
      allocation that a static table avoids needing at all).

      **Choosing static instead of stack does not by itself make this
      allocation free across every build that compiles it, and the
      previous round's "per-variant gate" was not actually a gate on
      anything — it only asked for RAM maps of variants that happened to
      get *tested*, with no threshold number and no consequence for a
      variant nobody tested yet** (critique high-priority #3, this round —
      migration hardening is shared, portable-scope, and *not* gated
      behind `ENABLE_MESSAGE_HISTORY`, meaning a static
      `MAX_BLOBRECS`-record table would land in the *same source change*
      compiled by every `NRF52_PLATFORM`/`STM32_PLATFORM` `ExtraFS`/QSPI
      companion-radio variant simultaneously — there is no mechanism by
      which an untested variant is protected just because this plan's
      prose says "gate," and the repository has dozens of such variants
      (confirmed: 35 companion-radio variants extend `nrf52_base`, which
      unconditionally sets `-D EXTRAFS=1` for all of them,
      `platformio.ini:80-95`), not a small enumerable set this plan has
      actually examined the RAM budgets of).

      **Fix: this static table is not compiled for the shared
      `NRF52_PLATFORM`/`STM32_PLATFORM` branch at all — it is compiled
      only for an explicit build-flag-gated allow-list, starting with
      exactly one entry.** Introduce a separate flag (e.g.
      `ENABLE_ADVERT_RECONCILIATION`), defined *only* in
      `wio-tracker-l1-promicro`'s environments — the only variant whose
      RAM this plan has actually measured (nRF52840, 256 KiB, confirmed
      above) — alongside `env:native_history`, matching the same
      opt-in-by-name discipline `ENABLE_MESSAGE_HISTORY` itself already
      uses. Every other `NRF52_PLATFORM`/`STM32_PLATFORM` `ExtraFS`/QSPI
      variant, with the flag undefined, keeps `adv_blobs`'s **current**
      behavior unchanged — including the known
      `checkAdvBlobFile()`-runs-first ordering bug this section's own
      reconciliation logic exists to fix. **This is a real, explicit,
      accepted scope reduction, not resolved further by this plan**: the
      `adv_blobs` migration-ordering bug remains unfixed on every variant
      not on this allow-list until each is individually reviewed — with
      its own RAM map collected and checked against a stated minimum free
      -RAM margin — and explicitly added.

      **The acceptance threshold itself, pinned to a number now rather
      than left as "a stated minimum" with no stated value** (design
      correction #2, this round): require at least **32 KiB of free RAM
      headroom**, measured on real target hardware, after every other
      static/steady-state allocation this build already carries (the
      contacts table, `offline_queue`, the record-ID parallel array, BLE
      stack buffers, and this table itself) — a concrete planning figure
      (roughly an eighth of this variant's 256 KiB), to be confirmed or
      revised by the actual measurement this plan's implementation order
      already requires before enabling the flag, not treated as
      self-evidently satisfied by a successful link. **A native/host
      build (`env:native_history`) is explicitly exempt from serving as
      evidence for this threshold** — the development machine's RAM is
      not the embedded target's, and a native build proves the
      reconciliation *logic* is correct, nothing about whether 18 KiB of
      permanent static RAM fits on real hardware; only a measurement on
      the actual `wio-tracker-l1-promicro` board counts toward this gate.
      This narrower flag applies only
      to the static-table-dependent piece (`adv_blobs` reconciliation);
      every other shared hardening fix in this section (`saveChannels()`,
      contacts/channels branch 1/2/3, `getBlobByKey()`, the CRC32 utility,
      `checkCapacity()`) has no comparable large fixed RAM cost and
      remains on the broader `NRF52_PLATFORM`/`STM32_PLATFORM` scope as
      already decided — this carve-out is deliberately as narrow as the
      actual RAM concern, not a wholesale retreat from "shared, portable
      -scope."

      **Build-matrix consequence, named explicitly rather than left as
      "representative"**: the cross-platform build check for this
      section's *non*-`adv_blobs`-reconciliation hardening still needs at
      least one other real `NRF52_PLATFORM`/`STM32_PLATFORM` `ExtraFS`/
      QSPI variant (e.g. `rak4631` or `t-echo`, both confirmed nRF52840
      -based, `platformio.ini` board field) with `ENABLE_ADVERT_
      RECONCILIATION` left **undefined**, confirming it compiles unchanged
      and does **not** pick up the static table — this is now a
      meaningful assertion (the flag actually gates code presence) rather
      than "builds successfully" against code every variant compiles
      regardless. **This same build must also positively confirm the
      explicitly-accepted legacy `adv_blobs` behavior is unchanged, not
      merely that the build succeeds** (design correction #2, this round
      — a regression fixture reproducing the known
      `checkAdvBlobFile()`-runs-first ordering bug on this
      flag-undefined build, asserting it still behaves exactly as today,
      confirms this plan's scope reduction is what actually shipped, not
      an accidental partial fix). Extending the allow-list to a second
      variant in the future requires, as its own explicit step: that
      variant's RAM map collected on real hardware, compared against the
      same 32 KiB minimum margin used for this variant, and the flag
      added only after that check passes — not inferred from "it's the
      same chip family," "it linked," or a native-build measurement.

      **Reentrancy, stated explicitly rather than assumed** (design
      correction #2, this round): this static table is safe only because
      `DataStore::begin()` runs once, synchronously, during single
      -threaded boot, before any other code path can call into
      `DataStore`'s blob-read/write methods — state this as an explicit
      invariant, not an implicit assumption: reconciliation must clear the
      table before each use (never trust leftover contents from a
      previous, unrelated call), and no later public API on `DataStore`
      may re-enter this same reconciliation path concurrently with an
      ordinary `getBlobByKey()`/`putBlobByKey()` call — if a future retry
      path (e.g. a manual "retry migration" CLI/BLE command) is ever
      added, it must serialize against ordinary blob reads/writes via the
      same lock/single-task discipline the rest of `DataStore` already
      uses, not assume the boot-time-only invariant still holds. Record
      the exact static allocation size and location in the target RAM map
      before implementation proceeds to receive-path integration (the
      later step that adds live traffic on top of this), alongside the
      contacts table/offline-queue/record-ID-array allocations this plan
      already accounts for elsewhere — not deferred to "measure later" —
      and include it in **steady-state** RAM accounting specifically
      (critique high-priority #2's explicit point: static storage is
      never released after migration finishes, so it is not a transient
      cost the way the temp files elsewhere in this section are).
   2. Open the `ExtraFS` destination (read-only), load its up-to-
      `MAX_BLOBRECS` valid records (per the shared validator) into the
      static table above. Close the destination file — `ExtraFS` now has
      zero files open.
   3. Open the `_fs` source (read-only) — `_fs` now has exactly one file
      open, satisfying the one-open-file rule. Stream through its records
      one at a time (a single `BlobRec`'s worth of RAM, ≈180 bytes, not
      the whole file): for each valid record (per the shared validator),
      apply the merge rule directly against the in-RAM table — if its key
      already has an entry, apply the newest-wins/tie-break rule in
      place; if its key is new and the table has a free slot, insert it;
      if its key is new and the table is full (already holds
      `MAX_BLOBRECS` distinct keys), compare against the table's current
      *oldest* entry and evict-and-replace only if the incoming record is
      newer (standard bounded top-`MAX_BLOBRECS` streaming selection —
      the in-RAM table is never larger than `MAX_BLOBRECS` records at any
      point, so peak RAM usage for this whole operation is that one fixed
      table, not the ≈36 KiB "up to 200 records" an earlier draft's
      unbounded design implied). Close the source when the stream ends —
      `_fs` now has zero files open. **The primary source is not deleted
      yet** — it is untouched at this point, addressing design correction
      #3's request to retain the source until final verification wherever
      physically possible, which — unlike an earlier draft's design — is
      now actually possible, since no `_fs`-side scratch file is ever
      created to conflict with it.
   4. Open `/adv_blobs.mig.tmp` on `ExtraFS` (write) — `_fs` still has
      zero files open, so this doesn't violate anything; `ExtraFS` now has
      one file open (the still-valid original destination was already
      closed in step 2 and is not reopened here, so `ExtraFS` never has
      two files open at once either). Write the in-RAM table's contents,
      zero-padded to exactly `MAX_BLOBRECS` records, and close.
   5. Reopen `/adv_blobs.mig.tmp` and verify by content against the in-RAM
      table (still held from step 3 — verification doesn't need to
      re-read the source or destination). Close.
   6. **Only once verified: atomically `rename()` `/adv_blobs.mig.tmp`
      onto `/adv_blobs` *first*, and only then remove the primary source
      from `_fs`** (critique high-priority #3, this round — a previous
      draft of this step reversed the order, removing the source before
      the rename, which contradicts this design's own "source retained
      until final verification" contract stated elsewhere and needlessly
      accepts data loss on an interruption between the two steps, for no
      capacity or one-open-file reason: the source is on a different
      filesystem instance from both the temp and the destination, and
      every file involved is already closed by this point, so there is no
      constraint forcing this specific order — only the choice of which
      order is safer, and commit-then-remove is strictly safer than
      remove-then-commit).
   7. **This entire sequence runs to completion or fails within a single
      boot's execution — there is no cross-boot-resumable intermediate
      state to recognize**, unlike an earlier draft's `_fs`-side-scratch
      design (critique high-priority #3's concern about an unrecognizable
      "verified scratch" after reboot does not apply here, because there
      is no persisted scratch to recognize: the working set lives in RAM
      for the duration of one boot's attempt, and the only filesystem
      artifact created, `/adv_blobs.mig.tmp`, is verified and renamed (or
      abandoned and cleaned up) before that same attempt ends). If
      interrupted at any point through step 5: both the source and the
      original destination are untouched, so a retry on a later boot
      starts over from step 2 with no special-casing (step 1's static
      allocation is compile-time, not part of any interruption window).
      **If interrupted during or after step 6's `rename()` but before the
      source removal completes**: the destination is now either the old
      or the new
      version (rename is atomic — lands on exactly one side of the
      commit, never a mix) and the source may still be present. If the
      source is still present, the next boot's branch 1 check finds
      "valid destination, source also present" and simply re-runs this
      same reconciliation sequence — redundant if the rename had already
      committed (merging an already-reconciled destination against the
      same source again is idempotent: every source record either already
      lost the merge decision, in which case nothing changes, or is
      identical to what's already in the destination) but never lossy,
      and the source is only ever actually removed once a completed
      `rename()` is confirmed on some boot. **No source-only merged
      record can be lost to an interruption anywhere in this sequence** —
      the source is never removed until after a verified replacement is
      already durably installed as the canonical destination, closing the
      gap a previous draft of this section left open.
   - Peak `ExtraFS` usage is the existing destination (step 2, then
     closed but not yet deleted) plus the new temp (steps 4-5) — both
     present briefly, ≈36 KiB combined at `MAX_BLOBRECS`, comfortably
     within the 100 KiB `ExtraFS` partition (unlike contacts at its own
     compiled maximum — see the salvage design below, which needs
     different handling for exactly this reason). Peak `_fs` usage is
     just the still-present source (≈18 KiB, unchanged throughout) — no
     `_fs`-side file is ever created by this store's reconciliation.
   - If no primary source exists, there is nothing to reconcile — a
     structurally-valid `adv_blobs` destination with no source is trusted
     immediately, same as contacts/channels.
2. **Else (no destination, or it failed structural validation — treated
   identically, since a structurally-broken destination is not
   meaningfully different from "no destination" for this logic): if a
   primary source exists, migrate it** — copy source → a temporary
   destination-adjacent file at a name **distinct per store and distinct
   from `saveChannels()`'s own runtime temp file** (design correction #2
   — `/adv_blobs.mig.tmp`, `/contacts3.mig.tmp`, `/channels2.mig.tmp`;
   deliberately not reusing `/channels2.tmp`, which `saveChannels()`
   already uses for its own unrelated replace-on-save temp file, since
   sharing a name would make a leftover temp file after a crash ambiguous
   between "an interrupted migration" and "an interrupted channel save,"
   which need different recovery reasoning), verify the temp file
   **mandatorily by content, not just size** (design correction #1:
   size-only detects truncation but not a full-length wrong write —
   contacts/channels compare the temp file's bytes against the source's
   bytes exactly; `adv_blobs` compares the copied-record prefix against
   the source's records exactly, and independently verifies every
   zero-padded appended record actually reads back as zero, rejecting a
   source whose size isn't a whole `BlobRec` count or exceeds
   `MAX_BLOBRECS` rather than silently truncating it and removing the
   source anyway) — then, only once verified, atomically replace the
   destination via `Adafruit_LittleFS::rename()` (same primitive/
   discipline already required for `saveChannels()`), and **only then**
   remove the primary source. **When it fits**, the existing destination
   (if any existed but failed structural validation) is never explicitly
   deleted first — the `rename()` replaces it atomically, so there's no
   window where this store has neither a valid destination nor a
   fallback.

   **Capacity check before allocating the temp, matching the salvage
   branch's precondition, and using a single units-correct helper shared
   by every capacity gate in this design** (critique high-priority #1,
   previous round, and high-priority #3, this round — the previous
   round's formula was dimensionally wrong: it compared
   `existing_destination_size + expected_temp_size` against `ExtraFS`'s
   *free* space, but free space is already `total − used`, and the
   existing destination is already counted inside `used` — adding its
   size again on the requirement side double-counts it, making the check
   needlessly strict enough to reject transactions that would actually
   fit, and drive them into the destructive delete-first fallback
   unnecessarily; a genuinely correct capacity gate needs only ask
   whether the *new* allocation fits in what's *currently* free, since
   the existing destination's space is neither growing nor shrinking by
   sitting there unchanged): define one small helper — but **specified as
   a tri-state, fail-closed, block-based primitive, not a boolean over
   the existing lossy KiB API** (critique high-priority #2, this round —
   confirmed directly: `_getLfsUsedBlockCount()`
   (`DataStore.cpp:92-100`) returns `0` when `lfs_traverse()` fails, and
   `getStorageUsedKb()` (`DataStore.cpp:103-119`) then reports that as
   zero blocks *used* — i.e. an indeterminate filesystem silently reports
   as *maximally free*, the exact opposite of fail-closed, on a helper a
   destructive migration/salvage gate would otherwise trust; separately,
   `getStorageUsedKb()`/`getStorageTotalKb()` are hardcoded to
   `_getContactsChannelsFS()` — always `ExtraFS` on this variant — so they
   cannot measure `_fs`'s free space at all, contradicting an earlier
   draft's "`getStorageUsedKb()`-style query against `_fs`" phrasing,
   which doesn't actually exist as a callable option):

   ```cpp
   enum class CapacityResult { FITS, NO_SPACE, IO_ERROR };
   CapacityResult checkCapacity(FILESYSTEM* fs, size_t neededBytes);
   ```

   Implemented by calling `lfs_traverse()` directly against `fs->_getFS()`
   (not through `getStorageUsedKb()`/`getStorageTotalKb()`, which are too
   lossy — KiB-rounded and single-filesystem-only — to serve as a
   transaction primitive) and reading `block_size`/`block_count` from that
   same filesystem's own `lfs_config`, so it works for **either** `_fs` or
   `ExtraFS`, not just whichever one the existing public API happens to
   default to: if `lfs_traverse()` itself fails, return `IO_ERROR`
   immediately — never fall through to treating the traversal failure as
   "zero used, maximally free," the exact bug in the existing helper this
   fix exists to not repeat. Otherwise round `neededBytes` up to
   `block_size` granularity, add a safety margin of **exactly one block**
   — not "at least one," which is itself ambiguous for a boundary test
   (design correction #3, round twenty-one: an implementation "rule"
   stated as a minimum, not an exact value, doesn't actually tell a
   fit-boundary test what number to construct against) — matching the "at
   least one erase-block's worth of safety margin" language already used
   in "Storage sizing," now made the actual, exact implementation of that
   phrase (one block, defined as a named constant reused by every
   `checkCapacity()` call site, not restated or re-chosen per caller), and
   compare against `(total_blocks − used_blocks) * block_size`: return
   `FITS` or `NO_SPACE` accordingly. **Every caller must fail closed on
   `IO_ERROR`**: it is not the same as a confirmed `NO_SPACE` and must
   never trigger a destructive fallback (deleting an invalid destination,
   declining salvage into a reinit) — it means "couldn't determine
   capacity this attempt," so the store stays unresolved for this boot,
   same as the marker precondition's own transient-I/O-error handling
   above, and retries later.

   Reuse this one primitive at every capacity-gated site in this design:
   `saveChannels()`'s temp-file creation, this branch's temp-file check,
   `adv_blobs` reconciliation's `ExtraFS`-side temp (in practice rarely
   binding, given its small fixed size, but checked by the same helper
   for consistency rather than assumed), and the contacts/channels
   salvage precondition below (`_fs` free space vs. the salvage output's
   bound, already using the same shape of check, now unified under the
   same helper and updated to include the manifest/temp-write overhead
   already required there — each caller states its own per-operation
   metadata overhead as part of `neededBytes`, not folded into a single
   hardcoded margin). Before creating this branch's temp: check
   `checkCapacity(ExtraFS, expected_temp_size)` — the temp's own expected
   size (bounded by the source's size, since the temp mirrors it), nothing
   more; the existing invalid destination is not part of this comparison
   at all, since it's already reflected in "free." Add traversal-error
   fixtures (inject an `lfs_traverse()` failure) to every destructive
   fallback this helper gates, plus exact one-block-below/at/above
   boundary fixtures confirming block rounding, not raw-byte comparison,
   determines the result.
   - **`FITS`**: proceed exactly as described above — verify-then-
     `rename()`, invalid destination never explicitly deleted, which is
     the safer choice whenever it's actually affordable (now correctly
     the common case, not artificially excluded by an over-strict
     formula).
   - **`IO_ERROR`**: fail closed — leave the existing invalid destination
     and the source exactly as they are, do not attempt the destructive
     delete-first path on an unconfirmed capacity result, and leave this
     store unresolved for this boot, retried later (same as any other
     transient-I/O-error handling elsewhere in this design).
   - **`NO_SPACE`** (a real remaining possibility even with the corrected
     formula — e.g. other stores collectively consume enough of `ExtraFS`
     that even a bare temp doesn't have room): **the
     primary source must be validated before it's treated as an
     authoritative fallback worth discarding the destination for**
     (critique high-priority #4, this round — a previous draft deleted
     the invalid destination on the premise that the source is "already
     the durable fallback" without ever checking the source itself is
     intact; a stale, truncated, or partially-written source would then
     cause this step to discard the destination's salvageable records in
     exchange for migrating from something equally untrustworthy, or
     failing after the destination is already gone). Apply the same
     structural-plus-semantic validator this design already requires for
     salvage (record-size/count bounds, `out_path_len`/`name` NUL checks
     for contacts, the channel validator below) to the source **before**
     deleting anything:
     - **Source validates**: it's a legitimate fallback — remove the
       invalid destination outright (no rename-aside/quarantine needed;
       there is nothing salvageable-and-unconfirmed being discarded here,
       since the destination was never trusted and the source is now
       confirmed good), then proceed with the normal
       create-temp-verify-`rename()`-then-remove-source sequence against
       the now-freed space. If power is lost after this deletion but
       before the temp completes and is renamed into place: the untouched
       (and now-known-good) source is still present and the destination
       is simply absent, so a later boot's branch 2 check finds "no
       destination, source exists" and retries the ordinary migration
       path — safe, since nothing durable was ever at risk except the
       already-untrustworthy invalid file this step exists to discard.
     - **Source also fails validation**: there is no trustworthy copy of
       this store's data anywhere, and capacity doesn't allow safely
       attempting anything more elaborate — **retain both files
       untouched and fail closed** for this store this boot (not
       `READY`, not counted toward `/migration_complete`), rather than
       picking one unvalidated file over another. This is a real,
       explicitly-accepted data-loss-avoidance tradeoff: the store stays
       unavailable rather than risk destroying a possibly-still-partially
       -useful destination for a source that isn't actually trustworthy
       either. State this tradeoff here rather than leaving it implicit,
       per the critique's explicit ask.
   - Add maximum-size source-plus-invalid-destination fixtures for
     contacts and channels covering both the fits-so-no-deletion-needed
     case (confirming the corrected formula doesn't over-trigger the
     destructive path) and the doesn't-fit case (both
     source-validates-then-migrates and both-invalid-fail-closed
     sub-cases), plus `ENOSPC` fixtures, plus a block-rounding boundary
     fixture (raw-byte arithmetic says it fits, but LittleFS's actual
     block allocation doesn't — asserting `checkCapacity()` catches this
     where a naive byte comparison wouldn't) — the existing
     invalid-destination-with-*no*-source salvage tests exercise a
     different branch (3, below) and don't cover this path.

   **Cleanup on ordinary failure must happen immediately, in the same
   attempt — not deferred to the next boot** (design correction #4 — the
   previous round only specified boot-time cleanup, which is the right
   backstop for a genuine power-loss/crash, but leaving a failed temp
   file around for an entire extra boot after an *ordinary*, caught
   open/write/verify/rename failure is itself a problem on a
   near-capacity partition: it consumes exactly the free space the
   *other two* stores' resolution may need later in the same boot,
   turning one store's local, recoverable failure into a global failure
   to reach `/migration_complete`): on any caught failure during a
   store's own migrate/salvage attempt, that same code path removes its
   own partial `ExtraFS`-side `.mig.tmp` (and, for contacts/channels
   salvage specifically, the `_fs`-side `.salvage.tmp`/manifest pair) that
   may have been created, before returning, rather than leaving them for
   boot-time cleanup to find later. **Boot-time cleanup remains as the
   backstop for the case ordinary cleanup can't cover — power loss, where
   no code path got to run its own cleanup**: `DataStore::begin()` still
   removes any stray `/adv_blobs.mig.tmp`, `/contacts3.mig.tmp`,
   `/channels2.mig.tmp` (this branch and branch 3 both use these
   `ExtraFS`-side names; `adv_blobs` reconciliation, this branch's `adv_blobs`
   case, never creates an `_fs`-side file at all — its working set is the
   fixed in-RAM table described above, not a scratch file, so there is
   nothing `_fs`-side to clean up for it, correcting an earlier draft of
   this paragraph that still described a now-superseded `_fs`-side
   `.recon.tmp`/"resumable verified scratch" state for `adv_blobs` that no
   longer exists in this design — design correction #4, this round) and,
   **only for contacts/channels salvage** (branch 3 below, the one
   remaining case with a genuine cross-boot-resumable intermediate state),
   the `_fs`-side `.salvage.tmp`/`.manifest` pair — using the
   manifest-digest recognition described in that branch, not blind
   deletion, since a verified `_fs`-side salvage scratch *is* meant to
   survive across a reboot for that store specifically.
3. **Else (no source): resolve according to whether a destination exists
   and is merely invalid, or is genuinely absent** — critique
   high-priority #2 found this case entirely undefined in the previous
   round: branch 2 above only fires when a source exists, so "destination
   present but fails structural validation, no source to fall back to"
   had no defined outcome at all.
   - **No destination ever existed**: nothing to do — legitimately
     nothing to migrate (fresh device, or this store was simply never
     used). This store is done.
   - **A destination exists but failed structural validation, and there
     is no source to recover from**: this is real, potentially-corrupt
     on-device data with nothing to reconcile against, so the resolution
     is per-store, not a single generic rule (a destructive blind reinit
     would discard whatever's salvageable; leaving the invalid file in
     place as the live destination is not an option either, since nothing
     else in this design ever reads an unvalidated file).
     - **`adv_blobs`** (fixed layout, no variable-length salvage possible
       — there is nothing to read out of a corrupt fixed-format file with
       confidence, so this is a reinit, not a salvage; and the replacement
       content is always the same fixed, tiny, all-zero
       `MAX_BLOBRECS`-record file, so there is no capacity question here
       at all — it's ≈18 KiB regardless): build the fresh, verified,
       all-zero replacement **directly on `ExtraFS`** as
       `/adv_blobs.mig.tmp` (no `_fs`-side staging needed — there is
       nothing being read from `_fs` to conflict with, unlike
       reconciliation above), verify it by content, **then** rename the
       invalid `ExtraFS` original aside (e.g. `/adv_blobs.corrupt`) only
       as a same-boot safety net — if the temp file's creation had failed
       instead, the original would still be untouched and this rename
       would never happen, addressing design correction #3's "leaves no
       canonical destination if temp creation then fails" concern
       directly, since the temp is now built and verified *before* the
       original is touched at all — atomically `rename()` the verified
       temp onto `/adv_blobs`, then **delete `.corrupt` immediately, in
       the same attempt** (critique high-priority #4, previous round — a
       `.corrupt` copy is a transient safety net for this one boot's
       transaction, not a persistent diagnostic feature; it is never
       retained across boots and never counted in "Storage sizing,"
       because it never survives long enough to need budgeting). Peak
       `ExtraFS` usage: the original (≈18 KiB, closed but not yet
       deleted) plus the new temp (≈18 KiB) briefly — well within the
       100 KiB partition, the same as reconciliation above.

       **"Same-boot-only" is a description of the intended common case,
       not a safety argument by itself — this three-step rename sequence
       (rename-aside → rename-temp-onto-canonical → delete `.corrupt`) has
       two real power-loss windows, and generic "stray temp files are
       always safe to delete" boot cleanup does not by itself say which
       file to trust in either one** (critique high-priority #2, this
       round). Add an explicit boot-time recovery check, run *before*
       generic `.tmp` cleanup, for this exact three-file set
       (`/adv_blobs`, `/adv_blobs.mig.tmp`, `/adv_blobs.corrupt`) — and,
       by the same construction, for the contacts/channels no-capacity
       fallback below, which uses the identical three-step pattern:
       - **Canonical present and structurally valid**: the sequence
         already completed (or never needed to run) — delete any stale
         `.mig.tmp`/`.corrupt` found alongside it.
       - **Canonical missing, `.mig.tmp` present and verifies as the
         expected replacement content** (all-zero `MAX_BLOBRECS` records
         for `adv_blobs`; the equivalent fixed empty-store content for the
         contacts/channels fallback): the rename-aside completed but the
         final rename didn't — promote `.mig.tmp` (`rename()` it onto the
         canonical name), then delete `.corrupt` if present.
       - **Canonical missing, `.mig.tmp` missing or fails verification,
         `.corrupt` present**: nothing was promoted yet — restore
         `.corrupt` back to the canonical name (`rename()`) and let normal
         per-store resolution re-run on it this same boot (it will
         correctly re-detect the restored file as structurally invalid and
         restart this same reinit sequence from scratch).
       - **Canonical missing, `.mig.tmp` unusable, `.corrupt` also
         missing** (a double fault — exceedingly unlikely given each
         individual rename is atomic, but not impossible across two
         separate interruptions on two separate boots): nothing is
         recoverable — fall back to building a fresh verified-empty file
         directly, the same documented data-loss outcome this branch
         already accepts when there's nothing else to do.
       Test power loss injected both before and after each of the two
       renames specifically, not just "before cleanup runs" generically —
       critique's explicit point that a can-lose-power operation cannot
       rely on an assumption like "same-boot-only."
     - **Contacts/channels** (variable count, individual records may still
       be intact, and — unlike `adv_blobs` — the invalid file can be up to
       ≈53.2 KiB at `MAX_CONTACTS`, which changes what's affordable):
       scan the invalid `ExtraFS` file record-by-record and copy every
       record that is both **structurally in-range** (size/offset
       alignment, and a running count that stops accepting further
       records once `MAX_CONTACTS`/`MAX_GROUP_CHANNELS` valid records have
       already been salvaged, so the salvaged output can never itself
       exceed the compiled ceiling) and **semantically valid** (design
       correction #2, previous round — a record can be the right size and
       still be unsafe to use: contact `out_path_len` must be exactly
       `OUT_PATH_UNKNOWN` (`0xFF`) or no greater than `MAX_PATH_SIZE` (64,
       confirmed `ContactInfo.h:6,13`, `MeshCore.h:22`), and `name[32]`
       must contain a `NUL` within its 32 bytes, since it's used as a C
       string throughout the rest of the codebase — a size-valid,
       semantically-unchecked record could otherwise convert a
       structurally-invalid file into a structurally-valid one that still
       contains an unsafe field, defeating the point of salvage) up to the
       first record that fails either check.

       **Channel-record validator, specified now rather than deferred**
       (design correction #1, this round — the previous round left this
       "enumerated against `ChannelDetails`'s actual fields at
       implementation time," but the struct is small and fully knowable
       now: `ChannelDetails { mesh::GroupChannel channel; char name[32]; }`
       — confirmed `ChannelDetails.h:6-9` — where `GroupChannel {
       uint8_t hash[PATH_HASH_SIZE]; uint8_t secret[PUB_KEY_SIZE]; }`,
       confirmed `Mesh.h:7-11`, `PATH_HASH_SIZE=1`/`PUB_KEY_SIZE=32`,
       confirmed `MeshCore.h:8,18`. `hash` and `secret` are raw bytes with
       no invalid bit pattern — any value is a structurally legitimate
       hash or shared secret, including the already-established 16-byte
       -secret-plus-zero-tail hashtag-channel convention, so there is
       nothing to semantically bound there beyond the fixed field sizes
       structural validation already checks. The one real semantic rule is
       the same one contacts already has**: `name[32]` must contain a
       `NUL` within its 32 bytes. **An empty name (`name[0] == 0`) is a
       valid, meaningful state, not a rejection case** — this design's own
       "Current state" section already established that `getChannel()`
       returns any slot in `[0, MAX_GROUP_CHANNELS)` regardless of
       population, with `name[0] == 0` marking an empty slot; salvage must
       preserve an empty-but-NUL-terminated slot as valid, not discard it
       as if it were corrupt.

       **Capacity precondition, checked at runtime before attempting
       salvage, not assumed, via the same tri-state `checkCapacity()`
       primitive branch 2 above now uses** (critique high-priority #1,
       three rounds back — the round before that asserted `_fs` had room
       without ever measuring it, and `_fs` is only ≈28 KiB total,
       confirmed above, already holding `/_main.id`/`/new_prefs`; the
       salvaged output can never exceed the invalid file's own size, since
       salvage only ever removes records, never adds them, so the invalid
       file's *current* size is a safe upper bound to check against): call
       `checkCapacity(_fs, neededBytes)`, where `neededBytes` is the
       invalid file's size **plus the overhead this transaction itself
       needs on top of it, not the bare salvaged-bytes figure alone**
       (design correction #2, two rounds back — comparing raw free bytes
       against only the invalid file's serialized size is optimistic in a
       way that can let the precondition pass and then still hit
       `ENOSPC` before the manifest commits, which would be a safe
       failure per the `ENOSPC` handling below, but would make the
       capacity gate not actually mean what this section claims it
       means): the manifest file's own size, the manifest's *own*
       temp-verify-`rename()` overhead while it's being written (a second,
       momentarily-coexisting small file, not just the final committed
       one) — block-rounding and the safety margin are already handled
       inside `checkCapacity()` itself now, not restated per call site.
       - **`IO_ERROR`**: fail closed — do not attempt to read the invalid
         file, do not decline into the destructive reinit fallback either
         (that's for a *confirmed* `NO_SPACE`, not an unconfirmed result)
         — leave this store unresolved for this boot and retry later.
       - **`NO_SPACE`**: decline salvage — do not attempt to read the
         invalid file at all — and treat this store exactly like
         `adv_blobs`'s no-salvage-possible case above: build a
         verified-empty replacement directly on `ExtraFS`, rename the
         invalid original aside as a same-boot-only safety net, install
         the replacement, delete the `.corrupt` copy immediately —
         **including the same explicit boot-time recovery check for this
         three-step rename sequence described under `adv_blobs` above**
         (critique high-priority #2, this round — this fallback uses the
         identical rename-aside → rename-temp-onto-canonical →
         delete-`.corrupt` pattern and has the same two power-loss
         windows, so it needs the same canonical/`.mig.tmp`/`.corrupt`
         recovery table, not a separate one). This is a real, accepted
         data-loss outcome (a corrupted, near-maximum contacts/channels
         store with no source to recover from, on a partition too small
         to safely attempt automatic recovery) — a deliberate choice over
         either promising a transaction the target cannot execute, or
         inventing an unverified chunked/journaled compaction algorithm
         under this critique loop's own time pressure, which has a
         documented history in this exact section of introducing new bugs
         instead of fixing them.
       - **`FITS`**: proceed with a streaming salvage, `_fs` used only for
         its final, already-bounded-safe-size output, never a full second
         copy of anything larger:
         1. Open the invalid `ExtraFS` original (read-only) — `_fs` has no
            files open yet. Open `/contacts3.salvage.tmp` (or the channels
            equivalent) on `_fs` (write) — different filesystem instance
            from the still-open `ExtraFS` original, so both are open
            simultaneously without violating the one-open-file-per-
            instance rule. Stream through the original one record at a
            time (RAM cost: one record, ≈152/68 bytes, not the whole
            file), appending each record that passes both checks above to
            the `_fs` file, stopping at the first record that fails
            either. Close both files.
         2. Reopen the `_fs`-side salvaged file and verify by content
            (reopen-and-recheck against what was streamed in step 1 — this
            does need to re-derive the expected content, e.g. by
            recomputing a digest while writing in step 1 and comparing it
            against a digest recomputed now, rather than holding the whole
            file in RAM again).
         3. **Write a small transaction manifest before deleting anything**
            (critique high-priority #3 — a verified `_fs`-side file is not
            safely recognizable after a reboot without one; this is the
            one case in this design where a cross-boot-resumable
            intermediate state is genuinely unavoidable, because — unlike
            `adv_blobs` reconciliation above — contacts/channels salvage
            can legitimately need more than one boot's worth of
            uninterrupted execution and the destination must be deleted
            before the replacement can be installed at this size): a
            per-store manifest file (`/contacts3.manifest` /
            `/channels2.manifest`), itself written through the same
            temp-verify-`rename()` discipline used everywhere else in this
            design, containing a magic/version tag, the store type, a
            phase marker (`SCRATCH_VERIFIED`), the `_fs`-side file's
            expected byte count, and a CRC32 digest of its content (the
            same CRC32 already chosen elsewhere in this design for
            torn-write defense).
         4. Only once the manifest is durably committed: delete the
            invalid `ExtraFS` original (safe — a verified-good, digested,
            manifest-backed replacement now exists durably on `_fs`), copy
            the `_fs`-side file onto `ExtraFS` as the store's `.mig.tmp`,
            verify that copy by content, atomically `rename()` it onto the
            destination.
         5. Delete the manifest and the `_fs`-side scratch file only once
            the `ExtraFS` `rename()` is confirmed.
         6. **Boot-time recovery, using the manifest — canonical state is
            checked first, before the manifest is ever consulted**
            (design correction #3, this round — a previous draft went
            straight to recomputing the scratch's digest whenever a
            manifest was present, without first asking whether step 4 had
            actually already finished: if the `ExtraFS` `rename()`
            succeeded but power was then lost before step 5's cleanup, the
            canonical destination is already valid *and* the manifest is
            still present, and "resume from step 4" in that state would
            re-delete the now-good canonical file and redundantly replay
            the transfer instead of recognizing nothing was left to do):
            - **Canonical `ExtraFS` destination present and structurally
              valid**: the transaction already completed (step 4 finished,
              only step 5's cleanup didn't run) — delete the manifest and
              the `_fs`-side scratch file now, without replaying the
              transfer, and consider this store done. This is checked
              *before* looking at the manifest at all, so it's correct
              regardless of what the manifest says.
            - **Canonical destination missing or still invalid, and a
              manifest exists**: recompute the `_fs`-side file's actual
              size and CRC32 right now and compare against the manifest's
              recorded values. If they match, the scratch is still
              trustworthy — resume from step 4 (transfer to `ExtraFS`),
              not from a fresh scan. If they don't match (or the `_fs`-side
              file is missing or unreadable), the scratch cannot be
              trusted — delete the manifest and the `_fs`-side file if
              present, then check whether the invalid `ExtraFS` original
              is still present: if yes, nothing was lost, restart salvage
              from step 1 on this boot; if the original is also already
              gone (a rare double-fault — interrupted after step 4's
              delete, and the `_fs`-side copy was then separately lost or
              corrupted before its own transfer completed), fall back to
              the same verified-empty reinit used for the no-`_fs`-room
              case, accepting data loss in this specific double-fault
              scenario as consistent with this design's stated "durable
              but not sacred" position.
            Add this exact post-commit-power-loss phase (canonical valid,
            manifest still present) to the manifest power-loss test matrix
            specifically (critique's explicit ask) — it's easy to miss
            since it's the one phase where the "right" answer is to do
            nothing rather than recover something.
       - Peak `ExtraFS` usage in the "has room" path is one file at a time
         (invalid-original-alone, then replacement-alone), never both
         simultaneously — the invalid original is deleted before the
         `ExtraFS`-side temp is created, which is exactly why the manifest
         in step 3 exists: to make that necessary-for-capacity deletion
         safe across a reboot.
     - **In every case, the store is left in a valid (possibly emptied or
       trimmed) state afterward, and counts as "done" for that store's
       contribution to the message-history-readiness precondition** —
       this failure mode degrades data, it does not block message history
       from ever becoming `READY`.
     - **Boot-time cleanup** now also covers stray `*.corrupt` files (an
       interrupted same-boot-only safety-net rename, from either
       `adv_blobs`'s or contacts/channels' no-salvage reinit path) and
       stray per-store `.manifest`/`.salvage.tmp` files whose digest no
       longer matches per step 6 above — added to the existing
       boot-time-cleanup list alongside the `.tmp`/`.mig.tmp` names.

**Two separate, independent bugs found in `getBlobByKey()`, not fixed by
any of the above, and — critique high-priority #4 — genuinely two
*different* bugs in two *different* implementations, not one bug in a
near-duplicate**: `DataStore.cpp:390` gates the entire block with `#if
defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)`, with an `#else` at
line 580 for every other platform — meaning exactly one of these two
`getBlobByKey()` bodies compiles for any given build, and this variant
(`NRF52_PLATFORM`) only ever compiles the first. Re-reading both bodies
directly (the previous round's "near-duplicate" characterization was
wrong and its proposed fix cannot be applied to the second body as
written, since that body has none of the fields the fix referenced):

- **`DataStore.cpp:523-535` (this variant's actual code path)**: reads a
  persisted `BlobRec.len` byte and passes it directly to
  `memcpy(dest_buf, tmp.data, len)` with no bound check at all — not
  `<= MAX_ADVERT_PKT_LEN`, and also not the fuller range
  `putBlobByKey()` itself already enforces at write time
  (`len >= PUB_KEY_SIZE+4+SIGNATURE_SIZE`). Fix: apply the same shared
  validator introduced for reconciliation above (design correction #1 —
  key not all-zero, `len` in `putBlobByKey()`'s valid range) before the
  `memcpy()`; treat a record failing validation as "not found" (skip and
  keep scanning, or return `0` if it's the only match), never copy from
  it.
- **`DataStore.cpp:588-601` (a different platform's code path — not this
  variant's, but still shared, portable-scope infrastructure per this
  section's existing scope decision)**: has no `BlobRec`, no persisted
  length byte, and no `memcpy()` at all — it stores one raw blob per file
  and calls `f.read(dest_buf, 255)` directly, with the `255` a hardcoded
  literal (`MAX_TRANS_UNIT`), not a caller-supplied capacity. This is a
  real, different bug: `getBlobByKey()`'s two call sites
  (`BaseChatMesh.cpp:528,542`) do **not** both supply a 255-byte buffer —
  `shareContactZeroHop()` passes `temp_buf`, confirmed exactly
  `MAX_TRANS_UNIT` (255) bytes (`BaseChatMesh.h:73`), which is safe, but
  `exportContact()`'s only caller (`MyMesh.cpp:1341`) passes
  `&out_frame[1]`, and `out_frame` is `MAX_FRAME_SIZE + 1` = 177 bytes
  (`MyMesh.h:231`, `BaseSerialInterface.h:5`), giving only **176** bytes
  of capacity from that offset — 79 bytes short of the hardcoded 255.
  This is a pre-existing stack buffer overflow on this branch today, on
  any platform that compiles it, independent of anything this plan
  changes, triggered by any stored blob whose actual on-disk length
  exceeds 176 bytes. Fix: change `getBlobByKey()`'s signature to accept a
  `dest_buf_size` capacity parameter. **Reject, don't truncate** (design
  correction #1 — silently copying `min(255, dest_buf_size)` bytes would
  hand the caller a truncated packet indistinguishable from a genuine
  short one, which is worse than not finding it at all, since
  `packet->readFrom(temp_buf, plen)` and similar callers have no way to
  know the returned length was capped rather than the blob's real size):
  check the actual on-disk file size *before* reading — via `f.size()` or
  equivalent, not by reading and discarding — and if it exceeds
  `dest_buf_size`, treat this exactly like "not found" (return `0`,
  read nothing into `dest_buf`) rather than reading a truncated prefix.
  Only read (and only up to `dest_buf_size`, still never trusting a
  literal `255` blindly) once the on-disk size is confirmed to fit.
  Update both call sites to pass their actual buffer capacity
  (`sizeof(temp_buf)` and `sizeof(out_frame) - 1` respectively) — do not
  adopt the alternative of "establish every caller supplies 255 bytes,"
  since that premise is already false for an existing call site,
  confirmed by reading it, not assumed.
- **Reuse the same `dest_buf_size` parameter in the first (this variant's)
  implementation too, with the same reject-don't-truncate rule**: after
  the shared-validator check above confirms `len` is within
  `putBlobByKey()`'s valid range, additionally reject (treat as "not
  found," skip/continue) rather than truncate if `len > dest_buf_size` —
  never `memcpy(dest_buf, tmp.data, min(len, dest_buf_size))`, for the
  same reason as the other branch: a caller receiving a short copy of a
  packet has no way to distinguish it from a genuinely short one. This is
  belt-and-suspenders against the same `exportContact()` call site, since
  a valid `BlobRec.len` up to `MAX_ADVERT_PKT_LEN` (166) is currently
  within `out_frame`'s 176-byte capacity but isn't guaranteed to stay
  that way if either constant changes later.

Both fixes are independent of the migration-hardening design above (they
fire on any ordinary read, not just during migration) and land as their
own explicit fixes and test cases — one per platform branch, each tested
under its own build, not a single shared `BlobRec` test — within the same
`DataStore.cpp` hardening pass ("Revised implementation order" step 5)
rather than as part of the migration-resolution logic itself.

**Why this resolves the source-of-truth question critique raised,
instead of answering it with an assumption**: this design never needs to
decide "source or destination wins" at all when it comes to *content* —
a structurally-valid existing destination's content is trusted and left
alone, full stop, regardless of whether a source also exists — there's
no comparison, so there's no downgrade conflict to get wrong about
*which data is correct*. Migration only ever reads from a source when
there's no valid destination to begin with, in which case there's
nothing to conflict with. **A leftover primary source file next to an
already-valid destination is provably redundant, not merely harmless —
and must be removed in the same boot that confirms the destination**
(corrected above, critique high-priority #1, this round — an earlier
draft of this paragraph said the opposite, that it "doesn't need to be
deleted eagerly," which is exactly the wording that produced the
marker-convergence bug fixed above; leaving it as a "cleaned up
opportunistically, or it just sits there" file is what let it sit there
forever, since nothing else in this design was ever going to opportunize
on it).

**This also removes the need for a five-state enum, and simplifies (but
doesn't eliminate) the marker's role**: the global `/migration_complete`
marker is now written once all three stores independently reach "done"
(via either branch above), and is intended as a **fast-path cache** to
skip re-running per-store resolution on every boot.

**That fast path is only safe while its precondition still holds, and
the previous round never stated the precondition — a real correctness
gap, not just a performance one** (critique high-priority #1): this
plan's own downgrade/re-upgrade scenario (referenced earlier in this
section, in "why this resolves the source-of-truth question") is exactly
a case where a primary-filesystem legacy file can reappear *after* the
marker was already written — an older firmware downgrade can recreate
`/contacts3`, `/channels2`, or `/adv_blobs` on `_fs`, and a subsequent
re-upgrade would find the marker still present on `ExtraFS` from before
the downgrade. If marker presence alone skips per-store resolution, the
newly-reappeared source is never looked at: contacts/channels never get
a chance to apply their (admittedly hands-off, destination-trusted)
policy against it, and — the sharper failure — `adv_blobs` never runs
its now-required source-plus-destination reconciliation, silently
reproducing a milder version of the exact bug high-priority #1 fixed
above. **A missing marker is a performance-only event (falls back to the
always-correct per-store resolution); a *stale* marker is a correctness
risk and must not be trusted blindly.**

**Fix — split the marker's fast path into a cheap precondition check
(always run) and the expensive migrate/reconcile/salvage work (skipped
only when the precondition holds)**:
1. **Always check, every boot, before trusting the marker**: do any of
   the three primary-filesystem legacy paths (`/contacts3`, `/channels2`,
   `/adv_blobs` on `_fs`) exist? If any does, the marker is stale
   regardless of its own content — treat it as absent and run full
   per-store resolution this boot (which naturally reconciles/migrates
   the reappeared source and, on success, rewrites the marker). This one
   check is what closes the downgrade/re-upgrade gap.
2. **Also always re-run each store's full destination validator** (the
   same structural-pre-check-plus-semantic-scan from branch 1 above,
   critique high-priority #1, this round — not the expensive
   migrate/reconcile/salvage logic, and no longer just the size/count
   check alone: an earlier draft only repeated the O(1) structural half
   here, which is exactly what let a semantically-corrupt but right-sized
   canonical file keep passing this precondition check forever) **even
   when the marker is present and no primary source has reappeared**: if
   any destination no longer validates — structurally *or* semantically
   — (deleted, truncated, corrupted in a way that still preserves file
   size, or otherwise altered outside this design's own write paths since
   the marker was written), fall through to that store's normal
   invalid-destination handling (branch 3) instead of trusting a marker
   that no longer matches reality. This answers the previous round's open
   question about destination removal/structural changes invalidating the
   cache: yes, always — this check is a bounded, read-only, no-file
   -creation scan, meaningfully cheaper than migrate/reconcile/salvage
   even though it is no longer strictly O(1).
3. **Only skip the expensive per-store migrate/reconcile/salvage work**
   when both of the above pass: no primary legacy file exists for any
   store, and every destination still validates structurally. This is the
   actual "fast path" — it is now a cache of "we don't need to *redo*
   migration work," never a cache of "we don't need to *check* whether
   migration work is needed."
4. Add a marker-present-then-downgrade fixture (critique's explicit
   ask): write the marker, then simulate a downgrade recreating a primary
   legacy file (`adv_blobs` specifically, since that's the store with
   real reconciliation work to lose), reboot, and assert the reappeared
   source is actually merged in, not silently ignored.
5. **A transient I/O error while running checks 1-2 is not the same as a
   confirmed "legacy file found" or "destination invalid" result, and
   must not trigger any destructive or expensive response** (design
   correction #4 — the previous round's precondition check only described
   the two confirmed outcomes and left "the `exists()`/open/read call
   itself failed this attempt" unhandled, the same confirmed-vs-transient
   distinction this design already applies to the message-history file's
   own header read elsewhere): if checking for a primary legacy file, or
   re-validating a destination's structure, fails to complete (not
   "completed and found invalid," but "couldn't get a definitive answer
   this attempt" — a filesystem-busy/hardware-hiccup-class failure), leave
   the marker and every store's on-disk state exactly as they are — do
   **not** treat this as "legacy file found" (which would trigger
   unnecessary migrate/reconcile work) or as "destination invalid" (which
   would trigger salvage/reinit and risk discarding good data based on a
   failed read, not a confirmed bad one). Message history simply stays
   gated `UNAVAILABLE` for this boot on this store's account, retried via
   the same backoff policy `ensureMessageStoreReady()` already uses
   elsewhere in this design, rather than this precondition check itself
   introducing a second, differently-behaved retry mechanism.

**The marker's own write must not be treated as reliable just because it
exists** (design correction #4 — a torn write on this platform can leave
a zero-length or partially-written file at any path, and this design has
already had to account for exactly that everywhere else it writes a
file): write a small fixed payload (magic + a version byte for this
marker's own format, not the migration/history format versions) through
the same temp-write → verify-by-content → atomic-`rename()` sequence used
for every other artifact in this design, rather than a raw unverified
create. On read, only treat the marker as present if it opens, is the
expected length, and its magic/version match the currently-compiled
values — anything else (missing, wrong length, wrong magic/version, open
failure) is treated identically to "absent," which per the fix above
just means step 1's precondition check runs (as it always does) and
determines the real outcome; a corrupt marker was never going to be
trusted regardless of what it contained. This also gives a future change
to the marker's own format (independent of the per-store migration logic
changing) a clean way to force one re-check across the fleet, the same
tool the message-history file header already uses for its own format
changes.

**`/_main.id` and `/new_prefs` get the same source-to-temp-verify-atomic
-rename-then-checked-source-removal discipline as the three stores
above, not left as an unaddressed exception** — these two files are
migrated in the *opposite* direction from contacts/channels/`adv_blobs`
(`ExtraFS` back to `_fs`, for a device that once tested with `ExtraFS`
enabled and is being migrated back), but the correctness requirement is
identical: never lose the only good copy of the device's identity or
preferences to an unverified copy.

**A previous draft of this fix had two real, confirmed problems**
(critique high-priority #1, round twenty-two, found by rereading its own
mechanical steps against its own test list): (1) the mechanical steps
said *any* `ExtraFS` source unconditionally overwrites an existing
primary destination via `rename()` — source-wins — while the Tests
paragraph separately claimed a valid destination is trusted and the
source is merely cleaned up — destination-wins. With source and
destination both valid but different, these cannot both be satisfied.
(2) "verify by content" only ever proved the temp file matches the
source exactly — never that the source itself is a legitimate identity/
preferences file, reproducing the exact source-validation gap already
closed for contacts/channels several rounds ago, on more critical data: a
truncated or corrupted `ExtraFS` source could be copied byte-for-byte and
atomically replace a perfectly good primary identity.

**Fix — one explicit policy per artifact, covering all four
source/destination validity combinations, matching contacts/channels
branch 1's already-established destination-wins policy rather than
introducing a second, different rule**:

**Validators, defined now rather than left implicit — and corrected this
round after the previous draft's own validator turned out not to
validate the thing it claimed to** (critique high-priority #1, round
twenty-three):
- `/_main.id`: **the previous round's `isSelfConsistent()` wrapper never
  actually checked keypair consistency, despite its name.**
  `validatePrivateKey(prv_key)` (`Identity.cpp:51-93`) derives a public
  key from the given private key and round-trip-tests it via ECDH against
  a hardcoded test client keypair — a real check that the *private* key
  is well-formed on its own — but it never receives or compares against
  the file's separately-stored `pub_key` field at all. A file containing
  a structurally valid private key paired with an unrelated, mismatched
  public key would pass the previous wrapper. **Fix**: derive the public
  key from the loaded private key directly (`ed25519_derive_pub()`,
  already used this same way inside `validatePrivateKey()` itself,
  `Identity.cpp:53`) and compare it against the loaded `pub_key` with
  `memcmp()` — *this* is the actual keypair-consistency check, additional
  to (not a replacement for) `validatePrivateKey()`'s own private-key
  -well-formedness check:
  ```cpp
  bool LocalIdentity::isSelfConsistent() const {
    if (!validatePrivateKey(prv_key)) return false;
    uint8_t derived_pub[PUB_KEY_SIZE];
    ed25519_derive_pub(derived_pub, prv_key);
    return memcmp(derived_pub, pub_key, PUB_KEY_SIZE) == 0;
  }
  ```
  **`readFrom()` is also not the exact-length validator the previous
  round claimed** — it requires 96 bytes to be *readable*
  (`s.readBytes(pub_key, 32) == 32 && s.readBytes(prv_key, 64) == 64`,
  `Identity.cpp:95-99`) but never rejects a file with *more* than 96
  bytes; trailing garbage after a structurally-valid 96-byte prefix would
  still pass. **Fix**: check the file's own size is exactly
  `PUB_KEY_SIZE + PRV_KEY_SIZE` = 96 bytes *before* calling `readFrom()`,
  not instead of it — reject anything else outright, don't just read the
  first 96 bytes and ignore the rest. A file is valid only if all three
  checks pass: exact 96-byte size, `readFrom()` succeeds, and
  `isSelfConsistent()` succeeds.
- `/new_prefs`: **a single "exact current length" check is wrong, not
  just unspecified** (critique high-priority #2, round twenty-three —
  this file's format is confirmed, by its own write function's inline
  offset comments, to have grown by field appends over time while
  keeping the same path; a real legacy device can have a shorter, still
  -legitimate file, and an exact-current-length check would misclassify
  it as corrupt rather than an older-but-valid version): define a
  **compatibility table of every historically-valid length**, not one
  number.

  **The "137 bytes" current-length figure stated in the previous two
  rounds — by this document and, independently, by the critique itself —
  is wrong, and this round finally traced down exactly why rather than
  flagging the discrepancy again without resolving it** (critique
  high-priority #3, round twenty-five, materializing the artifact rather
  than deferring a third time): `DataStore.cpp:270-271`'s own inline
  comments show `gps_interval` at offset 86 and the *next* field,
  `autoadd_config`, at offset 87 — but `gps_interval` is declared
  `uint32_t` (`NodePrefs.h:29`, confirmed, and independent of any
  platform-specific `sizeof` ambiguity, since fixed-width types are
  always their stated width) — a 4-byte field starting at 86 ends at 90,
  not 87. **The source file's own inline offset comments are stale from
  this point onward, off by exactly 3** — a real, findable bug in
  `DataStore.cpp` itself (comment-only, no runtime effect, since the code
  uses `sizeof()` directly and never the numeric comments — not this
  plan's to fix, but worth noting since it's what produced two rounds of
  wrong "137" claims by both this document and the critique reviewing
  it). Walking the write sequence in `savePrefs()` correctly from that
  point (`gps_interval` 86→90, `autoadd_config` 90→91,
  `autoadd_max_hops` 91→92, `rx_boosted_gain` 92→93,
  `default_scope_name[31]` 93→124, `default_scope_key[16]` 124→140):
  **the true current length is 140 bytes, not 137.**

  **The previous round's table assumed pure tail-append for every entry
  — a real, confirmed-wrong premise, not just an incomplete one**
  (critique high-priority #1, round twenty-six — this format's history
  includes at least one genuine *insertion*, not an append, and a
  length-only/prefix decoder silently misassigns a real field for one of
  the exact lengths the previous round's table claimed to support
  correctly). Verified this round via `git show` on the specific commits
  directly, not inferred from commit titles alone:
  - `git show 8bf63256` — appends `sx126x_rx_boosted_gain` (later renamed
    `rx_boosted_gain`, a pure rename, confirmed by its own commit,
    `f858f2e4`) immediately after `autoadd_config`. This *is* a clean
    tail append: 91 → 92 bytes.
  - `git show 00566741` — inserts `autoadd_max_hops` **between**
    `autoadd_config` and the *already-existing* `rx_boosted_gain` field
    in the write order (confirmed directly in the diff: the new
    `autoadd_max_hops` write call is added immediately after
    `autoadd_config` and *before* the pre-existing `rx_boosted_gain`
    write call, not after it). This is an **insertion**, not an append:
    92 → 93 bytes, and it moves `rx_boosted_gain` one position later in
    the layout.
  - `git show efdd2b6a` — appends `default_scope_name`/`default_scope_key`
    after `rx_boosted_gain`. A clean tail append, confirmed: 93 → 140
    bytes (corrected length, per this round's own separately-confirmed
    140-byte total above).

  **Consequence: a naive current-prefix decoder reading a real 92-byte
  legacy file would read byte offset 91 as `autoadd_max_hops` — but that
  byte is actually the legacy file's `rx_boosted_gain` value.** This
  silently corrupts the RX gain setting on load and leaves the *real*
  `autoadd_max_hops` at its default, a genuine semantic data-corruption
  bug on real historical files, not merely a missing table row.

  **Materialized compatibility table, per-layout field maps, not just
  lengths**:
  | Length (bytes) | Layout (fields present, in order) |
  |---|---|
  | 91 | `...autoadd_config` (no gain field, no max-hops, no scope fields) |
  | 92 | `...autoadd_config, rx_boosted_gain` (no max-hops — byte offset 91 is `rx_boosted_gain`) |
  | 93 | `...autoadd_config, autoadd_max_hops, rx_boosted_gain` (current field order — byte offset 91 is `autoadd_max_hops`, offset 92 is `rx_boosted_gain`) |
  | 140 | current (all fields, including `default_scope_name`/`default_scope_key`) |

  Decoding a 92-byte file must read offset 91 as `rx_boosted_gain` and
  leave `autoadd_max_hops` at its default; decoding a 93-byte file reads
  offset 91 as `autoadd_max_hops` and offset 92 as `rx_boosted_gain` — two
  *different* interpretations of a file that happens to be one byte
  longer, which a length-only decoder cannot express and a "prefix of
  current order" decoder gets backwards for the 92-byte case specifically.
  **The decoder's internal representation must therefore be a
  length-to-layout map (field list plus offsets per entry), not a single
  shared field order truncated at different points.**

  **This table is not yet complete, and the archaeology now has a
  defined outcome for an actually ambiguous length once found** (critique
  high-priority #4, round thirty: this prerequisite depends on high
  -priority #2's failure policy being resolved first, which it now is,
  above — an unresolved same-length ambiguity or unrecognized boundary
  decodes to `PrefsLoadResult::AMBIGUOUS`/`INVALID` and fails closed,
  not verified-empty-reinit, so completing this table is no longer
  blocked on an undefined policy question, only on the remaining `git
  show` archaeology itself). **A safe fallback for the unknown case is
  not a substitute for finishing the known cases** (critique high
  -priority #4, round thirty-one — restated because `PrefsLoadResult`
  makes an unresolved length merely *safe*, not *correct*: a real
  historical device with a genuinely supported older layout that this
  table simply hasn't recorded yet would decode as `INVALID`/`AMBIGUOUS`
  and land in degraded mode on its very next boot, which is a real,
  avoidable functional regression for that device, not just a missed
  nice-to-have — the `_prefs_load_degraded` recovery flow above exists
  to make that state survivable, not to excuse leaving the table
  unfinished). **Every boundary this table cannot yet disambiguate must
  be recorded as such explicitly**, with the specific reason (no
  distinguishing signal found yet vs. not yet walked at all), so an
  `INVALID`/`AMBIGUOUS` classification during implementation is
  traceable to a documented, deliberate gap rather than an unexplained
  omission discovered later. **This gap blocks only the preference
  decoder and migration specifically, not the rest of the plan**
  (critique round thirty-four, "Implementation Readiness" — worth
  stating explicitly so this prerequisite doesn't read as blocking
  everything): message-history storage/transport, the channel UI, and
  the save-rollback/reset work above are all independently
  implementable and testable now; only the point where `/new_prefs`'s
  actual decoder and migration branch get written needs this table
  finished first. The boundaries further back
  (before `autoadd_config`, before `gps_enabled`/`gps_interval`, before
  `ble_pin`, before `node_lat`/`node_lon`, down to the very first
  version) still need the same `git show`-per-commit verification this
  round just demonstrated is necessary — **not `git log --follow`'s
  commit list alone, and not an append-only assumption for any of
  them either, now that this exact file's history has proven insertion
  has happened before**: each remaining candidate boundary needs its own
  `git show` confirming whether it was an append or an insertion, the
  same rigor just applied to the 92/93-byte case. **Also check for
  same-length revisions, not only length-changing ones** (critique
  high-priority #4, round twenty-seven — length alone cannot identify a
  layout if two different historical commits happen to produce the same
  total size: a byte that was reserved/zero padding in one revision could
  be repurposed as a real field of the same width in a later revision
  without changing the file's length at all, and this table's "length →
  layout" model would then have no way to distinguish them). For any
  commit that changes field *meaning* without changing total length
  (confirm via the same `git show` walk, watching for `pad`/reserved
  -byte writes being replaced by real field writes at the same offset,
  not just length-changing diffs), record it as its own distinct layout
  entry rather than assuming length uniquely identifies layout — and
  only treat a length as safely identifying a single layout once this
  possibility has been explicitly checked and ruled out for that length,
  not left as an unstated assumption. **If a genuine same-length,
  different-layout ambiguity is found and the two interpretations are
  *not* provably equivalent** (critique's explicit follow-up, round
  twenty-eight — a simple length-keyed map structurally cannot hold two
  different layouts under one key, so finding one requires an explicit
  resolution rule, not just a note that ambiguity exists): if the two
  candidate interpretations happen to have non-overlapping valid ranges
  for the ambiguous byte(s), use that as a disambiguating signal (read
  both interpretations, accept whichever one is in-range, reject the
  file if neither or both are); if no such signal exists, treat that
  length as **unsupported/ambiguous** for automatic decoding and resolve
  it to `PrefsLoadResult::AMBIGUOUS` (defined below) — **not** the
  verified-empty-reinit path used elsewhere in this document.
  Reinit-on-unrecognized-input is a contacts/channels/advert-blobs
  convention only; an unrecognized-length or same-length-ambiguous
  `/new_prefs` file instead follows this design's own `/new_prefs`-
  specific migration policy (below): when preferences cannot be safely
  decoded, fail closed, retain the file untouched, and never
  auto-reinitialize preferences — guessing wrong here silently corrupts
  live settings, unlike an empty contacts/channels store, which is
  obviously in a known, harmless state. Complete that walk, including a
  fixture generated by each historical writer's actual code (not just
  its resulting byte layout), and record the remaining boundaries and
  their layouts in this document before the implementation step below
  begins.

  For each supported length once derived: initialize a scratch
  `NodePrefs` from compile-time defaults first, then read fields **using
  that length's own recorded layout** (design correction #1, round
  twenty-six — not a fixed field order truncated at the length boundary,
  since the 92-byte case proves the field order itself can differ from
  the current one, not just be a shorter prefix of it), requiring a full
  read for every field present in that layout (reject a short/mid-field
  read the same way `/_main.id` does), and leaving fields absent from
  that layout at their defaults. Reject any length not in the known
  table outright —
  including anything larger than the current length, which is not a
  "newer" version this firmware understands. **After a successful load
  or migration, atomically rewrite the file at the current length**
  (temp-write, verify, rename — same discipline as everywhere else in
  this design), so a device that loaded an old-length file self-upgrades
  its stored format going forward rather than staying on a legacy length
  indefinitely — **but this self-upgrade is only actually safe once the
  *ordinary* save path is also hardened, confirmed as a real gap this
  round**: `DataStore::savePrefs()` (`DataStore.cpp:241-277`) still calls
  the delete-first `openWrite()`, ignores every `write()`'s return value,
  and returns `void` — the exact same pre-migration bug class already
  fixed for `saveChannels()`/`saveContacts()`/`IdentityStore::save()`,
  just not yet here (critique high-priority #2, three rounds back,
  second half). If the self-upgrade rewrite goes through this
  unhardened path, a short write can destroy the very file the new
  decoder is meant to protect, and *any* later preference change through
  this same path can recreate a partial file the hardened decoder then
  correctly rejects on the next boot — turning ordinary use into a
  regression generator. **Fix**: give `savePrefs()` the identical
  temp-write/verify(full 140-byte encoding, corrected this round — see
  above)/atomic-rename/accurate-result hardening as
  `saveChannels()`/`saveContacts()`, changing its
  signature to return `bool`.

  **Report the failure AND roll back — not one or the other, and in a
  specific order relative to hardware side effects** (critique
  high-priority #3, round twenty-five, correcting a real gap in this
  same fix from two rounds back: "report `ERR_CODE_FILE_IO_ERROR` or
  roll back" as alternatives leaves a real bad state reachable —
  reporting failure while a changed radio/power/security preference
  stays live in RAM is exactly the "failed durably, succeeded until
  reboot" behavior this design already rejected for channels, just
  reintroduced here by treating the two responses as substitutes for
  each other instead of both required): the correct sequence is
  **snapshot the affected preference fields, persist first, apply any
  hardware side effect (radio retune, power setting, etc.) only after
  persistence succeeds; on a failed persist, restore the RAM snapshot
  and report the error** — never the reverse order (apply-then-persist),
  since that's what creates the live-but-unpersisted state in the first
  place. **Audit every `savePrefs()` call site by grep, not by
  re-deriving the list from this document** (design correction #2, two
  rounds back — over a dozen call sites currently exist, most followed
  by an unconditional `writeOKFrame()`/`RESP_CODE_OK`): each command
  caller either applies this snapshot-persist-then-side-effect ordering
  itself, or — preferable where call sites share a similar shape —
  implement one shared preference-transaction helper (matching
  `CMD_IMPORT_PRIVATE_KEY`'s existing pattern of checking
  `saveMainIdentity()`'s result before applying `self_id = identity`,
  confirmed already correctly structured this way, generalized into a
  reusable helper rather than fixing each call site independently and
  risking drift between them) that every command caller goes through.
  **Non-command (background/internal) callers of `savePrefs()`, if any
  exist once the audit runs, need an explicit retry-or-log policy
  stated for them specifically** — silently discarding the new `bool`
  result at a call site with no user-facing response to attach an error
  to is not an acceptable default just because there's no obvious
  response channel. **The
  validator and `DataStore::loadPrefsInt()` (the *ordinary*, non
  -migration load path) must share this exact same length-aware decoder**
  (design correction #3, two rounds back) — `loadPrefsInt()` today
  ignores every `read()`'s return value and has no length awareness at
  all, an identical pre-existing gap on the everyday boot path, not just
  migration; fixing only the migration-time copy while leaving ordinary
  startup loading un-hardened would let migration accept a file normal
  startup would interpret differently (or not validate at all). Per-field
  *semantic* range checks (valid `sf`/`cr`/`bw` LoRa parameter ranges,
  etc.) are explicitly **out of scope for this fix** and can remain a
  separate future hardening step — this fix is about structural
  (length/full-read) compatibility, which cannot be deferred the way
  semantic bounds can.

  **This shared decoder needs a result contract of its own, not just
  internal correctness** (critique high-priority #2, round thirty:
  structural validation is not complete until the caller can act on it).
  Currently `DataStore::loadPrefs()`/`loadPrefsInt()` return `void`, and
  `MyMesh::begin()` (`MyMesh.cpp:905-934`, confirmed by rereading the
  actual sequence this round) sets `_prefs` fields to defaults, calls
  `_store->loadPrefs(_prefs, sensors.node_lat, sensors.node_lon);`
  without capturing anything, then unconditionally runs pref
  -sanitization on whatever is now in `_prefs` — the identical gap
  already fixed for identity below (design correction #1, round
  twenty-three: propagate an explicit load state, not a `bool`), just
  not yet applied here. An `INVALID`/`AMBIGUOUS`-detecting decoder
  accomplishes nothing if ordinary boot can't distinguish "decoded" from
  "silently substituted defaults" — exactly the behavior critique
  describes as "behaviorally a preference reset even if the invalid file
  remains on disk."

  **Fix — the same explicit-result pattern used for identity, extended
  with an `AMBIGUOUS` case specific to preferences' length-keyed
  decoding**:
  ```cpp
  enum class PrefsLoadResult { ABSENT, VALID, INVALID, AMBIGUOUS, IO_ERROR };
  PrefsLoadResult DataStore::loadPrefsInt(const char *filename, NodePrefs& prefs, double& node_lat, double& node_lon);
  PrefsLoadResult DataStore::loadPrefs(NodePrefs& prefs, double& node_lat, double& node_lon);
  ```
  `ABSENT`: neither `/new_prefs` nor the legacy `/node_prefs` exists —
  compile-time defaults are the correct, intentional behavior, not a
  degradation. `VALID`: file exists, its length matches a known layout,
  and every field for that layout completes a full-size read. `INVALID`:
  file exists but its length matches no known layout, or a full-size
  read failed partway. `AMBIGUOUS`: length matches more than one known
  layout and neither the non-overlapping-range disambiguation signal
  above nor any other rule resolves it. `IO_ERROR`: the read attempt
  itself couldn't complete this attempt (filesystem busy, hardware
  hiccup) — distinct from a confirmed bad file, retried a small bounded
  number of times within the same boot before being treated as a genuine
  `IO_ERROR`, mirroring the transient-vs-confirmed distinction already
  established for `loadMainIdentity()` below.

  **Product policy for `INVALID`/`AMBIGUOUS`/`IO_ERROR` — this design
  chooses fail-closed-with-diagnostic over degraded-defaults** (critique
  high-priority #2, round thirty, resolving the explicit policy choice
  it asks for): preserve the on-disk file untouched (never overwritten
  by a subsequent save while in this state), run this boot on
  compile-time defaults in RAM only (the firmware must still boot and
  the radio must still come up — refusing to run at all is not on the
  table for a preferences problem the way it might be for a genuinely
  ambiguous *identity*), and set a new `_prefs_load_degraded` flag on
  `MyMesh` that (1) is surfaced through `CMD_DEVICE_QUERY`'s existing
  response (a new flag bit, so the companion app can show a diagnostic
  rather than silently displaying defaults as the node's saved
  configuration) and (2) makes every `savePrefs()` call site (audited by
  grep, same as above) refuse to run and report
  `ERR_CODE_FILE_IO_ERROR` while the flag is set, **unless** the
  specific save is the operator's explicit confirmed reset (a narrow
  companion command/flow reusing the same confirmed-acknowledgment shape
  already established for the identity-recovery binary-import path, not
  a new pattern) — this is what "prohibit automatic preference saves
  until the operator confirms reset or a later read succeeds" (critique's
  own wording) means mechanically: an explicit gate on the write path,
  not just a comment. **One lifecycle for this flag, stated once here so
  nothing below can drift from it** (critique high-priority #3, round
  thirty-four — this sentence previously said the flag clears "the
  moment" the operator confirms a reset, which the terminal-state design
  below directly contradicts; corrected to match the design that
  actually ships, not left as two different claims in the same
  document): confirming a reset does **not** clear this flag — it
  persists fresh defaults and sets a separate `_prefs_reset_reboot_pending`
  terminal state (below), and only a *subsequent* boot's `loadPrefs()`
  returning `VALID` clears `_prefs_load_degraded` — whether that
  `VALID` load follows a confirmed reset's reboot or an operator
  manually replacing the file makes no difference to this flag; either
  way it is not sticky across a successful load. Both
  `_prefs_load_degraded` and `_prefs_reset_reboot_pending` start `false`
  at construction. `MyMesh::begin()`'s call site changes from
  the current unconditional `_store->loadPrefs(_prefs, sensors.node_lat,
  sensors.node_lon);` (`MyMesh.cpp:926`) to capturing and branching on
  this result before the existing pref-sanitization code runs; `ABSENT`
  and `VALID` proceed exactly as today, the three failure cases set
  `_prefs_load_degraded` first and skip straight to sanitization on
  defaults (sanitization is idempotent on already-valid defaults, so
  running it unconditionally after the branch is still correct). This
  uses the same result type in both the migration-time validator and
  ordinary `loadPrefsInt()`, per critique's explicit requirement ("use
  the same result in migration validation and ordinary `loadPrefs()`")
  — there is exactly one decoder and exactly one result enum, not a
  parallel pair. This is also what `/new_prefs`'s migration branch 4
  below means concretely by "fail closed, retain both files, and do not
  reinitialize preferences": destination-side resolves to `INVALID`/
  `AMBIGUOUS`/`IO_ERROR` via this same enum, `_prefs_load_degraded` is
  set, and neither file is touched.

  **The operator-confirmed preference-reset recovery operation, fully
  specified, not left as "a narrow companion command/flow"** (critique
  high-priority #1, round thirty-one: an unrecoverable-without-manual
  -file-replacement state is not acceptable, and the previous round left
  every mechanical detail open). A new command, `CMD_RESET_PREFS = 66`
  (the next free id — confirmed by `grep`, current highest is
  `CMD_SEND_RAW_PACKET = 65`), **scoped to `/new_prefs` only** — it does
  **not** call `formatFileSystem()` and does **not** touch contacts,
  channels, message history, or `/_main.id` (unlike `CMD_FACTORY_RESET`,
  confirmed at `MyMesh.cpp:1896-1906`, which wipes the entire
  filesystem — reusing that command's *pattern*, not that command
  itself, since a whole-device wipe is a much larger, unrelated
  operation this fix must not conflate with "my preferences file is
  stuck"). Payload confirmation reuses the same shape
  `CMD_FACTORY_RESET` already uses: `memcmp(&cmd_frame[1], "reset", 5)
  == 0` required, `len >= 1 + 5`, anything else rejected outright — no
  partial parse. **Two independent gates, not one** (critique's own
  "prevents accidental remote preference loss" ask): (1) the magic-bytes
  payload above, and (2) the command is only accepted while
  `_prefs_load_degraded` is actually set — if a client sends
  `CMD_RESET_PREFS` while preferences are already `VALID`, reject with
  the existing `ERR_CODE_BAD_STATE` (`MyMesh.cpp:133`, already defined,
  reused rather than adding a redundant new code) rather than silently
  discarding a perfectly good configuration.

  **The reset cannot actually call the public `MyMesh::savePrefs()` path
  described above — that wrapper returns `DEGRADED_LOCKED` with zero
  datastore calls precisely when `_prefs_load_degraded` is set, which is
  the exact state the reset only ever runs in** (critique high-priority
  #1, round thirty-two — a genuine self-contradiction: the previous
  round specified the reset write go through "the same hardened
  `savePrefs()`," never noticing that its own gate on that same function
  makes the call a guaranteed no-op in the one state it's invoked from).
  **Fix — three explicit layers, not a `force` flag on the public
  wrapper** (a bypass parameter on `MyMesh::savePrefs()` would let any
  ordinary caller opt out of the safety gate by accident; the layering
  below makes that structurally impossible instead): `DataStore::
  savePrefs()` (`DataStore.cpp:241-277`, already hardened to a `bool`
  temp-write/verify/atomic-rename result earlier in this section) stays
  exactly as it is — it already has, and always had, zero knowledge of
  `_prefs_load_degraded`; that flag is purely a `MyMesh`-level concept.
  No rename needed here (unlike an example naming in critique) — keeping
  the real source function's existing name avoids diverging the plan
  from the actual `DataStore.cpp` symbol for no structural benefit; the
  "atomic primitive with no degraded-state knowledge" layer critique
  asks for already exists at this level, verified by rereading its
  signature. The public `MyMesh::savePrefs()` (ordinary mutation
  callers) keeps exactly the gate specified above: `DEGRADED_LOCKED`
  immediately if the flag is set, otherwise delegate to `DataStore::
  savePrefs()` and translate its result. A new
  `MyMesh::resetPrefsToDefaultsConfirmed()` is the only bypass — public
  in the C++ sense (`UITask` is a separate class and must be able to
  call it directly for the physical trigger below, so it cannot be
  `private`), but narrow by naming and by contract: it performs no
  confirmation of its own and assumes the caller already gated on its
  own trigger's confirmation step, the same convention this design
  already uses for `CMD_IMPORT_PRIVATE_KEY`'s existing handler (also a
  public `MyMesh` method callable by any code that has already validated
  its own preconditions, not a wire command in itself). It is the only
  bypass of the ordinary `MyMesh::savePrefs()` gate: builds a
  fresh `NodePrefs` (and reset `node_lat`/`node_lon`) via the shared
  `initializeDefaultPrefs()` helper below in a local scratch object,
  calls `_store->savePrefs(scratch, lat, lon)` **directly** — never
  through the public wrapper, so the degraded gate is never in the call
  path at all rather than being satisfied or skipped.

  **What happens after that successful write needs its own fix — see
  high-priority #3 below; `resetPrefsToDefaultsConfirmed()` does *not*
  adopt the scratch values into live `_prefs` or clear
  `_prefs_load_degraded` itself**, since doing either before reboot is
  exactly the bug that round finds. On a successful write it instead
  sets a new terminal `_prefs_reset_reboot_pending` flag and returns
  success; on failure it changes nothing and returns failure. Both
  `CMD_RESET_PREFS`'s handler and the physical on-device trigger below
  call this one helper and nothing else — there is exactly one reset
  persistence path, just two different "finish" functions layered on
  top of it (below). Add a test asserting an ordinary
  `MyMesh::savePrefs()` call remains `DEGRADED_LOCKED` (zero
  `DataStore::savePrefs()` calls) while, in the same degraded state, the
  confirmed reset reaches exactly one `DataStore::savePrefs()` call and
  succeeds.

  **`resetPrefsToDefaultsConfirmed()` needs one real source of truth for
  what "defaults" means — "a fresh `NodePrefs`" was never actually
  well-defined** (critique high-priority #2, round thirty-three: a
  `NodePrefs` has no constructor, and the real default-assembly is
  currently scattered across three places, confirmed by reading each
  directly — `MyMesh::MyMesh()`'s ctor body, `MyMesh.cpp:870-888`,
  `memset`s `_prefs` then sets `airtime_factor`/`node_name`
  ("NONAME")/`freq`/`sf`/`bw`/`cr`/`tx_power_dbm`/`gps_enabled`/
  `gps_interval`/`rx_boosted_gain` (the last behind a build-flag
  conditional); `MyMesh::begin()`, `MyMesh.cpp:904-923`, later
  overwrites `node_name` from `ADVERT_NAME` or a hex encoding of the
  now-loaded identity's public key, and sets `default_scope_name`/
  `default_scope_key` from `DEFAULT_FLOOD_SCOPE_NAME` if that build flag
  is set; and `node_lat`/`node_lon` are not `NodePrefs` members at all —
  confirmed in `NodePrefs.h` — they're separate `double&` parameters
  `DataStore::savePrefs()`/`loadPrefs()` take alongside the struct,
  currently backed by `sensors.node_lat`/`node_lon`. A literal "build a
  fresh `NodePrefs`" in the reset helper, as the previous round left it,
  would persist uninitialized/zero-default bytes for every field this
  three-stage sequence actually sets, silently diverging from a real
  fresh-boot device's defaults.

  **Removing the constructor's defaults block entirely, as the previous
  round specified, leaves `_prefs` without any identity-independent
  baseline for exactly the one boot state that most needs one**
  (critique high-priority #1, round thirty-four): this design's own
  identity-recovery contract (below) returns `IDENTITY_RECOVERY_REQUIRED`
  from `begin()` *before* any identity is confirmed valid, yet still
  requires `setup()` to bring up the companion transport unconditionally
  so the recovery command stays reachable — and `setup()` (confirmed at
  `main.cpp:160,239`) reads `the_mesh.getNodePrefs()->node_name` for the
  BLE advertising name and passes the whole `NodePrefs*` to
  `ui_task.begin()` regardless of the boot result. A version of
  `initializeDefaultPrefs()` that is only ever called *after* a
  confirmed-valid identity, as the previous round specified, is never
  reached at all on the recovery path — `_prefs` would carry only
  whatever `MyMesh`'s static storage duration zero-initializes it to
  (not literally undefined behavior for this global instance, but still
  an empty node name and zeroed radio/GPS/PIN fields presented as real
  device state to the app and the advertising stack, which is a real
  functional defect regardless of the UB technicality).
  **Fix — split into an identity-independent baseline and an
  identity-dependent overlay, not one function gated entirely behind a
  valid identity**. **The previous round's constructor helper still
  reached across a global-initialization-order hazard it never checked
  for** (critique high-priority #2, round thirty-five: it passed
  `sensors.node_lat`/`node_lon` by reference into constructor-time code,
  but `sensors` (confirmed at `variants/wio-tracker-l1-promicro/
  target.cpp:14`, `EnvironmentSensorManager sensors = ...`) and
  `the_mesh` (`examples/companion_radio/main.cpp`) are globals in two
  separate translation units — C++ only orders dynamic initialization
  *within* one translation unit; across units it is unspecified, so
  `the_mesh`'s constructor could run before `sensors`'s own constructor
  has executed, writing through a reference into not-yet-constructed
  memory, and even where link order happens to cooperate, `sensors`'s
  own subsequent construction could silently overwrite whatever the
  constructor just wrote):
  ```cpp
  void MyMesh::initializeBaselineDefaultPrefs(NodePrefs& prefs);
  void MyMesh::applyIdentityDependentPrefDefaults(NodePrefs& prefs, const mesh::LocalIdentity& id);
  void MyMesh::initializeDefaultPrefs(NodePrefs& prefs, double& lat, double& lon, const mesh::LocalIdentity& id) {
    initializeBaselineDefaultPrefs(prefs);
    applyIdentityDependentPrefDefaults(prefs, id);
    lat = 0.0; lon = 0.0;
  }
  ```
  **Fix**: `initializeBaselineDefaultPrefs()` takes only `NodePrefs&` —
  no `lat`/`lon` parameters at all, and touches nothing outside
  `MyMesh`'s own storage, so it is safe to call from `MyMesh`'s
  constructor regardless of cross-translation-unit initialization order.
  It sets exactly the constructor's current field list — `memset`,
  `airtime_factor`/`node_name` ("NONAME," or `ADVERT_NAME` if that build
  flag is set)/`freq`/`sf`/`bw`/`cr`/`tx_power_dbm`/`gps_enabled`/
  `gps_interval`/`rx_boosted_gain` — and needs no identity either.
  `applyIdentityDependentPrefDefaults()` is unchanged from the previous
  round: overwrite `node_name` with a hex encoding of `id.pub_key`
  **only if `ADVERT_NAME` is not defined**, and derive
  `default_scope_name`/`default_scope_key` from `DEFAULT_FLOOD_SCOPE_NAME`
  if set. **The constructor keeps a call to
  `initializeBaselineDefaultPrefs(_prefs)`** — restored, not removed —
  so `_prefs` itself is always well-defined from the moment `the_mesh`
  exists, before identity load is even attempted; this is still what
  makes `IDENTITY_RECOVERY_REQUIRED` safe to return early, and it no
  longer touches `sensors` at all. **Coordinate zeroing moves to the
  start of `MyMesh::begin()`, before the fallible identity branch** —
  by the time any function *body* runs (as opposed to global
  constructors), every translation unit's globals are guaranteed fully
  constructed, so `sensors.node_lat = 0.0; sensors.node_lon = 0.0;`
  there is safe in a way the constructor-time version never was; this
  also means a device that boots straight into
  `IDENTITY_RECOVERY_REQUIRED` still gets sane zeroed coordinates, not
  just sane baseline prefs, closing the same class of gap for
  coordinates that the previous round closed for `NodePrefs` itself.
  `MyMesh::begin()` then calls `applyIdentityDependentPrefDefaults(_prefs,
  self_id)` once identity load/generation actually succeeds (replacing
  its own inline node_name/scope block one-for-one), immediately before
  `loadPrefs()` may overwrite these values with a persisted file.
  `resetPrefsToDefaultsConfirmed()` — which always runs post-boot, with
  both a confirmed-valid `self_id` and fully-constructed globals already
  in hand, and needs a complete fresh object with no prior baseline
  applied — calls the composed `initializeDefaultPrefs()` wrapper (which
  *does* still take `lat`/`lon` by reference, safely, since it only ever
  runs at runtime against its own local scratch `double`s, never at
  global-construction time) on its scratch object and scratch
  coordinates, which is exactly the same sequence of calls the
  constructor-then-`begin()` path already makes on a genuine fresh boot,
  preserving the single-source-of-truth/byte-for-byte-equivalence
  guarantee the previous round intended. **Add a local, non-global
  `MyMesh` construction test** (critique's own ask): construct a
  `MyMesh` as a plain stack/local object in a host test (not the global
  `the_mesh`), asserting `initializeBaselineDefaultPrefs()`'s effects
  are fully observable immediately after construction with no dependency
  on link order or other globals' construction — proving constructor
  correctness doesn't accidentally depend on the exact hazard just
  removed.
  **Add an identity-recovery boot fixture** (critique's own ask):
  simulate `begin()` returning `IDENTITY_RECOVERY_REQUIRED`, then assert
  `getNodePrefs()->node_name` is a valid null-terminated string (the
  baseline default, not empty/garbage) and that `CMD_DEVICE_QUERY`
  answers with sane baseline values rather than reading anything left
  set only by the identity-dependent phase. Add a byte-for-byte test asserting a reset-generated
  140-byte `/new_prefs` file equals a fresh-boot-generated one for the
  same build flags and identity — the concrete way to prove there is
  exactly one default-assembly path, not two that can drift apart.

  **The recovery fixture above checks baseline *values* but not
  reported preference *status* — and `_prefs_load_degraded` starting
  `false` means an identity-recovery boot that never reaches
  `loadPrefs()` at all reports byte 82 as `0`, "known healthy," which is
  the exact unknown-versus-healthy ambiguity this field exists to
  remove, recreated one layer up** (critique high-priority #2, round
  thirty-six: confirmed by tracing the actual sequence —
  `MyMeshBeginResult::IDENTITY_RECOVERY_REQUIRED` returns from `begin()`
  *before* `applyIdentityDependentPrefDefaults()`/`loadPrefs()` ever run,
  per the ordering fixed two rounds ago, so `/new_prefs` is never opened
  or validated in this state at all; `CMD_DEVICE_QUERY` is explicitly
  one of the two commands recovery mode still answers, so a companion
  app polling status mid-recovery would read a false "preferences OK").
  **Fix — reuse the length-gated-absence mechanism already built, rather
  than adding a third wire-visible value**: while
  `_identity_recovery_mode` is set, `CMD_DEVICE_QUERY`'s response
  builder simply does not append byte 82 at all (the frame stays 82
  bytes even though `FIRMWARE_VER_CODE` reports 14) — this is not a
  special case bolted on, it is the same "trailing field absent means
  status unavailable" contract the length-gated client parser
  (`frame_len >= 83 && fw_ver >= 14`) already implements correctly for
  every other reason a byte might be missing, applied to one more
  genuine case of "not actually checked yet." A client that already
  respects that gate reports "unavailable," which is the honest answer,
  with no new client-side logic required at all. **Add a combined
  identity-recovery fixture with three preference-file states behind
  it** (critique's own ask): valid, invalid, and unreadable
  `/new_prefs`, each simulated underneath a forced
  `IDENTITY_RECOVERY_REQUIRED` boot — asserting all three produce an
  identical 82-byte `CMD_DEVICE_QUERY` response (byte 82 never
  appended, regardless of what the untouched file on disk actually
  contains), so none of the unchecked cases can be read as healthy.

  **`writeOKFrame()` cannot provide the completion token the original
  reboot sequencing called for** (critique high-priority #2, round
  thirty-two): confirmed directly at `MyMesh.cpp:148-152` —
  `writeOKFrame()` returns `void` and calls the legacy `_serial->
  writeFrame()`, which this design's own `tryEnqueue()` fix enqueues
  with token `0` and never places on the completion FIFO. Reusing
  "`pollSendCompletion()` → `SENT_FULL`" against a call that structurally
  can never produce a token would make the reset always fall through to
  the `IDENTITY_RECOVERY_ACK_TIMEOUT_MS` degraded path, even when the OK
  frame sent immediately. **Fix**: add `SendResult writeOKFrameChecked()`
  (mirroring `writeFrameChecked()`'s own result type, not a new shape),
  used for every response whose completion is meant to gate a reboot.
  On BLE, a `QUEUED` outcome stores its nonzero token and the reboot is
  scheduled from the same completion/timeout poll used for identity
  recovery; on synchronous USB, an `ACCEPTED` outcome schedules the
  reboot immediately on return, since USB's `writeFrameChecked()`
  contract (established above) only ever returns after the write fully
  completes or the device has already reset — there is no async
  interval to poll on that transport. On an outright `REJECTED_*`
  outcome, the persisted reset has already succeeded regardless (the
  datastore write happened first, before any response is sent) — log
  the send failure, apply the same degraded/unconfirmed-reboot framing
  already used elsewhere rather than waiting on a token that will never
  exist.

  **Clearing `_prefs_load_degraded` and adopting the reset defaults into
  live `_prefs` before the acknowledgement/reboot completes reopens
  ordinary preference writes during that exact window** (critique
  high-priority #3, round thirty-three — a real, live bug in the
  previous round's own sequence, not a hypothetical: `MyMesh::loop()`'s
  companion-command dispatch keeps running normally while a later tick
  polls `pollSendCompletion()` for the OK response, by design, the same
  way it does for identity recovery's own confirmed reboot — up to
  `IDENTITY_RECOVERY_ACK_TIMEOUT_MS = 5000` ms of normal dispatch could
  elapse between "defaults persisted, flag cleared" and "device actually
  reboots," during which an ordinary preference command would now
  succeed against an already-clear flag and overwrite the just-reset
  file before reboot activates it). **Fix: treat successful reset
  persistence as a terminal boot state, not a live one** — add
  `_prefs_reset_reboot_pending` (set only by
  `resetPrefsToDefaultsConfirmed()` on a successful write, per above;
  `_prefs_load_degraded` itself is left untouched at this point).
  Extend the existing central command-dispatch gate (the same
  `cmd_frame[0] == ...` entry-point check that already handles
  `_identity_recovery_mode`, `MyMesh.cpp:1009` onward) to also reject
  every command except the response completion itself while this new
  flag is set — reusing `ERR_CODE_BAD_STATE`, the same code
  `CMD_RESET_PREFS` already returns when called out of turn, rather than
  adding a redundant one — optionally still permitting `CMD_DEVICE_QUERY`
  so the app can keep observing device state. No ordinary
  `MyMesh::savePrefs()` call can reach the datastore during this window
  regardless, since `_prefs_load_degraded` is still set (unchanged) —
  the dispatch gate is the belt, the still-set degraded flag is the
  suspenders. Two small "finish" functions sit on top of the shared
  persistence helper, matching the two trigger paths' genuinely
  different acknowledgement needs: `finishConfirmedResetCompanion()` —
  called by `CMD_RESET_PREFS`'s handler after
  `resetPrefsToDefaultsConfirmed()` returns success — sends the response
  via `writeOKFrameChecked()` and schedules reboot from its
  completion/timeout poll, exactly as described above;
  `finishConfirmedResetPhysical()` — called by the on-device screen's
  confirm handler below — has no response to send at all and calls
  `board.reboot()` immediately. Neither finish function nor anything
  else clears `_prefs_load_degraded` or adopts the scratch values into
  live `_prefs` — that happens implicitly and safely on the *next* boot,
  when `loadPrefs()` reads the now-valid freshly-written file and
  resolves to `PrefsLoadResult::VALID` on its own, the same natural
  clearing path already specified for "a later boot's `loadPrefs()`
  returns `VALID` on its own" above — reset no longer needs its own
  separate live-adoption step, since a reboot is coming either way and
  ordinary boot already knows how to load a valid file. Add a test that
  sends an ordinary preference-mutating command after
  `resetPrefsToDefaultsConfirmed()` succeeds but before the companion
  acknowledgement completes, asserting it is rejected with
  `ERR_CODE_BAD_STATE` and that no second `DataStore::savePrefs()` call
  occurs.

  **Also expose an equivalent on-device physical path**, not only the
  companion-app command (critique's explicit "or explicit physical
  confirmation" alternative): while `_prefs_load_degraded` is set, the
  on-device settings menu shows a "Reset preferences" action (only
  visible/enabled in this state) that, on explicit confirm-dialog
  acceptance, calls `resetPrefsToDefaultsConfirmed()` and, only on a
  successful result, `finishConfirmedResetPhysical()` — the same single
  persistence helper `CMD_RESET_PREFS`'s handler calls, per
  above, so behavior can't drift between the two trigger paths; see the
  dedicated screen spec below for the UI side of this trigger.

  **The physical path, made mechanical, not left as "a settings menu
  action"** (critique high-priority #4, round thirty-two: `ui-handheld`
  has no existing confirmation-dialog abstraction or reset screen to
  reuse, confirmed by grepping for both — the closest existing pattern
  is `RenameNodeScreen`'s `FormScreen` built from `TextFieldWidget` +
  two `ActionWidget`s, and `ContactDetailScreen`'s use of `LabelWidget`
  for static informational text, both at `ui-handheld/UITask.cpp`).
  **Add `MyMesh::arePrefsDegraded() const { return
  _prefs_load_degraded; }`** — a small public getter, the same shape as
  every other `MyMesh`-owned boot-state flag this UI layer already reads
  (not a new pattern). **Add a `ResetPreferencesScreen` class**, built
  the same way as `RenameNodeScreen` — a `FormScreen` over two
  `LabelWidget`s (a fixed warning line, e.g. "Preferences invalid.
  Reset to defaults?") and two `ActionWidget`s ("Confirm"/"Cancel") —
  with the `Widget*` array **set in the constructor's initializer list,
  not the constructor body**, matching `RenameNodeScreen`'s own existing
  ctor exactly (this codebase has a confirmed, previously-fixed bug
  class where a `Widget*` array set in the body instead of the
  initializer list crashes on every boot, once the owning class also
  holds a `FormScreen` member — the ordering matters because `FormScreen`'s
  own ctor reads `_widgets[i]` immediately, before the body of the
  outer class's ctor ever runs). **`doConfirm(void* ctx)`'s exact
  sequence, pinned mechanically rather than described as "reboots" in
  prose** (critique high-priority #4, round thirty-three: the previous
  round's own text asserted the persistence helper "already schedules a
  reboot on success," which was never actually true —
  `resetPrefsToDefaultsConfirmed()` only persists and, per the fix
  above, sets `_prefs_reset_reboot_pending`; nothing reboots unless
  something explicitly calls `finishConfirmedResetPhysical()` — a
  literal implementation of the previous round's description would
  leave the operator stranded on the confirmation screen after a
  successful reset):
  ```cpp
  static void doConfirm(void* ctx) {
    ResetPreferencesScreen* self = (ResetPreferencesScreen*)ctx;
    if (the_mesh.resetPrefsToDefaultsConfirmed()) {
      the_mesh.finishConfirmedResetPhysical();  // calls board.reboot(), does not return
    } else {
      self->showFailureAlert();  // IO_ERROR/NO_SPACE wording, matches the other UI rollback alerts above
      // remain on this screen -- no pop(), no reboot; operator can retry
    }
  }
  ```
  `doCancel(void* ctx)` is `self->_nav->pop()`, identical to
  `RenameNodeScreen::doCancel()`.
  **Menu placement**: add one new, always-present entry to the existing
  static `root_items[]` array (`ui-handheld/UITask.cpp:897`, growing
  from 11 to 12) rather than dynamically resizing the root menu — this
  codebase's existing comment on `ContactListScreen` (`UITask.cpp:667
  -668`) explicitly notes dynamic item counts are a deliberately heavier
  mechanism used only where the count *must* vary (contacts); gating
  visibility through a static entry's `onEnter` handler instead is
  simpler and matches the root menu's own existing all-static
  convention. `act_reset_prefs(void* ctx)`, following the existing
  `act_rename_node`-style free-function pattern, checks
  `the_mesh.arePrefsDegraded()`: if true, push `ResetPreferencesScreen`;
  if false, show a brief informational alert ("Preferences OK") and do
  **not** navigate anywhere — the entry is always visible in the menu
  list (this widget set has no per-item visibility flag to hide it with)
  but is inert unless the state it exists for is actually present.
  **`CMD_DEVICE_QUERY`'s exposure of the flag, exact placement — and the
  previous round's "v13+" label was simply wrong** (critique
  high-priority #1, round thirty-three: confirmed directly at
  `MyMesh.h:8`, `#define FIRMWARE_VER_CODE 13` — firmware protocol
  version 13 is not a future version this fix introduces, it is the
  version already shipping today, ending at byte 81. Labeling the new
  byte "v13+" gives a client no way to tell an old, genuinely-shipped
  82-byte v13 packet apart from a new 83-byte one — both self-report as
  "v13," and the field is not universally present in either). **Fix,
  taking critique's preferred option**: bump `FIRMWARE_VER_CODE` to
  `14`. Audited every `app_target_ver` branch in `MyMesh.cpp` (three
  call sites, all `>= 3`) — none are affected by this bump, since
  `app_target_ver` is a separate value the *app* declares it
  understands, not `FIRMWARE_VER_CODE` itself, which is purely reported
  in the response and never branched on elsewhere in this file.
  `RESP_CODE_DEVICE_INFO`'s existing builder (`MyMesh.cpp:1009-1026`)
  currently ends with `out_frame[i++] = _prefs.path_hash_mode; // v10+`
  — a new byte is appended immediately after it (`out_frame[i++] =
  _prefs_load_degraded ? 1 : 0; // v14+`), following the exact same
  unconditional-append convention this same function already uses twice
  (`client_repeat` v9+, `path_hash_mode` v10+ are written
  unconditionally, not gated on `app_target_ver`); an older companion
  app that only parses up to its own known field count simply never
  reads the extra trailing byte, which is this handler's existing,
  already-working compatibility mechanism for older apps — no new
  mechanism needs inventing here, just extending the established one by
  one field, now correctly labeled against a version number this fix
  itself introduces rather than one that already shipped without it.
  **The client-side parser contract must gate on received length, not
  firmware version, and this section's own fixture naming disagreed
  with itself** (critique high-priority #2, round thirty-four: stating
  the check as "`frame_len >= 83` (or `fw_ver >= 14`)" presents length
  and version as interchangeable alternatives, but `fw_ver` only
  describes what the *firmware* intends to send, never what actually
  arrived — a truncated read, a mid-transfer disconnect, or a malformed
  frame can report `fw_ver == 14` while genuinely delivering only 82
  bytes, and a version-only check would then read one byte past what
  was received; separately, this section called its short-frame fixture
  an "82-byte 'v14 but old-shaped' packet" while the consolidated test
  list two sections below correctly calls the genuinely-deployed old
  firmware's packet "an 82-byte v13 packet" — two different fixtures
  that need two different, non-conflicting names, not one description
  reused loosely for both). **Fix**: require `frame_len >= 83`
  unconditionally before reading byte 82 — length is the memory-safety
  gate and is never optional; `fw_ver >= 14` (or, equivalently, the
  existing degraded-flag semantics) additionally confirms the *field is
  meaningful* once the length check has already passed, so the full
  condition is `frame_len >= 83 && fw_ver >= 14`, not an "or." Any
  shorter frame, regardless of reported version, treats the field as
  unavailable — absence must read as "status unavailable," never a
  synthesized healthy (`0`) value. **Three distinct, consistently-named
  fixtures, not two under one ambiguous description**: a genuine
  82-byte **v13** packet (real, already-deployed firmware, for backward
  -compatibility parsing); an intentionally truncated 82-byte **v14**
  packet (a malformed/short delivery of the new format, purely for
  bounds-safety — this should not occur in practice but the parser must
  not fault or over-read on it regardless); and the valid 83-byte v14
  packet. All three assert byte 82 is only ever read when
  `frame_len >= 83`, and that a client correctly reports "unavailable,"
  never `false`/healthy, for either short-frame case.

  **Document both wire-visible additions in `docs/companion_protocol.md`
  as part of this same implementation step, not deferred** (critique
  high-priority #5, round thirty-two — confirmed by reading the doc this
  round: it already numbers each command under "## Commands" in a
  consistent byte-format/example/response shape, and already has a
  concrete `PACKET_DEVICE_INFO` (0x0D) field table ending at "Byte 81:
  Path hash mode (firmware v10+)" — this is a real, existing table to
  extend, not a gap to newly invent). Add a new numbered command entry,
  "Reset Preferences," following the same format as the existing
  entries: command bytes `0x42 0x72 0x65 0x73 0x65 0x74` (`CMD_RESET_PREFS
  = 66 = 0x42` followed by the 5-byte `"reset"` confirmation payload),
  a note that it is only accepted while the device-info degraded flag
  (below) is set and returns `ERR_CODE_BAD_STATE` otherwise, and
  "Response: `PACKET_OK`/`PACKET_ERROR`, followed by a device reboot on
  success" (matching this doc's existing response-line convention).
  Extend the `PACKET_DEVICE_INFO` table with "Byte 82: Preferences load
  degraded, 0 or 1 (firmware v14+)" immediately after the existing Byte
  81 entry — corrected from "v13+" this round (critique high-priority
  #1, round thirty-three: `FIRMWARE_VER_CODE` is bumped to 14 by this
  same fix specifically so this byte has an unambiguous version to be
  labeled against) — and add the corresponding one-line addition to the
  parsing pseudocode below it, consistent with how `client_repeat`/
  `path_hash_mode` are already parsed there. **The pseudocode itself
  must implement the same `frame_len >= 83 && fw_ver >= 14` conjunction
  already stated as the active contract elsewhere in this document, not
  a length-only shortcut that quietly drops the version half** (critique
  medium-priority #3, round thirty-five — round thirty-four's own fix
  text said "gated on `len(data) >= 83`, not on `fw_ver >= 14` alone,"
  then wrote pseudocode that checked length only, silently dropping the
  conjunction it had just argued for elsewhere in the same document; two
  paragraphs of the same document must not specify two different
  contracts for the same byte). **Fix**: `if len(data) >= 83 and
  fw_ver >= 14: info['prefs_degraded'] = bool(data[82])`, with no
  corresponding key set at all when either condition fails, so a caller
  can distinguish "known healthy" from "unknown" rather than defaulting
  a missing key to `False`. Length remains the non-negotiable
  memory-safety gate (never skipped, regardless of version); the version
  check on top gives the conjunction actual observable meaning rather
  than being redundant with length alone — add an 83-byte **v13**
  fixture (a hypothetical/malformed frame: the right length but an
  old-shipped version number that never legitimately produces it) to
  prove the version half of the check does something: byte 82 is present
  in the buffer but must still be treated as unavailable, since firmware
  reporting v13 never wrote a meaningful value there.

  **Preference-save results must survive to the UI boundary, not stop at
  the datastore** (critique high-priority #2, round thirty-one — the
  rollback rule the previous round established is worthless if the
  RAM/hardware side of a change already applied before the caller learns
  persistence failed). Change the shared public wrapper's signature:
  ```cpp
  enum class PrefsSaveResult { SAVED, DEGRADED_LOCKED, IO_ERROR, NO_SPACE };
  PrefsSaveResult MyMesh::savePrefs();  // was void (MyMesh.h:167)
  ```
  If `_prefs_load_degraded` is set, return `DEGRADED_LOCKED` immediately
  without attempting any write — this *is* the write-side half of "fail
  closed" (the read-side half is the boot-time policy above); otherwise
  delegate to `DataStore::savePrefs()`'s own already-hardened `bool`
  result (established earlier in this section) and translate it into
  `SAVED`/`IO_ERROR`, plus `NO_SPACE` if a `checkCapacity()`-style probe
  (matching `saveContacts()`'s existing tri-state pattern) reports
  insufficient room. **This is only source-compatible for existing
  callers that discard the result — it is not behavior-compatible, and
  compiling unchanged is the wrong bar to judge it by** (critique
  high-priority #3, round thirty-two, correcting the previous round's
  own reasoning here: C++ permits ignoring a non-`void` return value
  without a compile error, but `_prefs_load_degraded` is a *new* failure
  mode this same round introduces — before this design, `savePrefs()`
  could not refuse a write; after it, any caller that mutates RAM/
  hardware state and then discards `DEGRADED_LOCKED` presents a
  successful-looking operation that silently reverts on the next reboot,
  which is exactly the live-but-unpersisted bug this document rejects
  elsewhere, now newly reachable through these callers specifically
  because of this round's own change). This applies beyond `ui-handheld`
  because the preference hardening and the `MyMesh` API it changes are
  **shared, portable-scope code, not gated by `ENABLE_MESSAGE_HISTORY`**
  (per the Feature Gating decision above — `savePrefs()` hardening is
  categorized with `saveChannels()`/`saveContacts()` as a fix that
  applies to every `NRF52_PLATFORM`/`STM32_PLATFORM` variant regardless
  of flag or UI variant, not scoped to this document's message-history
  feature). The three other UI variants sharing this exact function
  (`ui-orig/UITask.cpp:421`, `ui-tiny/UITask.cpp:814,833`, `ui-new/
  UITask.cpp:914,933` — confirmed by `grep`) are therefore in scope for
  this specific fix, corrected from the previous round's "out of scope"
  call, which compared only source compatibility and missed the new
  behavioral hazard. **Fix: update all eight shared `savePrefs()` call
  sites to honor `PrefsSaveResult`**, not just the three in
  `ui-handheld` — updating the callers is smaller and safer than
  building a second, parallel gating mechanism to preserve the old,
  now-unsafe behavior on the other three variants. At minimum, every
  site must roll back its RAM/hardware mutation and skip the success
  acknowledgment on any non-`SAVED` result (the same shape as the
  `ui-handheld` fixes below). **Only `ResetPreferencesScreen` is
  genuinely `ui-handheld`-only — `CMD_RESET_PREFS`, its device-query
  byte, and the underlying `MyMesh` state machine are not, and the
  previous round's claim that they "stay `ui-handheld`-only" was simply
  inconsistent with where that code actually lives** (critique
  high-priority #1, round thirty-five: `CMD_RESET_PREFS`'s handler,
  `resetPrefsToDefaultsConfirmed()`, `finishConfirmedResetCompanion()`,
  and the `RESP_CODE_DEVICE_INFO` byte-82 append all live in shared
  `MyMesh.cpp` command dispatch, the same file **every** companion-radio
  variant compiles — ESP32 and RP2040 included, not just the four UI
  variants — with no `#ifdef` gate proposed anywhere that would exclude
  them from any build. Leaving the claim as written would strand any
  non-handheld device that enters `_prefs_load_degraded` with no
  companion-protocol way to discover or clear the lock. **But "shared
  with every UI variant" is not the same claim as "shared with every
  companion-radio platform," and conflating them creates a second,
  worse problem — confirmed against the Feature Gating section above
  and against `DataStore.cpp`'s own repeated `#if defined(NRF52_PLATFORM)
  || defined(STM32_PLATFORM)` branches (13 occurrences)**: that section
  explicitly scopes shared filesystem hardening — including
  `savePrefs()`'s own temp-write/verify/atomic-rename treatment — to
  `NRF52_PLATFORM`/`STM32_PLATFORM` only, leaving ESP32/RP2040's
  entirely different filesystem backends unchanged. Simply landing
  `PrefsSaveResult MyMesh::savePrefs()` (and `DataStore::savePrefs()`'s
  own `bool`/`PrefsLoadResult` signatures) unconditionally in the shared
  headers, with no platform guard at all, would force ESP32/RP2040 to
  compile against result types their own storage backend never
  produces meaningfully — the exact "every companion-radio variant"
  overreach critique flags, now traced to its precise mechanical cause
  (critique high-priority #1, round thirty-six: a header-level signature
  change is inherently platform-wide unless something explicitly bounds
  it, and nothing did).
  **Fix — one existing, already-established compile-time boundary,
  reused rather than inventing a new capability macro**: every piece of
  the preference-hardening/recovery contract — `DataStore::savePrefs()`/
  `loadPrefs()`'s hardened signatures, `MyMesh::savePrefs()`'s
  `PrefsSaveResult` return, `arePrefsDegraded()`, `_prefs_load_degraded`/
  `_prefs_reset_reboot_pending`, `resetPrefsToDefaultsConfirmed()` and
  its two finish functions, `CMD_RESET_PREFS`'s registration in command
  dispatch, and the byte-82 `RESP_CODE_DEVICE_INFO` append — is wrapped
  in the identical `#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)`
  condition `DataStore.cpp` already uses pervasively, not a new,
  differently-named guard that would be one more boundary to keep in
  sync. **`FIRMWARE_VER_CODE` itself moves behind the same condition**
  (`14` when defined, `13` otherwise) — this is the detail that actually
  closes the loop rather than just moving the ambiguity: if byte 82's
  emission were gated by platform while `FIRMWARE_VER_CODE` stayed a
  single project-wide `14`, an ESP32 build would report v14 while never
  emitting byte 82, recreating the exact version-claims-a-field-that
  -isn't-there bug this whole feature exists to close, just triggered by
  platform instead of by firmware-rollout timing. With both gated
  together, `fw_ver >= 14` remains an accurate, unconditional promise
  that byte 82 is present, regardless of *why* a given build doesn't
  have it. On ESP32/RP2040 (guard absent), `MyMesh::savePrefs()` keeps
  today's `void` signature and existing behavior unchanged, `_prefs_load
  _degraded` does not exist as a concept, `CMD_RESET_PREFS` falls through
  to the dispatcher's existing default `ERR_CODE_UNSUPPORTED_CMD` (no
  special-case handling needed — that's already correct, current
  behavior for any command a given build doesn't implement), and
  `CMD_DEVICE_QUERY` reports `FIRMWARE_VER_CODE = 13` with no byte 82,
  exactly matching a client's existing legacy-v13 handling path.
  `ResetPreferencesScreen` and its `root_items[]` menu entry remain the
  only additionally `ui-handheld`-specific piece **within** the guarded
  platforms — since the other three UI variants have no equivalent
  settings-menu/confirm-dialog infrastructure to hang a physical trigger
  on, the companion-app command is their only recovery path, which is
  sufficient since nothing scopes it away from them. Add protocol
  recovery tests against at least one non-handheld, guard-satisfying
  companion-radio target (degraded lock, `CMD_RESET_PREFS`, and the
  query byte all confirmed reachable and functioning identically there)
  **and** a positive/negative build fixture at the platform boundary
  itself — one ESP32 or RP2040 target confirming it still builds and
  behaves exactly as it does today, reporting `FIRMWARE_VER_CODE = 13`
  with no byte 82 and `ERR_CODE_UNSUPPORTED_CMD` for `CMD_RESET_PREFS` —
  so the guard's absence-side behavior is tested, not just its
  presence-side. Add compile **and** failure-behavior tests for each of
  the four UI variants' `savePrefs()` call sites on guarded platforms,
  not merely a compile check — a compile check alone would pass even for
  the previous round's unsafe discard-the-result version, since C++
  compiles that too.

  **The three confirmed `ui-handheld` call sites, made mechanical**
  (critique's own list, verified this round by reading each function
  directly): **`RenameNodeScreen::doSave()`**
  (`ui-handheld/UITask.cpp:642-649`) — snapshot the old `node_name`
  before mutating it, apply the new value, call
  `PrefsSaveResult r = the_mesh.savePrefs();`; on `SAVED`, pop the screen
  as today; otherwise restore the snapshotted old name, show a short
  failure alert (`DEGRADED_LOCKED` → "Preferences locked, reset
  required"; `IO_ERROR`/`NO_SPACE` → "Save failed"), and do **not** pop
  — the field stays open so the attempt is visibly not silently lost.
  **`toggleGPS()`** (`ui-handheld/UITask.cpp:1264-1283`) — reorder so
  `notify(UIEventType::ack)` and the success `showAlert()` move *after*
  a successful save, not before it as today: apply the new
  `_sensors`/`_node_prefs->gps_enabled` value, call `savePrefs()`; on
  `SAVED`, `notify(ack)` and show the existing success alert; otherwise
  revert both `_sensors->setSettingValue("gps", ...)` and
  `_node_prefs->gps_enabled` to their old values, do **not** notify
  `ack`, and show a distinct failure alert instead. **`toggleBuzzer()`**
  (`ui-handheld/UITask.cpp:1285-1298`) — identical pattern: apply the
  hardware toggle and `_prefs.buzzer_quiet`, call `savePrefs()`; on
  `SAVED`, `notify(ack)` plus the existing alert; otherwise call
  `buzzer.quiet(oldState)` to revert the hardware, restore
  `_node_prefs->buzzer_quiet`, no `ack`, distinct failure alert.
  **Proactive disable layered on top of the reactive rollback above, not
  instead of it** (critique's own suggested simplification): where the
  UI can check `_prefs_load_degraded` before entering an edit flow at
  all (opening `RenameNodeScreen`, the GPS/buzzer toggle menu entries),
  disable the action and show the diagnostic immediately rather than
  performing the mutation and rolling it back — better UX, but the
  rollback path above remains the required correctness backstop for any
  caller that doesn't proactively check, or a race where the state
  changes between the check and the save.

  **The remaining five call sites across `ui-orig`/`ui-tiny`/`ui-new`,
  same rollback shape, confirmed by reading each function directly**
  (critique high-priority #3, round thirty-two): `ui-tiny/UITask.cpp`
  and `ui-new/UITask.cpp` each have a `toggleGPS()`/`toggleBuzzer()` pair
  byte-for-byte identical in structure to `ui-handheld`'s pre-fix
  versions — apply the identical fix described above to both variants'
  copies independently (this is shared logic duplicated per UI variant,
  not a single function to fix once). `ui-orig/UITask.cpp` has no
  separate `toggleGPS()`; its one call site is inside
  `handleButtonTriplePress()` (`ui-orig/UITask.cpp:408-422`), which
  toggles the buzzer directly on a triple-press gesture — apply the same
  pattern: call `savePrefs()` after applying the hardware/RAM change, on
  `SAVED` keep the existing `notify(ack)`/alert-text behavior, otherwise
  call `buzzer.quiet(oldState)` to revert and set a failure alert instead
  of the success one, with no `ack`. None of these three variants have a
  rename screen or any other preference-editing surface beyond these
  buzzer/GPS toggles (confirmed by the `savePrefs()` call-site count
  itself — one each for `ui-orig`, two each for `ui-tiny`/`ui-new`), so
  this closes every remaining call site; no reset-command/settings-menu
  work is needed on these three variants, per the scope note above.

  **Tests for the reset command and the UI rollback contract** (Part E,
  `env:native_history` where the logic is extracted into a pure/fake
  -store-backed unit; `test_ui_handheld` for the widget-level rollback
  behavior, following this document's established split): `CMD_RESET_PREFS`
  fixtures — accepted only while `_prefs_load_degraded` is set, magic
  -bytes payload correct (`ERR_CODE_BAD_STATE` when not degraded even
  with a correct payload; rejected outright with a malformed/short
  payload even while degraded); on success, `_prefs_load_degraded`
  remains set and `_prefs_reset_reboot_pending` becomes set (corrected,
  round thirty-three — the flag does not clear until a *subsequent*
  boot's `loadPrefs()` resolves `VALID` on its own, per the terminal
  -state fix below), `/new_prefs` decodes as `VALID` on that next
  simulated boot's `loadPrefs()`, and contacts/channels/message-history
  fixtures are confirmed byte-for-byte untouched (the scoping guarantee,
  not just the reset itself); on a forced write failure, both flags
  remain in their pre-reset state (`_prefs_load_degraded` set,
  `_prefs_reset_reboot_pending` never set), `ERR_CODE_FILE_IO_ERROR` is
  reported, and no reboot primitive fires.
  `PrefsSaveResult` fixtures — `DEGRADED_LOCKED` returned with zero
  underlying `DataStore::savePrefs()` calls (asserting the short-circuit
  happens before any write attempt, not after a failed one); `SAVED`,
  `IO_ERROR`, `NO_SPACE` each correctly translated from the underlying
  hardened result. UI rollback fixtures, one per confirmed call site —
  `RenameNodeScreen`: save under `DEGRADED_LOCKED` leaves `node_name`
  at its pre-edit value and the screen still open; `toggleGPS()`/
  `toggleBuzzer()`: save failure leaves both the in-RAM preference field
  and the simulated hardware/sensor setting at their pre-toggle values,
  and asserts `notify(ack)` was **not** called — only the failure alert
  was. **Round thirty-two additions**: an ordinary `MyMesh::savePrefs()`
  call while degraded asserts zero `DataStore::savePrefs()` invocations,
  while in the same fixture state a call to
  `resetPrefsToDefaultsConfirmed()` asserts exactly one; a
  `writeOKFrameChecked()` fixture for the reset's companion response —
  `QUEUED` schedules the reboot from a later completion/timeout poll
  (never from inside the handler), a synchronous `ACCEPTED` schedules it
  immediately, and a `REJECTED_*` outcome still reboots on the
  already-logged degraded/unconfirmed path rather than waiting on a
  token that was never generated; a physical-trigger fixture confirming
  `finishConfirmedResetPhysical()` calls `board.reboot()` exactly once,
  only after `resetPrefsToDefaultsConfirmed()` returns success, and with
  no response frame constructed at all; and one rollback fixture per
  remaining call site in `ui-orig` (`handleButtonTriplePress()`) and per
  pair in `ui-tiny`/`ui-new` (`toggleGPS()`/`toggleBuzzer()`), identical
  in shape to the `ui-handheld` fixtures above, plus a compile check for
  all four variants that specifically exercises the failure branch (not
  merely compiles the discarded-result case, which the previous round's
  gap would also have passed).
  **Round thirty-three additions**: a byte-for-byte fixture asserting a
  reset-generated `/new_prefs` file equals a fresh-boot-generated one
  for identical build flags and identity (`initializeDefaultPrefs()`'s
  single-source-of-truth guarantee); a fixture sending an ordinary
  preference-mutating command after `resetPrefsToDefaultsConfirmed()`
  succeeds but before the companion acknowledgement completes, asserting
  `ERR_CODE_BAD_STATE` and zero additional `DataStore::savePrefs()`
  calls during the `_prefs_reset_reboot_pending` window; a
  `ResetPreferencesScreen::doConfirm()` fixture asserting
  `finishConfirmedResetPhysical()` (and therefore `board.reboot()`) is
  called on a successful `resetPrefsToDefaultsConfirmed()` result, and
  that the screen remains open with a failure alert and no reboot call
  on a failed one; and the three `CMD_DEVICE_QUERY` byte-82 fixtures from
  the versioning fix above (the genuine 82-byte v13 packet, the
  intentionally truncated 82-byte v14 packet, and the valid 83-byte v14
  packet — corrected to three consistently-named fixtures, round
  thirty-four), confirming a length-gated (`frame_len >= 83`), not
  version-only, client parser never misreads absence as a
  confirmed-healthy preference state. **Round thirty-five additions**: a
  fourth byte-82 fixture — an 83-byte **v13** packet — asserting the
  version half of the `frame_len >= 83 && fw_ver >= 14` conjunction is
  load-bearing, not redundant with length (byte 82 is present in the
  buffer but must still read as unavailable, since v13 firmware never
  wrote a meaningful value there); a local, non-global `MyMesh`
  construction fixture asserting `initializeBaselineDefaultPrefs()`'s
  effects are fully observable immediately after construction with no
  dependency on `sensors`, link order, or any other global's
  construction; and a protocol recovery fixture built against at least
  one non-`ui-handheld` companion-radio target, confirming
  `_prefs_load_degraded`, `CMD_RESET_PREFS`, and the byte-82 query all
  function identically there — only `ResetPreferencesScreen` remains
  untested outside `ui-handheld`, since it doesn't exist elsewhere.

**Per-store resolution, four cases**:
1. **No `ExtraFS` source**: nothing to do.
2. **Source valid, no primary destination (or destination invalid)**:
   migrate — copy source to an `_fs`-side temp (e.g.
   `/_main.id.mig.tmp`), verify by content **and** by the validator
   above, atomically `rename()` onto the primary destination, then
   remove the `ExtraFS` source. (Matches contacts/channels branch 2.)
3. **Source valid, primary destination also valid — the case the
   previous draft got backwards**: **destination wins**, exactly like
   contacts/channels branch 1 — the live, currently-in-use identity is
   trusted; the leftover `ExtraFS` copy is redundant and is removed in
   the same boot (not left indefinitely — the same convergence reasoning
   already established for contacts/channels' marker precondition
   applies here too). The source is **never** used to overwrite an
   already-valid destination, regardless of content differences — there
   is no recency/version signal in either file to justify picking one
   over the other, so this design does not attempt to.
4. **Source invalid**: never used, regardless of destination state. If
   the destination is valid, the invalid source is simply discarded
   (nothing recoverable in it, a valid copy already exists in the right
   place). **If the destination is also invalid: fail closed, retain
   both files untouched, and do not auto-generate a fresh identity or
   reinitialize preferences** — unlike contacts/channels, where an
   empty-reinit is an acceptable degradation, silently generating a new
   keypair would silently change the node's mesh identity, which this
   design will not do without explicit operator awareness. Surface this
   condition (log/diagnostic) rather than resolving it automatically;
   message-history readiness does not depend on `/_main.id`/`/new_prefs`
   resolution at all (they aren't part of the three history-relevant
   stores), so this failure mode blocks nothing else in this design.

**This "fail closed" policy is worthless unless it survives past
`DataStore::begin()` — and, as this design stood, it didn't: confirmed
directly that `MyMesh::begin()` undoes it two lines later** (critique
high-priority #1, round twenty-three): `if
(!_store->loadMainIdentity(self_id)) { self_id =
radio_new_identity(); ... _store->saveMainIdentity(self_id); }`
(`MyMesh.cpp:894-902`) treats *any* load failure — genuinely absent,
or present-but-invalid, or a transient read error — identically, and
silently generates and saves a brand-new random identity every time.
`loadMainIdentity()`'s current `bool` return value cannot distinguish
these cases even in principle, so migration retaining both files
"unresolved" accomplishes nothing once `MyMesh::begin()` runs moments
later and generates a new identity anyway — the exact silent identity
change this whole fix exists to prevent, just moved one call deeper.

**Fix: propagate an explicit identity-load state end to end, not a
`bool`** (design correction #1, round twenty-three — the distinction
must survive migration, ordinary load, `MyMesh::begin()`, and
diagnostics, not collapse back to a boolean at any point in between):
```cpp
enum class IdentityLoadResult { ABSENT, VALID, INVALID, IO_ERROR };
IdentityLoadResult DataStore::loadMainIdentity(mesh::LocalIdentity& id);
```
`ABSENT` (the file genuinely doesn't exist), `VALID` (exists, exact size,
`readFrom()` succeeds, `isSelfConsistent()` succeeds), `INVALID` (exists
but fails any check above), `IO_ERROR` (couldn't complete the read/size
check this attempt — filesystem busy, hardware hiccup, distinct from a
confirmed bad file, matching this design's established transient-vs
-confirmed distinction used everywhere else — retried a small bounded
number of times, e.g. 3 attempts with a short delay, within the same
boot before being treated as a genuine `IO_ERROR` outcome, since a
one-off transient hiccup shouldn't immediately escalate to a rescue
state). `MyMesh::begin()` **generates a new identity only for confirmed
`ABSENT`, and this generation can itself fail once `IdentityStore::save()`
returns a real result rather than a hardcoded `true`** (critique
high-priority #1, round twenty-five, second half — the previous round
only specified the successful-`ABSENT` case; if the freshly generated
identity fails to persist, proceeding to `READY` anyway would run this
boot on an identity that changes again on the next reboot, an ephemeral
-identity problem in its own right): if `saveMainIdentity()` fails after
`ABSENT`-triggered generation, do **not** proceed to `READY` — return
`IDENTITY_RECOVERY_REQUIRED` (the save failure is presumed transient
-or-capacity-related, matching this design's established `checkCapacity()`
-gated write paths elsewhere, so recovery mode's own retry/diagnostic
path is the correct place for this, not a special third case). For
`INVALID` or the retried-and-still-failing `IO_ERROR`, do **not**
silently proceed with normal startup and do **not** auto-regenerate.

**"Enter a rescue state" needs a mechanical boot result and control-flow
answer, not an implementation-time UX placeholder — this plan's previous
round left exactly that open, and it's not a detail: get the control flow
wrong and either the recovery command needed to fix this is unreachable,
or normal mesh operation runs on an unconfirmed identity anyway**
(critique high-priority #1, round twenty-four, confirmed by rereading the
actual boot sequence): `main.cpp:132-164` runs `radio_init()` →
`store.begin()` → `the_mesh.begin()` (where the identity load happens) →
only *after that returns* → `serial_interface.begin()`/
`the_mesh.startInterface()`, which is what makes `CMD_IMPORT_PRIVATE_KEY`
reachable at all. Blocking/halting inside `MyMesh::begin()` on an invalid
identity would mean the serial/BLE interface — and the recovery command
itself — never comes up. Simply returning and letting `setup()` continue
unchanged would mean `loop()` runs with an unconfirmed `self_id` unless
every transmit/advert/connection-handling path is individually gated —
a much larger, error-prone change this design does not want to take on
piecemeal.

**Fix — a mechanical result plus a single, central gate, not per-path
audits**:
```cpp
enum class MyMeshBeginResult { READY, IDENTITY_RECOVERY_REQUIRED };
MyMeshBeginResult MyMesh::begin(bool has_display);
```
`main.cpp`'s `setup()` calls `serial_interface.begin(...)`/
`the_mesh.startInterface(...)` **unconditionally, regardless of the
result** — the transport must come up either way, since the recovery
command needs to be reachable through it. `MyMesh` stores the result as
`_identity_recovery_mode` (a member flag) and applies it at two points:
(1) `MyMesh::loop()` skips the `BaseChatMesh::loop()` call (the actual
mesh tick — advertising, packet RX/TX processing) entirely while in
recovery mode; (2) the central companion-command dispatcher (the
`cmd_frame[0] == ...` chain, `MyMesh.cpp:1009` onward) gates at its very
top while in recovery mode: only `CMD_DEVICE_QUERY` (so the app can
still detect the device) and `CMD_IMPORT_PRIVATE_KEY` are allowed
through; every other command returns a new, explicit
`ERR_CODE_IDENTITY_RECOVERY_REQUIRED` before its normal handler runs —
one gate at the dispatch entry point, not an audit of every individual
handler.

**Reusing `enterCLIRescue()` unmodified alongside `checkSerialInterface()`
is broken two ways, both confirmed by rereading the actual code this
round rather than assumed from the previous round's design** (critique
high-priority #1, round twenty-five): (1) `MyMesh::loop()`'s current
structure is `if (_cli_rescue) { checkCLIRescueCmd(); } else {
checkSerialInterface(); }` (`MyMesh.cpp:2219-2223`) — **mutually
exclusive**, not both-running as the previous round assumed. Calling
`enterCLIRescue()` sets `_cli_rescue = true`, which means
`checkSerialInterface()` **stops running entirely** — the very
`CMD_IMPORT_PRIVATE_KEY` path this whole fix exists to keep reachable
becomes unreachable the moment CLI rescue activates. (2) `checkCLIRescueCmd()`
exposes its full, unrestricted existing command set — `set pin`,
`rebuild`, `erase`, `rm`, `ls`, `cat`, `reboot` — none of it scoped to
"query/import only." **`rebuild` is actively dangerous here specifically**:
it calls `_store->formatFileSystem()` then unconditionally
`_store->saveMainIdentity(self_id)` (`MyMesh.cpp:2035-2042`) — but
`self_id` is exactly the *unconfirmed* value recovery mode exists because
of; persisting it would write a known-bad identity to disk during the one
state this design has specifically tried hardest to keep from happening.

**Fix, per physical transport this variant's own two build environments
actually use** (confirmed: `wio-tracker-l1-promicro/platformio.ini`
defines `BLE_PIN_CODE` only in the `_ble` env, not `_usb`,
`platformio.ini:46,54` vs. `:22-45` — `main.cpp:159-163`'s
`#ifdef BLE_PIN_CODE` branch means these two builds use genuinely
different physical transports for the companion protocol):
- **`_ble` env**: the companion protocol runs over BLE; the raw hardware
  `Serial`/UART that `checkCLIRescueCmd()` reads from
  (`MyMesh.cpp:2011`, calls `Serial.available()`/`Serial.read()`
  directly, not through `_serial`/`serial_interface`) is a genuinely
  separate physical channel with no collision risk. `MyMesh::loop()`'s
  gating changes from `if/else` to **both, unconditionally, while in
  recovery mode**: `checkSerialInterface()` (BLE, for
  `CMD_IMPORT_PRIVATE_KEY`) **and** a recovery-specific CLI command
  check over `Serial` (not the unrestricted `checkCLIRescueCmd()` — see
  below).
- **`_usb` env**: the companion protocol and CLI rescue would share the
  *same* physical `Serial`/USB stream — a genuine collision, confirmed,
  not something a control-flow change alone fixes. **Recovery mode on
  this build uses the framed companion protocol exclusively** (the
  `CMD_DEVICE_QUERY`/`CMD_IMPORT_PRIVATE_KEY` allow-list above) — CLI
  rescue is not entered at all during identity recovery on this build,
  since the two parsers cannot safely coexist on one stream.

**A genuinely restricted recovery command set, not the existing
unrestricted rescue commands** (design correction #1, two rounds back):
add a new, narrow CLI handler for the `_ble` env's recovery path —
e.g. `checkIdentityRecoveryCLICmd()`, sharing `checkCLIRescueCmd()`'s
line-buffering *mechanics* but **not its buffer** — dispatching to only
two commands: an `import <64-byte-hex-private-key>` command, and
`reboot`.

**The shared `cli_command[80]` buffer cannot hold the import command at
all — confirmed by computing its actual required size, not assumed**
(critique high-priority #3, round twenty-six): `"import "` (7 chars) +
128 hex characters (`PRV_KEY_SIZE * 2` = 64 × 2) + a trailing `\r` +
`checkCLIRescueCmd()`'s own null-terminator-after-last-character
convention (`MyMesh.cpp:2014-2015`, `cli_command[len++] = c;
cli_command[len] = 0;` — needs one byte beyond the last stored
character) = at least 137 bytes, against the existing 80-byte
`cli_command` (`MyMesh.h:222`). Reusing that buffer unmodified would
silently truncate every import attempt before validation, making this
recovery avenue mechanically unusable exactly when it's needed most.
**Fix**: give the new recovery handler its own buffer, sized from a
named constant — e.g. `RECOVERY_CLI_BUFFER_SIZE = (PRV_KEY_SIZE * 2) +
16` (144 bytes, comfortably above the 137-byte minimum) — not a resize
of the shared `cli_command`, since that buffer still serves the
unrestricted rescue set on builds/paths where that remains appropriate.
**Exact-length and hex-character validation, atomic overflow rejection**:
require exactly 128 hex characters after the `"import "` prefix — not
"at least," not accept-and-pad; reject any non-hex-digit character;
if the line exceeds the recovery buffer's capacity, **discard the entire
line and require retyping** — do not force a truncated terminator and
parse whatever fit, the existing `checkCLIRescueCmd()` behavior for
*other* commands but specifically wrong for a value where a truncated
input is silently a different, wrong, and dangerous key rather than a
harmlessly-truncated string. **Wipe the buffer (both the ASCII hex text
and any intermediate raw-byte decode buffer) immediately after use**,
successful or not — this handles raw private key material and shouldn't
linger in RAM. **Route binary (`CMD_IMPORT_PRIVATE_KEY`) and CLI
`import` through one shared helper function** that performs validate
-then-persist-then-report, not two independent implementations of the
same validate/persist logic that could drift apart.

**Pin the successful-import response ordering — persist, then flush a
confirmed response, then reboot, not persist-then-immediately-reset**
(critique high-priority #3, round twenty-six, second half — and
corrected again this round, critique high-priority #2, round
twenty-seven, since the specific flush check proposed didn't measure
what it claimed to): an immediate reset right after queuing a response
frame (`writeOKFrame()` for the binary path; the CLI path's own text
acknowledgment for the text path) can discard a BLE- or USB-queued frame
before it actually transmits, leaving the companion app unable to
distinguish "import succeeded" from "device crashed/disconnected."

**`isWriteBusy()` cannot serve as the flush-confirmation signal it was
proposed as — confirmed by rereading its actual definition, not
assumed**: `SerialBLEInterface::isWriteBusy()`
(`SerialBLEInterface.cpp:404-406`) returns `send_queue_len >=
(FRAME_QUEUE_SIZE * 2 / 3)` — a **congestion hint**, true only once the
queue is mostly full. A single queued acknowledgment frame leaves
`isWriteBusy()` reporting `false` immediately, regardless of whether
`bleuart.write()` has run yet at all. Worse: the queue only actually
drains as a side effect of `checkRecvFrame()` running again
(`SerialBLEInterface.cpp:298` — the same function this design's `Part
C` fix already established handles both send-queue-draining and
inbound-frame-parsing) — a **blocking wait inside the command-dispatch
handler** would prevent that very method from being called again during
the wait, risking a genuine deadlock, not just an inaccurate check. A
fixed delay has the same fundamental problem restated rather than
solved: it isn't confirmation, and it still fails under queue backlog,
retry throttling, or a dropped link.

**Fix, binary path only: use the same `pollSendCompletion()` mechanism
Part C's BLE fix above already introduces, and never block inside the
handler** (design correction #2, two rounds back): persist (verified) →
enqueue the success response via `writeFrameChecked()`, capturing its
`SendToken` in `MyMesh`'s own token-to-action table (Part C's design
above — an unrecognized/discarded token is a valid outcome for every
*other* completion, but this one is tracked) → **return from command
dispatch immediately, without waiting** → on a later `loop()` tick, poll
`pollSendCompletion()`; only once it reports `SENT_FULL` for that token
does the loop trigger the reboot. **Define an explicit timeout/link-loss
path, stated as a deliberate, tested degradation, not silently assumed
away**: since the identity is already durably persisted before this
point, a timeout waiting for `SENT_FULL` (link dropped, app never ack'd
at the transport level) may still reboot without a confirmed
acknowledgment — but this must be an explicit, bounded, logged fallback,
pinned as a named constant, `IDENTITY_RECOVERY_ACK_TIMEOUT_MS = 5000`
(critique high-priority #3, round thirty — five seconds gives a
disconnect-prone BLE link a real chance to drain its queue and complete
before falling back, without leaving the device hung on a truly dead
link; hardware validation may revise it), measured via
`futureMillis()`/`millisHasNowPassed()`, and
tested as its own case, never described as "flush-confirmed" when it
wasn't.

**The CLI recovery path cannot reuse this same mechanism at all — it
runs over a physically different transport with no token/completion
concept, confirmed by tracing which object actually carries each
path's bytes, not assumed symmetric with the binary path** (critique
high-priority #3, round twenty-nine): the binary path travels through
`_serial`, which *is* a `SerialBLEInterface` on the `_ble` build — a
`SendToken` and `pollSendCompletion()` genuinely apply there. The
restricted recovery CLI (Part A's design above) is deliberately on the
**separate raw `Serial` object** — the same one `checkCLIRescueCmd()`
already uses directly (`Serial.print(c)` for echo, etc.), entirely
bypassing `SerialBLEInterface`/`send_queue`/the completion FIFO. Text
written there never receives a `SendToken` and can never produce
`SENT_FULL` from the BLE completion mechanism, because it was never
part of it. **Fix: two separate, explicitly different-strength
completion strategies, not one shared mechanism stretched over both**
(design correction #3, round twenty-nine): the binary path keeps the
`SENT_FULL`-confirmed mechanism above. The CLI path uses a **checked
text write plus `Serial.flush()`, explicitly treated as best-effort, not
confirmed delivery** — `Serial.flush()` on this platform's TinyUSB CDC
implementation only initiates flushing the local FIFO into the USB
endpoint queue; it is not proof the host application has actually read
the bytes, and this design must not claim otherwise. Write the
acknowledgment text with the same short bounded-retry discipline already
established for checked writes elsewhere, call `flush()`, wait a short
**fixed** pinned delay (not a completion signal — an explicit, named
"best-effort settling time"), pinned as a named constant,
`CLI_RECOVERY_ACK_SETTLE_MS = 200` (critique high-priority #3, round
thirty — long enough for TinyUSB CDC to drain its local FIFO into the
endpoint queue on this platform, short enough not to meaningfully delay
recovery; hardware validation may revise it), measured via
`futureMillis()`/`millisHasNowPassed()`, then reboot — using the
identical bounded-degraded-timeout framing
already established for the binary path's own link-loss fallback, not a
stronger guarantee this transport cannot actually provide. Tests for the
CLI path must assert the reboot does **not** happen immediately after
the `print()` call (i.e., the settling delay genuinely elapses first)
and must not assert or rely on any host-receipt confirmation, since none
exists for this transport.

Test every currently-available CLI command against the recovery handler
specifically, confirming the destructive ones are absent, not merely
unreachable by convention. **Buffer-boundary fixtures** (design
correction #3, round twenty-six — derive capacity from the largest
allowed command, test the exact boundary plus one byte on each side):
exactly 128 hex characters — accepted (given a structurally/
cryptographically valid key); 127 — rejected as too short, entire line
discarded; 129 — rejected as too long, entire line discarded, not
truncated-and-parsed; a non-hex character anywhere in the 128-character
span — rejected; **binary-path (`CMD_IMPORT_PRIVATE_KEY`) fixtures**: a
successful import — asserting the response is confirmed via
`pollSendCompletion()` reporting `SENT_FULL` *before* the reboot
primitive is invoked, not merely enqueued (corrected from an earlier
draft's `isWriteBusy()`-based check, confirmed not to measure per-frame
completion); **the handler never blocks waiting for that completion** —
asserting command dispatch returns immediately after enqueueing the
response, with the reboot triggered from a later `loop()` tick's poll,
not from inside the handler itself; **a link-loss/timeout fixture** —
`pollSendCompletion()` never reports `SENT_FULL` within the pinned
bound — asserting the reboot still eventually fires (identity is
already durably persisted) but only after the bound elapses, and that
this degraded, unconfirmed outcome is distinguishable in test
assertions/logs from the confirmed case, never silently reported as
"flush-confirmed" when it wasn't; **boundary fixtures for
`IDENTITY_RECOVERY_ACK_TIMEOUT_MS`** (critique high-priority #3, round
thirty): a fake clock at `IDENTITY_RECOVERY_ACK_TIMEOUT_MS - 1` with
`SENT_FULL` still unreported — asserting no reboot yet; at
`IDENTITY_RECOVERY_ACK_TIMEOUT_MS` with `SENT_FULL` still unreported —
asserting the degraded-fallback reboot now fires; and `SENT_FULL`
reported one tick before the bound — asserting the confirmed
(non-degraded) reboot path fires instead. **CLI-path fixtures, a genuinely
different, weaker contract, not the same assertions reused** (critique
high-priority #3, round twenty-nine — the CLI path has no
`SendToken`/`pollSendCompletion()` to assert against at all): a
successful CLI import — asserting the reboot does **not** fire
immediately after the acknowledgment `print()` call, that the pinned
settling delay genuinely elapses first, and explicitly **not** asserting
any host-receipt confirmation, since `Serial.flush()` on this platform
provides none; **boundary fixtures for `CLI_RECOVERY_ACK_SETTLE_MS`**
(critique high-priority #3, round thirty): a fake clock at
`CLI_RECOVERY_ACK_SETTLE_MS - 1` — asserting no reboot yet; at
`CLI_RECOVERY_ACK_SETTLE_MS` — asserting the reboot now fires; this
path has no earlier-success case to test against, since the CLI
settling delay is a fixed wait, not a completion poll — that absence
of a "completes early" case is itself the distinction from the other
two timeouts and should be noted in the test, not silently omitted; and
a fixture confirming both `CMD_IMPORT_PRIVATE_KEY`
and the CLI `import` command produce byte-identical validate/persist
behavior through the shared helper (unaffected by this split — only the
*acknowledgment transport*, not the validate/persist logic, differs
between the two paths), not two independently-drifting implementations.

**Recovery-to-normal transition is a reboot, not a hot in-place
swap** (design correction #1, round twenty-four — "preferably a reboot,
so partially initialized mesh objects never become live in place"):
`CMD_IMPORT_PRIVATE_KEY`'s existing handler (`MyMesh.cpp:1478-1494`,
already correctly checking `saveMainIdentity()`'s result once
`IdentityStore::save()` is hardened below) already hot-swaps
`self_id = identity` and continues live for the *normal*, non-recovery
case — that existing behavior is unchanged, since it isn't broken and
isn't this fix's concern. **Specifically when this command succeeds
while `_identity_recovery_mode` is set**, trigger an explicit device
reboot instead of the existing hot-swap (the platform's standard reset
primitive, confirmed at implementation time) — mesh initialization was
never completed on this boot, so there's no live stack to hot-swap into;
a reboot is the simplest way to get a fully, normally initialized device
on the next boot, now with a confirmed-`VALID` identity on file. **This
binary path needs the identical persist-then-flush-then-reboot ordering
specified below for the CLI `import` path** (critique high-priority #3,
round twenty-six — both are the same underlying shared helper, so this
ordering requirement is naturally inherited, not a separate rule to keep
in sync by hand) — an immediate reset after `writeOKFrame()` risks the
same discarded-response problem on the binary path as on CLI.

Add end-to-end setup tests: `ABSENT` boots normally exactly as today (no
regression); `INVALID`/persistent-`IO_ERROR` reaches
`IDENTITY_RECOVERY_REQUIRED`, the serial/BLE interface still comes up,
`CMD_DEVICE_QUERY` and `CMD_IMPORT_PRIVATE_KEY` are reachable and every
other command returns `ERR_CODE_IDENTITY_RECOVERY_REQUIRED`, and no
mesh advertisement/transmit is observed on the wire during this state; a
successful `CMD_IMPORT_PRIVATE_KEY` during recovery mode triggers a
reboot rather than a hot-swap; a transient `IO_ERROR` that clears within
the bounded retry boots normally without ever entering recovery mode.

**Harden the runtime identity-save boundary at the same time — this bug
is not migration-specific, it's the live save path used by both fresh
generation above and `CMD_IMPORT_PRIVATE_KEY`** (critique high-priority
#1, round twenty-three, second half): `IdentityStore::save()`
(`IdentityStore.cpp:45-64`) removes the canonical file first
(`_fs->remove(filename)`), then **returns `true` unconditionally once the
file opens, regardless of whether `id.writeTo(file)` actually
succeeded** — `bool success = id.writeTo(file); ...; return true;`
discards `success` entirely. Apply the same fix as everywhere else in
this design: write to a temp file, verify by content (not just
`writeTo()`'s own return value — the platform-ceiling `close()`-discards
-`lfs_file_close()`'s-result caveat already established elsewhere
applies here identically), atomically `rename()` onto the canonical
name only once verified, and return the *real* result instead of a
hardcoded `true`. This affects `MyMesh::begin()`'s fresh-identity path
and `CMD_IMPORT_PRIVATE_KEY` identically, both of which currently trust
a return value that doesn't mean what it claims. Add short-write and
reboot/power-loss fixtures matching `saveChannels()`'s own test list.

**Capacity**: gate temp creation with `checkCapacity(_fs, temp_size)`,
the same primitive every other write path in this design uses — "small"
is not evidence that a nearly-full 28 KiB `_fs` can actually allocate the
temp plus its one-block margin; this must be checked, not assumed.

Remove both files' entries from the trailing "remove files from where
they should not be anymore" block — source removal now happens in
exactly one place (case 2's or case 3's cleanup, after
verification/validation), matching the rule already established for the
other three stores.

**Tests**: source-present/no-destination (ordinary copy-verify-rename
-then-remove-source, both validators exercised); **source-present
/destination-already-valid, with source and destination genuinely
different content — the fixture that actually catches the previous
draft's contradiction** — asserting the destination's content is
unchanged and the source is removed, never the reverse; a corrupted
-but-successfully-copied source (passes content-equality against its own
temp, fails the validator) — asserting it never replaces a valid
destination; both source and destination invalid — asserting both files
survive untouched and no identity/prefs is silently regenerated;
`checkCapacity()` `NO_SPACE`/`IO_ERROR` fixtures on `_fs` during this
temp creation; injected close/verify failure at each step, asserting the
`ExtraFS` source and any prior primary-side file survive untouched;
power-loss-during-`rename()` accepting either complete old or complete
new file. These are lower-frequency paths than the three main stores'
(a device either has legacy `ExtraFS`-testing artifacts to clean up or it
doesn't), but must exist with the same rigor, not "accepted risk, left as
originally written." **Additional `/new_prefs`-specific fixtures**
(critique's explicit ask, two rounds back, and round twenty-six's
layout-specific correction): one fixture per confirmed supported legacy
length (once the git-archaeology table above is complete), asserting
correct field values per that length's own recorded layout and correct
default-fill for every field absent from it; **the 92-vs-93-byte case
specifically** — a real 92-byte file (generated by the pre-`00566741`
writer) decodes `rx_boosted_gain` at offset 91 and leaves
`autoadd_max_hops` at its default, while a real 93-byte file decodes
`autoadd_max_hops` at offset 91 and `rx_boosted_gain` at offset 92 — the
exact case a prefix-only decoder gets backwards, so this fixture must
assert the *value*, not just the length, decodes correctly for both; a
mid-field length (a byte count that falls partway through a multi-byte
field, not on any supported boundary) — rejected, not rounded up or down
to the nearest supported length; an oversized file (larger than the
current 140-byte length, corrected two rounds back) — rejected, not
treated as a forward-compatible newer version; a failed self-upgrade
rewrite after a
successful legacy-length load — asserting the original legacy-length
file survives untouched and the load itself is still considered
successful (the self-upgrade is opportunistic, not a precondition for
using an already-validly-loaded file); and `DataStore::savePrefs()`'s
own hardening tests, matching `saveChannels()`'s list exactly:
open/short-write/verify/rename failure (original file survives, no
caller reports success), power-loss-during-`rename()` (exactly one
complete version), and a stale `/new_prefs.tmp` boot-cleanup regression.

**Test coverage**, matching the simpler design: for each store
independently — no source/no destination (trivial pass); valid existing
destination with no source (trust-and-skip, including the specific
empty-but-valid-count case for contacts/channels, and the
old-firmware-style already-migrated case); no destination, source exists
(full migrate-verify-replace-then-remove-source path, including an
injected close-failure partway through the temp-file write, asserting
**both** the temp file and the original destination name are
untouched/unreplaced, and the source survives); a structurally-invalid
existing destination with a source present (correctly falls through to
branch 2 and migrates/replaces, for contacts/channels — see the separate
`adv_blobs` case below); a structurally-invalid existing destination with
**no** source (critique high-priority #2's previously-undefined case —
`adv_blobs` rename-aside-and-reinit, contacts/channels salvage-then-write
including both a partial-salvage and a zero-records-salvaged case, all
asserting the store ends `READY`/available, never left pointing at the
invalid file).

For **contacts and channels**, "valid existing destination with a source
also present" trusts the destination's *content* exactly as the
trust-and-skip case above, but — critique high-priority #1, this round —
**also removes the now-redundant source in the same boot**, asserting: no
comparison against the source's content ever happens (confirming the
destination-wins policy is unaffected); the source is gone by the time
this store's resolution returns; and, injecting a `remove()` failure
specifically, that the store still reports valid/available with the
source left in place for a later boot's cleanup retry (design correction
#3, this round) rather than blocking on it. A convergence fixture
specifically: valid destination plus source, reboot twice — asserting the
marker is written and stays valid on the *second* reboot (the source
having been removed on the first), not perpetually invalidated by a
source that never goes away — and a three-boot variant with an injected
`remove()` failure on the first attempt, confirming convergence still
happens once cleanup succeeds on a later boot. For **`adv_blobs`
specifically**, that same
combination instead exercises the reconciliation path (critique
high-priority #1) and needs its own fixtures, including the
bounded-output cases critique high-priority #2 specifically asked for
(the previous round's fixture list assumed an unbounded merge and needs
correcting, not just extending): an all-zero destination (the exact
known-bug shape `checkAdvBlobFile()` produces) plus a source containing
real records — asserting every real record survives into the final
destination and the store is **not** silently declared done on the empty
destination alone; overlapping keys present in both destination and
source with different timestamps — asserting the newer-timestamp record
wins; keys present in only one side, **where the combined unique-key
count is within `MAX_BLOBRECS`** — asserting both are preserved (this is
the corrected version of the previous round's claim, now scoped to where
it's actually true); **disjoint destination and source each near
`MAX_BLOBRECS`** (up to 200 combined unique keys against 100 output
slots) — asserting exactly the newest `MAX_BLOBRECS` unique records
survive and the rest are discarded, oldest first; **duplicate keys within
a single side** (a corruption scenario, not normal `putBlobByKey()`
output, but the merge must handle it deterministically regardless) —
asserting the same newest-wins rule applies before cross-side merging;
**an exact timestamp tie**, including **both sides at timestamp `0`**
(confirmed reachable — `ArduinoHelpers.h:12`'s `getCurrentTime()` returns
`0` before the clock is ever synced) — asserting the destination-wins
tie-break fires deterministically, not an arbitrary/unstable choice
across repeated runs; **an invalid record on either side** (corrupted
`len` outside `putBlobByKey()`'s valid range, or an all-zero key with a
nonzero `len`) — asserting it's excluded from the merge entirely, never
selected even if its (bogus) timestamp would otherwise win; **a RAM
high-water-mark assertion** across every reconciliation fixture (critique
high-priority #1/#2 and design correction #2, this round — the merge now
runs entirely in a fixed-size in-RAM table instead of a second `_fs`-side
file, so tests should assert peak RAM usage for this operation never
exceeds the approved `MAX_BLOBRECS`-record allocation, catching a future
change that accidentally reintroduces an unbounded working set); and a
reconciliation-time failure at each stage (in-RAM-merge phase — nothing
persisted yet, trivially safe to abandon; `ExtraFS`-side temp
write/verify failure; failure during/after the final source-removal-then-
`rename()` step) — asserting the documented recovery state at each point
(both destination and source untouched through temp verification; after
interruption during/after source removal, the original `ExtraFS`
destination — never touched by this sequence except being read — is
still present and simply gets trusted on the next boot, with the
now-deleted source's unmerged records accepted as lost, not a
"resume from a scratch file" recovery, since this design no longer has
one) and that the failing attempt's own partial temp file is removed
immediately, not left for boot-time cleanup (design correction #4).

**Semantic-validation rejection for contacts/channels salvage** (design
correction #2, three rounds back, and design correction #1, two rounds
back, which fully specified the channel validator rather than deferring
it): for contacts, a structurally-in-range record (right offset, right
size) with `out_path_len` outside `{OUT_PATH_UNKNOWN} ∪ [0,
MAX_PATH_SIZE]`, or a `name[32]` with no `NUL` byte anywhere in its 32
bytes — asserting such a record is excluded from the salvage output even
though it would have passed a size-only check, and that salvage still
completes with the remaining valid records rather than aborting entirely.
For channels, the equivalent `name[32]`-with-no-`NUL` rejection, **plus a
fixture confirming a genuinely empty slot (`name[0] == 0`, still `NUL`
-terminated) is preserved as valid, not rejected as if it were corrupt**
— the one place this validator's rule differs in effect from the
contacts one, since an all-zero `name` is a legitimate "unused slot" per
this design's own `getChannel()` semantics, not a semantic violation.

**The full canonical-file end-to-end transition, not just the isolated
salvage-input case above** (critique high-priority #1 and design
correction #2, this round — the previous round's fixture wording called
this a "salvage rejection" case as if a semantically-invalid file
naturally arrived at salvage; before this round's branch 1/marker fix, it
never did, since branch 1 declared such a file valid and trusted it
without ever routing it to branch 3 at all): construct a *canonical*
`ExtraFS` destination (i.e. sitting at the live `/contacts3`/`/channels2`
path, not a standalone salvage-input fixture) that is structurally valid
but contains one semantically-invalid record, for both contacts and
channels — asserting, in one continuous fixture: branch 1's structural
pre-check passes but the semantic scan rejects it, so the store falls
through to branch 3, not "done"; branch 3's salvage/reinit policy then
runs (capacity-gated as already specified) and produces a replacement in
which every emitted record validates both structurally and
semantically; and a second boot, with the marker now written, accepts
the *replacement* through the fast path without re-triggering salvage.
This is the fixture that actually proves the validator is wired into
readiness end-to-end, not merely present somewhere in the codebase but
"accidentally omitted from readiness" (critique's own phrasing) — the
exact failure mode the previous round's narrower fixture wouldn't have
caught.

**`_fs`-capacity-gated salvage** (critique high-priority #1, this round):
an invalid contacts/channels file sized larger than a simulated `_fs`
free-space reading — asserting salvage is declined *without* ever
opening/reading the invalid file, and the store falls back to the same
verified-empty-plus-transient-`.corrupt` pattern as the no-salvage
`adv_blobs` case; a parallel fixture where the invalid file's size is
within the simulated free space — asserting salvage proceeds via the
streaming path instead. **Manifest-based resumability** (critique
high-priority #3, this round — the one case in this design with a
genuine cross-boot-resumable intermediate state): interrupt after the
manifest commits but before the invalid `ExtraFS` original is deleted —
assert a subsequent boot recomputes the `_fs`-side file's digest,
confirms it matches the manifest, and resumes from the transfer step
without re-scanning; interrupt after the original is deleted but before
the final `ExtraFS` `rename()` — assert the same manifest-verified resume
completes the transfer; **corrupt or truncate the `_fs`-side file (or the
manifest itself) between commit and a subsequent boot** — assert the
digest mismatch is detected, both the manifest and the untrustworthy
scratch are discarded, and resolution correctly falls back to
"original still present → restart salvage" or "original also gone
(double fault) → verified-empty reinit," matching whichever is actually
true in the fixture.

**Reject, don't truncate, oversized blob reads** (design correction #1,
this round): for the `NRF52_PLATFORM`/`STM32_PLATFORM` `BlobRec` branch, a
record with an in-range `len` (per the shared validator) that still
exceeds the caller's `dest_buf_size` — asserting `getBlobByKey()` returns
"not found," not a short copy; for the file-per-blob branch, a stored
blob whose actual file size exceeds `dest_buf_size` — asserting the same
"not found" result and that `read()` is never called with a length that
would produce a partial copy. A regression fixture reproducing the
confirmed `exportContact()`/`out_frame` 176-vs-255-byte mismatch
specifically, asserting no out-of-bounds write occurs regardless of the
stored blob's actual length.

**Marker-present-then-downgrade** (critique high-priority #1's explicit
ask, previous round): write a valid, verified `/migration_complete`, then
simulate a downgrade recreating a primary-filesystem `/adv_blobs` with
real records different from the current `ExtraFS` destination, reboot,
and assert the precondition check detects the reappeared source,
invalidates the fast path for this boot, runs full reconciliation, and
the reappeared records actually end up merged in — not silently ignored
because the marker was present. A parallel fixture with the marker
present, no primary legacy file, but an `ExtraFS` destination
deleted/corrupted out from under the design (simulating tampering or an
unrelated bug) — asserting the cheap structural re-check still catches it
and falls through to that store's invalid-destination handling, rather
than trusting a stale marker. **A transient I/O error during the
precondition check itself** (design correction #4, this round — distinct
from both of the above): inject an open/read failure while checking for
a primary legacy file or re-validating a destination — asserting the
marker, and every store's on-disk state, are left completely unchanged,
message history stays `UNAVAILABLE` for that store this boot, and the
existing backoff policy governs the retry, rather than the failure being
misread as either "legacy file found" or "destination invalid."

**Mixed per-store fixtures**, not only uniform ones: e.g. contacts
already migrated (valid destination) while channels still needs migrating
(source only) while adv_blobs has neither — confirming each store's
resolution is genuinely independent and the marker only gets written once
all three, individually, reach "done." Every fixture reboots/reconstructs
`DataStore` a second time before asserting — a migration gate that only
asserts correctness on the boot where a change happened isn't
sufficient, since the interesting failure mode is "looks fine on a later
boot after the bad thing already happened."

**Feature-scope decision, made explicit** (design correction #3 — this
plan had already decided `saveChannels()`'s hardening is shared,
portable-scope infrastructure, not gated behind
`ENABLE_MESSAGE_HISTORY`, but had never said the same for
`migrateToSecondaryFS()`/`checkAdvBlobFile()` specifically, even though
identical reasoning applies): this migration hardening is **also
shared, portable-scope** — it benefits every `ExtraFS`/QSPI-using
companion-radio variant, not just this one, and the data-loss risk it
closes isn't specific to this feature. Scoped to the
`NRF52_PLATFORM`/`STM32_PLATFORM` branch, matching the existing
per-platform conditional pattern already used throughout this file;
other platform branches are unaffected. Requires the same representative
cross-platform build check already established for `saveChannels()`.

At `DataStore::begin()`, read this header before doing anything else with
the file, and **distinguish two different failure classes explicitly**
(critique design correction #2 — the previous draft only listed
magic/version/record_size mismatch, and conflated "confirmed
incompatible" with "couldn't read it this time"):
- **Confirmed incompatible**: the header was read successfully, and
  `magic`, `file_format_version`, `record_size`, **or `slot_count`**
  (previously missing from this list — a `slot_count` change alone, even
  with everything else matching, means the file's total size doesn't
  match what the rest of the code expects, which is just as unsafe to
  scan as a `record_size` mismatch) doesn't match the currently-compiled
  values. **Reinitialize the whole file** (treat it as if it didn't
  exist — acceptable data loss for a format migration, consistent with
  this store's existing "durable but not sacred" position on data loss
  elsewhere in this plan).
- **Transient I/O failure** (the open/read call itself failed —
  filesystem busy, hardware hiccup, anything short of successfully
  reading and comparing the header fields): **do not reinitialize.**
  Treat as "try again later" (e.g. skip loading history this boot, retry
  on next `appendMessage()` or next boot), since destructively wiping a
  perfectly good file because of a one-time read hiccup would be a much
  worse outcome than a temporarily-unavailable history.

**Consequence, stated explicitly, since it's easy to trigger
accidentally** (critique design correction #4): because `slot_count` is
part of the compatibility check above, **changing the compiled slot
count in a later firmware build is a destructive change** — every
existing device that upgrades erases its entire message history and any
undelivered pending backlog the moment it boots the new firmware, via
the same "confirmed incompatible → reinitialize" path a genuine format
change would trigger. This is the same tradeoff already accepted for
other format changes in this design, but `slot_count` specifically is
also the number this plan expects to get tuned during initial bring-up
(see "Storage sizing") — so **treat the final chosen slot count as a
compile-time compatibility decision, not a tunable knob to revisit
casually once devices are in the field**, and avoid per-device or
per-branch build-time variation in this constant unless erasing history
on every such device is an intended, accepted outcome each time.

**API on `DataStore`**:
```cpp
struct MsgLogKey { uint8_t type; uint8_t id[32]; };
struct MsgLogRecord { /* fields above, including record_id and file_pos
                         (file_pos is a runtime-only convenience, not
                         itself stored in the record) */ };

// Durable history — never erases except via the ring/retention policy below.
// Always writes with flags = PENDING_SYNC set (see Part C); clearing it is
// a separate, narrower call so "append" and "handed to serial transport"
// (Part C's accurate term — not "confirmed delivered," which overstates
// the guarantee) can never be conflated into one step.
bool appendMessage(const MsgLogKey& key, uint32_t timestamp, uint8_t path_len,
                    uint8_t txt_type, int8_t snr, const uint8_t* extra, uint8_t extra_len,
                    const char* origin, const char* text, uint8_t text_len,
                    uint64_t& out_record_id);
// Visible-message accessors for Part D — filter BEFORE indexing, not
// after (a real bug caught before implementation: an earlier draft
// exposed accessors returning ALL records including TXT_TYPE_CLI_DATA,
// with the UI screen filtering CLI records out at render time. Filtering
// after indexing means hidden records still consume indices/scroll
// bounds — pages could contain blank rows, a reported count could exceed
// the number of actually-displayable entries, and a source containing
// only CLI data could report a nonzero count while rendering nothing.
// getVisibleMessagePage below only ever counts or returns
// TXT_TYPE_PLAIN/TXT_TYPE_SIGNED_PLAIN — CLI records are simply not part
// of this API's universe at all, not filtered post-hoc).
//
// Page-based, not one-record-per-call (a naive single-record-per-call
// design would need a fresh full-file scan per call — one for the count,
// one per visible row, i.e. up to 5 full-file scans per screen render/
// scroll step).
//
// ONE call, ONE scan, both count and page from the same snapshot
// (critique design correction #3 — an earlier draft split this into two
// separate calls, getVisibleMessageCount() then getVisibleMessagePage():
// besides costing two scans instead of one, calling them separately
// risks observing two different snapshots if a message arrives or is
// evicted between the two calls, which could hand the UI an inconsistent
// count-vs-page pair). `getVisibleMessagePage()` does ONE scan and
// returns BOTH `filled` (how many of `out[]` it actually populated,
// bounded by `max_out`) AND `total_visible` (the source's current total
// visible count, from that same scan) — fills up to `max_out` consecutive
// visible records starting at `start` (0 = most recent, by record_id
// descending). The caller (`MessageHistoryScreen`) requests exactly
// VISIBLE_ROWS (4, matching `ContactListScreen`'s own constant) at a time
// — at most ~1 KiB decoded, screen-owned, not a callback stack local.
// **The caller must clamp `start` against the freshly-returned
// `out_total_visible` after every call**, not a value cached from a
// previous render — eviction between renders can shrink the visible
// count, and a stale `start` could otherwise leave the UI scrolled past
// the new end. If clamping changes `start`, the caller re-issues the call
// with the clamped `start` **within the same render pass** (not "show an
// empty page and wait for the next refresh") — this can only ever
// recurse once, since the clamped `start` is guaranteed valid against
// the count just returned.
//
// Return contract, defined explicitly (an earlier draft returned `int`
// while also returning `out_filled`/`out_total_visible` by reference —
// the meaning of that `int` was never specified and would have either
// duplicated `out_filled` or been dead weight). Returns `bool`:
// `true` on success (`out_filled`/`out_total_visible` are meaningful,
// though `out_filled` may legitimately be `0` for an empty source);
// `false` if the store isn't `READY` (see the state-gating section
// above) or given invalid arguments (`start < 0`, `max_out <= 0`, or a
// null `out`) — callers must not read `out_filled`/`out_total_visible`
// when this returns `false`. `start >= out_total_visible` (scrolled past
// the actual end, e.g. after the store shrank) is not an error: it
// returns `true` with `out_filled = 0` and the current
// `out_total_visible`, which is exactly the signal the caller needs to
// re-clamp `start` per the paragraph above.
//
// Ordering is record_id descending (receive order), NOT timestamp order
// (timestamps can be zero, repeated, or backward-moving after a clock
// adjustment, which would make display order visibly jump around;
// record_id is monotonic by construction and is the deterministic
// choice — timestamp remains available per-record purely as display
// metadata, e.g. an on-screen "received at" label, never the sort key).
// Includes records regardless of PENDING_SYNC state — pending is
// delivery status, not visibility status, so an unsynced local message
// must still show up in on-device history immediately, not only after a
// phone has pulled it.
bool getVisibleMessagePage(const MsgLogKey& key, int start, MsgLogRecord out[],
                            int max_out, int& out_filled, int& out_total_visible);

// Part C — pending-sync, independent of history retention.
// clearPendingSync()'s return value is meaningful (see Part C's failure
// policy below) — false means the flash write to clear the flag didn't
// happen, and the caller must NOT assume the record won't be resent.
// Re-validates record_id against the slot's current stored value before
// mutating flags (defense-in-depth, see "record_id width" above).
bool clearPendingSync(uint64_t record_id);       // no-op (returns true) if record_id not found (already evicted)

// Tri-state result, not bool (a real gap: bool only has found/not-found
// states, but ensureMessageStoreReady() can fail, or an open/read/seek
// call underneath the scan can fail, or the scan can terminate early on
// a short read — collapsing any of those into "not found" would tell
// CMD_SYNC_NEXT_MESSAGE's caller that backlog is fully drained
// (RESP_CODE_NO_MORE_MESSAGES) when it's merely unavailable right now,
// and the app may stop polling with no guaranteed later push once the
// store recovers).
enum class PendingScanResult { FOUND, NONE, ERROR };
// Takes the previous record_id tried (0 for "start from the beginning" of
// a poll) so the caller can skip an unresolvable record (e.g. missing
// channel, Part C step 3) and continue to the next-oldest pending one
// within the same CMD_SYNC_NEXT_MESSAGE call, without an artificial cap
// on how many can be skipped. Scans by smallest record_id > after_id
// with PENDING_SYNC set. Only NONE means "genuinely nothing pending" —
// ERROR must NOT be treated as NONE by the caller (see Part C's handler
// logic below for what each result maps to on the wire).
PendingScanResult getOldestPendingAfter(uint64_t after_record_id, MsgLogRecord& out);
```

**`appendMessage` write logic** (single scan of the file, like
`putBlobByKey`):
- **Retention/eviction ordering uses `record_id`, never timestamp**
  (timestamps can be zero, repeated, or clock-adjusted, so "oldest" for
  the purpose of deciding *what to keep or discard* must mean smallest
  `record_id` — timestamp remains available purely for *display* ordering
  in Part D, never for retention decisions).
- **The last-20 cap counts only visible message types
  (`TXT_TYPE_PLAIN`/`TXT_TYPE_SIGNED_PLAIN`) per source, never
  `TXT_TYPE_CLI_DATA`** — without this, a source with frequent CLI/
  control traffic could evict every visible message even though CLI
  records are never shown, silently breaking the user-facing "last 20
  received messages" promise. CLI records exist in this store primarily
  as pending-sync backlog (Part C), not as durable browsable history —
  there is no UI reason to retain one once it's been delivered.

  **Two real bugs found in the previous round's tier design, fixed here**
  (critique high-priority #1 and #2 — both independently re-verified
  against the plan's own prior text before this rewrite):

  **Bug 1 — the per-source cap trigger and its own eviction tier
  disagreed on what "20" counts**, and CLI eviction couldn't relieve
  visible-cap pressure at all. The previous wording had tier 2 trigger on
  "20 non-pending-**or**-pending visible records" (i.e., total visible
  population) but the outer bullet said "20 **non-pending** visible
  records" — different conditions. With 19 cleared + 1 pending visible
  record (total visible = 20, non-pending visible = 19), the *outer*
  condition was false, so an empty slot got used instead and a 21st
  visible record was appended — the per-source cap simply didn't hold.
  Separately, even when the trigger did fire, tier 1 (evict this key's
  cleared CLI record) was listed as the *first* thing to try — but
  evicting a CLI record doesn't reduce this key's *visible* count at all;
  writing a new visible record into the freed CLI slot takes visible
  count from 20 to 21, not 20 to 20. CLI eviction cannot satisfy a
  visible-cap constraint, structurally, regardless of ordering.

  **Bug 2 — the tiers actually implemented "protect anything pending over
  anything cleared" globally, contradicting Part E's stated test
  guarantee.** The previous global tiers ran: non-pending CLI, then
  non-pending *any type* (which includes cleared visible history), then
  pending *any type* last. That means a globally pending CLI record (not
  yet delivered) would survive at the expense of a *different* source's
  already-cleared *visible* history record, once eviction reached that
  "non-pending any type" tier — directly contradicting the Part E claim
  that visible history is immune to CLI eviction pressure. Both
  guarantees ("protect all pending records first" and "protect all
  visible history from CLI") cannot hold simultaneously in one bounded
  shared store; a choice has to be made and the design and tests have to
  agree on it.

  **Resolution — two structurally separate mechanisms, not one shared
  tier list**, explicitly choosing **history-first** (protect visible
  history over CLI reboot-survival, since CLI/control-data
  reboot-survival is a materially lower-value guarantee than not losing
  someone's received chat history — consistent with this store's
  existing "no UI reason to retain a delivered CLI record" reasoning,
  extended one step further to "no strong reason to protect an
  *undelivered* CLI record's reboot-survival at visible history's
  expense either"):

  1. **Per-source visible-cap enforcement, entirely separate from CLI and
     global logic.** When appending a *visible*-type message and this
     key's *total* visible population (pending + cleared combined —
     matching Bug 1's fix: this is the correct, single condition, not two
     disagreeing ones) is already 20: the replacement candidate **must be
     a visible record belonging to this same key** — prefer this key's
     smallest-`record_id` **cleared** visible record; if all 20 are still
     pending (no cleared visible record exists for this key), fall back
     to this key's smallest-`record_id` visible record regardless of
     pending state (an explicit, accepted tradeoff: a single very bursty
     contact/channel can, in the extreme, evict its own oldest
     still-undelivered visible message to hold its per-source cap at
     exactly 20 — a bounded-size consequence of enforcing a hard
     per-source cap at all, distinct from the CLI question). **CLI
     records are never eligible to satisfy this constraint** — evicting
     one doesn't reduce visible count, so it's structurally excluded, not
     just deprioritized.
  2. **Global slot-pressure eviction** — engaged only when the per-source
     check above doesn't apply (this key's own visible population is
     under 20) but no empty slot exists anywhere in the file, i.e., some
     *other* key's records are occupying what would otherwise be free
     space. Strict history-first order, evicting the least valuable thing
     first:
     - Global smallest-`record_id` **cleared CLI** record (any key) —
       already delivered, no reason to keep.
     - Global smallest-`record_id` **pending CLI** record (any key) —
       still not yet delivered, but ranked below all visible history per
       the history-first choice; accept the small risk of losing
       reboot-recoverable CLI backlog before ever touching visible
       history.
     - Global smallest-`record_id` **cleared visible** record (any key) —
       only once every CLI record in the file (pending or cleared) is
       exhausted does eviction start reaching into *other sources'*
       delivered visible history.
     - Global smallest-`record_id` **pending visible** record (any key) —
       absolute last resort: evict someone's undelivered visible message
       only if literally nothing else (any CLI, any cleared visible)
       exists anywhere in the file to reclaim.

  **For a CLI-type append specifically, mechanism 1 (the per-source
  visible cap) never applies at all** — CLI records don't count toward,
  and can't trigger, that constraint (it's defined purely in terms of
  visible-type population). A CLI append goes straight to "use an empty
  slot if one exists, otherwise mechanism 2" — the same global logic any
  append falls back to, just never gated by a per-source check that
  doesn't apply to it.
- Assign the next `record_id` (simple incrementing counter) and return it
  via `out_record_id` (an earlier draft also promised to return the
  `file_pos` written to, but nothing downstream actually needs it —
  `clearPendingSync()` and `getOldestPendingAfter()` both do their own
  internal scan by `record_id`, not a cached `file_pos` — so that stale
  promise is removed rather than adding an unused output parameter to
  match it).

  **The `record_id` is consumed unconditionally, even if any of the three
  write phases then fails** (a previously unspecified case): increment
  the in-RAM counter and commit to that id *before* attempting phase 1,
  not after phase 3 succeeds. If a write phase then fails partway,
  `appendMessage()` returns `false` (triggering the existing "proceed
  with `record_id = 0`" live-path fallback, Part C step 1) and that id
  number is simply never associated with any valid record on flash —
  a harmless gap, not reused by a later call. This is the simpler of two
  options and the one that matters for correctness: reusing a
  potentially-already-referenced id (e.g. if it had already been threaded
  into the live `offline_queue_record_ids[]` array before the flash write
  was attempted — which per Part C's step 1 ordering, it hasn't been yet
  at this point, but a future refactor could change that) would risk two
  different logical writes sharing one id. Add a short-write regression:
  force phase 2 or 3 to fail, confirm the next successful `appendMessage()`
  call gets a *higher* id, never the one that failed.

## Part C — Persistent pending-sync, cleared only once handed to serial transport

(Heading renamed from "...cleared only on confirmed delivery" — critique
lower-priority #1: the body already correctly downgraded this claim to
"handed to serial transport, not end-to-end confirmed" several rounds
ago, but the heading still said the stronger, inaccurate thing, which
risks reintroducing the overstated claim into future code/doc comments
copied from the heading rather than the body.)

**Scope**: this covers `TXT_TYPE_PLAIN`, `TXT_TYPE_SIGNED_PLAIN`, and
`TXT_TYPE_CLI_DATA` messages only (the `queueMessage()`/
`onChannelMessageRecv()` text-message paths). Channel data datagrams
(`onChannelDataRecv()`/`RESP_CODE_CHANNEL_DATA_RECV`) are explicitly
**not** persisted by this plan — different payload shape, dev-namespace
use case, out of scope (see "Current state" above). They remain exactly
as RAM-only/`offline_queue`-only as they are today; this plan changes
nothing about their behavior.

**v2's RAM-only `needs_drain`-built-at-boot design was wrong**, caught in
critique-of-v2 (see that section, preserved below, for the full
reasoning). Summary of why: v2 reasoned "anything in the history file at
boot has no live RAM copy, so it's safe to redeliver" — true, but
insufficient, because it can't distinguish "never delivered" from
"delivered last session, still retained in history for browsing" (Part B
deliberately keeps records after sync now). Every subsequent reboot would
re-send already-synced messages forever. Two further gaps: popping the
RAM list before the frame is actually written to serial loses the message
if the device reboots in that window; and draining into a full
`offline_queue` can silently no-op (`addToOfflineQueue()` has no
success/failure signal, `MyMesh.cpp:230-240`), losing backlog with no
persisted trace left to retry from.

**v3 design**: bring back a persisted flag after all (`flags` bit0 =
`PENDING_SYNC` on the Part B history record itself — no second file), and
clear it only once the message has actually been **accepted by the
serial transport** (`_serial->writeFrameChecked()` returning `ACCEPTED`,
not merely called — critique high-priority #1, round twenty-one:
`writeFrame()` returns `size_t`, not `void`, and this design must check
it, not just call it; further refined into the new `writeFrameChecked()`/
`WriteOutcome` API, round twenty-four, since `size_t` alone can't
distinguish a clean rejection from a partial USB write) — not merely
because it exists in history or was staged into RAM. Note on terminology
(critique high-priority #2, six rounds back):
this is "confirmed *accepted by* serial transport," not end-to-end
confirmed phone receipt — `CMD_SYNC_NEXT_MESSAGE` has no app-level
acknowledgement (`MyMesh.cpp:1354-1364`), so there's no stronger
guarantee available without a protocol change. If the BLE link
drops between the device writing the frame and the app persisting it, the
device will not retry — consistent with how the existing live path
already behaves (no worse, not better).

Folded directly into the *existing* `CMD_SYNC_NEXT_MESSAGE` handler
rather than a separate `loop()` staging step — this removes the
RAM-staging loss window, since a drained-from-flash record is read,
framed, and written to serial within one command-handler invocation,
never sitting in `offline_queue` at all:

1. **Ordering on receive, corrected** (critique high-priority #1: the v3
   text originally had this backwards — `addToOfflineQueue()` copies only
   `len`/`buf` today with no way to retrofit metadata onto an
   already-inserted entry, and `Frame` had nothing to receive it either).
   Correct order in `onMessageRecv`/`onChannelMessageRecv`:
   - Build the frame bytes via the shared builder (below).
   - Call `appendMessage(...)` **first** to get a `record_id`, with
     `flags = PENDING_SYNC`.
   - **If `appendMessage()` fails** (store full/corrupt/unwritable —
     critique design correction #2): do not let this affect the live
     path at all. Proceed to enqueue with `record_id = 0` (the "no
     associated persisted record" sentinel) exactly as if persistence
     didn't exist this call; log/debug the failure. Live delivery this
     session must never depend on flash succeeding.
   - Call the revised `addToOfflineQueue(frame, len, record_id)` (extended
     signature, item 2 below).
   - Every message now creates a pending entry (when `appendMessage()`
     succeeds), not just ones received while disconnected — matches the
     corrected invariant ("pending" means "not yet handed to serial,"
     independent of connection state at receipt).

   **Synchronous receive-path cost — this is an implementation gate, not
   just a documented risk** (critique design correction #2: the previous
   round flagged this as a concern in prose, but the implementation order
   didn't actually place a decision point before receive-path wiring was
   considered done — fixed here and reflected in "Revised implementation
   order" below as its own numbered step). Every received text message
   now runs a full-file scan (`appendMessage()`'s eviction-slot search)
   followed by three write/flush phases, **synchronously inside the
   receive callback, before the message even reaches the live RAM
   queue** — on internal flash, not an external memory device, and on the
   same code path that also has to keep up with radio receive timing and
   BLE responsiveness. **Concrete gate**: after the `DataStore` prototype
   exists (Part B) but before wiring it into the real receive callbacks,
   measure worst-case `appendMessage()` duration on target hardware at
   the chosen slot count. If that duration risks measurably delaying
   radio receive handling or BLE responsiveness — a concrete, testable
   threshold should be set once the actual radio/BLE timing budgets for
   this board are known, but the decision rule itself is: **do not wire
   `appendMessage()` synchronously into the receive path if doing so is
   observed to delay the next radio operation or BLE response in a way
   that wasn't true before this feature existed** — switch to the
   fallback direction instead: an in-RAM slot-index/max-id cache
   (avoiding the full-file scan on every append; the scan only needs to
   run once at boot if eviction-candidate positions are cached and kept
   updated in RAM afterward) and/or a bounded deferred-write policy
   (queue the append, perform the flash write shortly after rather than
   synchronously in the callback). **Any deferral must explicitly state
   the reboot-loss window it introduces** — a deferred write that hasn't
   reached flash yet is exactly the kind of durability gap this whole
   feature exists to close, so deferring writes trades receive-path
   latency for a new (bounded, but real) loss window, and that tradeoff
   needs to be made consciously, not accidentally.
2. **`record_id` tracking for `offline_queue`, sized to avoid RAM bloat**
   (critique design correction #1): the original idea — add `uint64_t
   record_id` directly to `Frame` (`examples/companion_radio/MyMesh.h:234-239`,
   currently just `len` + `buf[MAX_FRAME_SIZE]`) — looks like an 8-byte
   cost, but `Frame` today is entirely `uint8_t`-based (177 bytes, no
   alignment padding needed). Adding one 8-byte-aligned member forces the
   compiler to pad the struct out to a multiple of 8 (177 → ~184-200
   bytes depending on the toolchain's exact layout), and this variant has
   `OFFLINE_QUEUE_SIZE=256` of them — that's roughly 2-6 KiB of added
   *static* RAM just from alignment padding, not the 2 KiB the raw field
   would suggest. **Use a parallel array instead**:
   `uint64_t offline_queue_record_ids[OFFLINE_QUEUE_SIZE];` alongside the
   existing `Frame offline_queue[OFFLINE_QUEUE_SIZE];` — exactly
   `256 × 8 = 2048` bytes, no padding waste, and `Frame` itself stays
   untouched (lower risk to existing code that already assumes its
   layout). **Before implementing, record `sizeof(Frame)` for the actual
   target build** to confirm this reasoning against the real toolchain
   rather than the estimate above, and include the parallel array's exact
   size in whatever RAM budget check this project already does for this
   board.
   `addToOfflineQueue()` changes signature to carry the id through (index
   into the parallel array alongside the existing queue-shift logic).
   **`getFromOfflineQueue()` splits into peek and pop, rather than one
   pop-first call, so a transport failure never discards a frame that was
   never actually sent** (critique high-priority #1, this round — the
   previous pop-first shape removes the frame from `offline_queue`
   *before* the caller knows whether `writeFrame()` accepted it; for a
   `record_id == 0` frame — RAM-only, no flash-backed fallback — a failed
   write after an unconditional pop is unrecoverable data loss, not
   merely a duplicate-delivery risk):
   ```cpp
   void addToOfflineQueue(const uint8_t frame[], int len, uint64_t record_id = 0);
   int  peekOfflineQueue(uint8_t frame[], uint64_t& record_id);  // does not remove
   void popOfflineQueue();  // removes the head; call only after a confirmed-accepted write
   ```
   `record_id = 0` for anything not backed by the message store (keeps
   existing call sites that don't care compiling with the default arg).
3. **`CMD_SYNC_NEXT_MESSAGE` handler**, extended — **and, throughout,
   `clearPendingSync()`/`popOfflineQueue()` are called only after
   `_serial->writeFrameChecked(frame, frame_len)` returns `ACCEPTED`,
   never merely after calling it** (critique high-priority #1, six rounds
   back — the mechanical steps below previously said "write it" without
   checking the return value at all, even though the surrounding
   prose already called this "handed to the serial transport" as if that
   were established. Confirmed concretely: `SerialBLEInterface::
   writeFrame()` returns `0` when disconnected or its send queue is full
   (`SerialBLEInterface.cpp:276-295`), and the USB implementation can
   return a short write too (`ArduinoSerialInterface.cpp:24-36`) — this
   is not a rare edge case, a full BLE send queue during active use is a
   realistic, testable condition, and clearing the persisted flag on a
   frame that was never actually queued to the transport is permanent,
   unrecoverable loss of the only reboot-recoverable copy, strictly worse
   than the possible-duplicate-delivery tradeoff this design already
   knowingly accepts elsewhere).

   **`writeFrame() == frame_len` is a necessary but not sufficient check
   on the USB transport specifically, and needs a source-level fix before
   this design can treat it as a commit point** (critique high-priority
   #3, round twenty-two): `SerialBLEInterface::writeFrame()` has the
   required all-or-zero enqueue behavior (returns `len` only after the
   complete frame is copied into its send queue, confirmed above), but
   `ArduinoSerialInterface::writeFrame()` (`ArduinoSerialInterface.cpp:
   24-36`) writes a 3-byte framing header (`_serial->write(hdr, 3)`) and
   **discards that write's return value entirely**, then returns only the
   payload write's result (`return _serial->write(src, len);`). It can
   therefore return the full payload length even when the header was
   short or never went out — this design would then pop/clear based on a
   return value that doesn't actually prove a valid framed message
   reached the wire. This is also not equivalent to BLE's clean
   zero-byte rejection: the serial stream already has a framing header on
   it declaring an upcoming payload of a given length, so a caller can't
   safely just "not send" and retry the whole frame later without leaving
   the receiver's parser stuck expecting bytes that never arrive
   (`checkRecvFrame()`'s state machine on the receiving side has no
   independent resync signal for this).

   **The previous round's fix admitted a residual desync risk and then
   contradicted its own test requirements by treating that risk exactly
   like BLE's clean rejection** (critique high-priority #3, round
   twenty-three — a real, self-inconsistent gap, not a hypothetical: a
   bounded-retry-then-return-`0` design can still leave partial header/
   payload bytes on the wire, but the sync handler's mechanical rule
   treats *any* `0`/short return the same way — leave the frame queued,
   retry later — which is only sound for BLE's true all-or-zero case.
   Retrying the *same* framed message after a partial USB write can cause
   the *next* attempt's header bytes to be misread as the tail of the
   corrupted one, and the previously-required "subsequent frame isn't
   corrupted" fixture cannot actually pass under a mechanism that admits
   this risk exists and does nothing further about it).

   **That round twenty-three fix reset the wrong endpoint's parser, and
   never resolved how a new enum return type could work through the
   existing polymorphic interface** (critique high-priority #3, round
   twenty-four — two separate, both real, confirmed by rereading the
   direction of each byte stream directly): `ArduinoSerialInterface::
   writeFrame()` sends **device-to-host** bytes, framed with `'>'`; the
   receiver of those bytes is the **companion app**, code that lives
   entirely outside this repository. `ArduinoSerialInterface::
   checkRecvFrame()` parses the *opposite* **host-to-device** direction,
   framed with `'<'` (`ArduinoSerialInterface.cpp:24,46`) — it is the
   *device's own* inbound parser, for commands the companion app sends
   *to* the device. Adding an idle-timeout reset to `checkRecvFrame()`,
   as the previous round did, resets a parser that was never
   desynchronized in the first place; it does nothing at all to help the
   companion app recover *its* parser after a `PARTIAL_FATAL`
   device-to-host write, since that app's parsing code isn't part of this
   codebase and this design cannot reach into it. Separately,
   `BaseSerialInterface::writeFrame()` returns `size_t` and every
   transport override (BLE, USB, and whatever WiFi/other variants exist)
   matches that exact signature (`BaseSerialInterface.h:19`) — introducing
   a `WriteOutcome` enum as `writeFrame()`'s new return type would force
   every implementation across every companion-radio variant to change,
   a far larger blast radius than this plan's established "narrow the
   change to what actually needs it" discipline allows, and the sync
   handler calls through a `BaseSerialInterface*`, so the call site can't
   just assume the concrete type underneath.

   **The previous round's `disable()`/`enable()` "reconnect" was not a
   reconnect at all — confirmed by rereading both method bodies, not
   assumed from their names** (critique high-priority #2, round
   twenty-five): `ArduinoSerialInterface::disable()` only sets
   `_isEnabled = false`; `enable()` sets it `true` and resets
   `_state` — the firmware's own inbound (`checkRecvFrame()`) state
   machine, already established as the wrong endpoint. **Neither method
   touches `_serial`, the USB/TinyUSB peripheral, endpoint state, or
   triggers device re-enumeration.** The host/companion app observes
   nothing — no disconnect event, no reset signal, nothing — so the
   `PARTIAL_FATAL` recovery this was supposed to provide still doesn't
   reach the actual endpoint that needs it, compounding the previous
   round's own already-identified gap rather than closing it.

   **The "hardware watchdog as the only backstop" fix from last round
   assumed a watchdog this firmware doesn't actually configure —
   confirmed by a repository-wide search, not assumed** (critique
   high-priority #2, round twenty-six): `grep`ing for
   `watchdog`/`WDT`/`wdt_` across `examples/companion_radio/`, `src/`,
   and this variant finds exactly two hits, neither a real hardware
   watchdog: `SerialBLEInterface.cpp:8,343-351`'s "advertising watchdog"
   is an app-level periodic BLE-advertising-restart check, unrelated to
   any hardware timer; `NRF52Board.cpp:71` only *reports* a reset reason
   if `POWER_RESETREAS_DOG_Msk` is set — reading a cause register, not
   configuring, starting, or feeding a watchdog. **No hardware watchdog
   is ever armed anywhere in this firmware**, so the previous round's
   design — retry forever, rely on the watchdog to eventually reboot a
   truly stuck write — would in fact hang the entire main loop
   indefinitely on a genuinely stuck USB stream, with no watchdog ever
   firing to end it: mesh, UI, sensors, and persistence all stop, exactly
   the failure mode critique traced through.

   **Fix, layered, neither piece assumed to exist without confirming it
   in this codebase**: (1) **Preflight capacity check before writing
   any byte** — `Stream::availableForWrite()` is a standard Arduino
   `Print`/`Stream` API (`_serial` is declared `Stream*`,
   `ArduinoSerialInterface.h:11`); before writing the header, query it
   and require it report at least `3 + len` bytes available. If it
   doesn't, decline the **entire** write atomically — `0` bytes touch
   the wire — reported as `REJECTED_WITH_ZERO_BYTES`, the same clean
   -rejection case already established, converting the large majority of
   realistic backpressure into the safe outcome *before* any byte is
   committed, rather than discovering it mid-write. (Confirm at
   implementation time that this specific board's USB-CDC `Stream`
   implementation reports `availableForWrite()` accurately — this is a
   standard API, but its exact fidelity is toolchain-specific and hasn't
   been independently audited here.) (2) Only once the preflight check
   passes: write the header and payload. **Distinguish a post-preflight
   zero-total-byte result from a positive-but-incomplete one — they carry
   different risk and need different handling** (critique high-priority
   #3, round twenty-seven, second half — the nRF52 TinyUSB CDC stack can
   report FIFO capacity via the preflight check and then still return
   `0` from the actual `write()` if the host disconnects in the narrow
   window between the two calls; no bytes reached the parser in that
   case, so it remains safely `REJECTED_WITH_ZERO_BYTES`, not escalated):
   a **zero-total-byte** write after a passed preflight check is still
   `REJECTED_WITH_ZERO_BYTES` — no retry, no reset, since nothing was
   emitted to desynchronize. Only a **positive-but-incomplete** write (a
   real nonzero prefix went out, genuinely risking desync) enters a
   **short**, bounded retry (a few hundred milliseconds, not the previous
   round's open-ended loop) to complete the remainder — pinned as a
   named constant, `USB_PARTIAL_WRITE_RETRY_TIMEOUT_MS = 250` (critique
   high-priority #3, round thirty: a concrete initial value, not just
   "a few hundred milliseconds" as prose — hardware validation may
   revise it), measured with the same wrap-safe `futureMillis()`/
   `millisHasNowPassed()` pair already used for `dirty_contacts_expiry`
   above, never a raw `millis()` subtraction. (3) **If that
   short bounded retry still doesn't complete: trigger an explicit,
   direct software reset**
   (the ARM Cortex-M `NVIC_SystemReset()` primitive, or this platform's
   SoftDevice-aware equivalent if one is required while BLE is active —
   confirm which at implementation time, since this variant does run a
   BLE SoftDevice) **rather than relying on any watchdog** — this needs
   no prior configuration, no feed logic anywhere else in the main loop,
   and no risk of the "promised a recovery mechanism that was never
   armed" bug this round just found. A software reset resets the USB
   peripheral at the hardware level as a side effect, the same
   peer-visible disconnect/reconnect signal the previous round wanted
   from a watchdog, achieved directly and unconditionally instead of
   contingent on infrastructure that doesn't exist. **This still leaves
   `PARTIAL_FATAL` structurally unreachable from
   `ArduinoSerialInterface::writeFrameChecked()`'s return value** — it
   returns only `ACCEPTED`, `REJECTED_WITH_ZERO_BYTES` (from the
   preflight check), or never returns because the device already reset —
   the caller still never has to decide what to do with a stuck partial
   write, now backed by a mechanism confirmed to actually exist rather
   than assumed.

   **Fix, interface second — add a method, don't change one, and default
   it to the actually-safe mapping, not an optimistic one** (design
   correction #2, round twenty-five: the previous round's base default
   mapped a bare `0` to the clean `REJECTED_WITH_ZERO_BYTES` case for
   *any* unaudited transport — but the pre-fix `ArduinoSerialInterface`
   itself is a concrete, confirmed counterexample: it can write a
   complete header and then return `0` from the payload write alone, so
   "0 means nothing was sent" is not a safe assumption to default to for
   a transport this design hasn't specifically checked):
   ```cpp
   enum class WriteOutcome { ACCEPTED, QUEUED, REJECTED_WITH_ZERO_BYTES, PARTIAL_FATAL };
   using SendToken = uint32_t;  // 0 = no token (nothing to poll for)
   struct SendResult { WriteOutcome outcome; SendToken token; };
   ```
   Do **not** change `BaseSerialInterface::writeFrame()`'s existing
   `size_t` signature. Add a new virtual, `SendResult
   writeFrameChecked(const uint8_t* frame, size_t len)`, with a **default
   implementation in `BaseSerialInterface` itself** that calls the
   existing `writeFrame()` and maps conservatively: **only an exact
   `len` return maps to `{ACCEPTED, 0}`; every other result — including
   `0` — defaults to `{PARTIAL_FATAL, 0}`**, not a clean-rejection
   assumption an unaudited transport hasn't earned. Every companion-radio
   variant/transport this plan hasn't touched keeps compiling and calling
   `writeFrame()` exactly as it does today (this default only matters to
   code that starts calling the new `writeFrameChecked()`, which nothing
   outside this plan's own changes does), so there's still no forced
   cross-platform rewrite. Override `writeFrameChecked()` in
   `ArduinoSerialInterface` with the preflight-check-plus-short-retry
   -plus-software-reset fix above — `PARTIAL_FATAL` is provably
   unreachable from this override, it is genuinely synchronous-to
   -completion by the time it returns, and it always reports `token = 0`
   (nothing to poll — the outcome is already final).

   **`SerialBLEInterface` is not "true all-or-zero," and treating its
   `writeFrame()` return value as a completion signal is the same class
   of premature-success bug this entire design has spent many rounds
   eliminating elsewhere — just reintroduced here** (critique
   high-priority #1, two rounds back, confirmed by rereading
   `SerialBLEInterface.cpp:276-331` directly): `writeFrame()`
   (`:276-296`) only **enqueues** the frame into `send_queue`, in RAM,
   and returns `len` immediately once that copy succeeds — it has not
   yet reached `bleuart`, let alone the air. Actual transmission happens
   **later**, inside `checkRecvFrame()` (`:298-331`), via
   `bleuart.write(...)`, with three distinct real outcomes: a full write
   shifts the frame out as sent (`:311-314`); a **positive but short**
   write is logged as "corrupted" and **the frame is dropped from the
   queue anyway, not retried** (`:315-318`) — a genuine silent-loss path
   already present in this shipping code; a zero-byte write either drops
   the frame (if disconnected, `:320-323`) or keeps it queued for a
   throttled retry (if still connected, `:324-327`).

   **The previous round's fix for this split enqueue from completion
   correctly in concept, but the concrete API it specified cannot
   actually be implemented — confirmed by checking whether the described
   behavior is even expressible in the signatures given, not assumed to
   compile** (critique high-priority #1, round twenty-eight): the
   previous round's `writeFrameChecked(const uint8_t*, size_t)` has
   nowhere to return (or receive) a correlation token, so
   `SerialBLEInterface` had no way to populate the `send_queue_record_ids[]`
   array it was described as maintaining, and `SendCompletionOutcome`'s
   values were reported per-`record_id` — but this design's own RAM
   -queue path uses `record_id == 0` for every non-history-backed live
   message, so multiple concurrently-queued live frames would have been
   indistinguishable from each other and from "no completion to report."
   The described `QUEUED` return value also wasn't a member of the
   `WriteOutcome` enum as declared. **Fix, per critique's design
   correction #1 — use transport-generated tokens for send correlation,
   not persistence ids, which have a different lifetime and meaning**:
   `writeFrameChecked()` now returns the `SendResult{outcome, token}`
   pair above. `SerialBLEInterface`, on successful enqueue, generates a
   fresh, transport-owned `SendToken` (a simple monotonically-increasing
   counter is sufficient — it only needs to be unique among currently
   -outstanding sends, not globally unique or unpredictable), stores it
   in a parallel `send_queue_tokens[]` array (replacing any
   `record_id`-keyed tracking at the transport layer entirely — the
   transport now knows nothing about message-history semantics, only
   tokens), and returns `{QUEUED, that_token}`. **`MyMesh` owns the
   token-to-action mapping**, not the transport: a small fixed-size table
   (sized for the few concurrently-meaningful completions this design
   actually tracks — the single in-flight sync send below, plus the
   identity-recovery acknowledgment; ordinary untracked traffic simply
   has no table entry, and its eventual completion is polled and
   discarded with no action, an explicitly valid outcome) mapping
   `SendToken → {action kind, associated record_id if any}`.

   ```cpp
   enum class SendCompletionOutcome { SENT_FULL, DROPPED_DISCONNECTED, DROPPED_PARTIAL };
   bool BaseSerialInterface::pollSendCompletion(SendToken& out_token, SendCompletionOutcome& out_outcome);
   ```
   Default implementation in the base class returns `false` (nothing to
   report) — correct as-is for `ArduinoSerialInterface`, which always
   reports `token = 0` from `writeFrameChecked()` and therefore never has
   anything for a caller to poll.

   **A single "most recently resolved" result cannot represent a bulk
   disconnect dropping several queued frames at once — a second,
   independent gap in the previous round's design, confirmed against
   `FRAME_QUEUE_SIZE = 12`** (critique high-priority #3, two rounds
   back): `checkRecvFrame()`'s existing disconnect path clears the
   *entire* `send_queue` in one operation (`send_queue_len = 0`); a
   single last-resolved-completion slot can preserve at most one of up
   to twelve dropped tokens, silently losing the rest — including,
   potentially, whichever token `MyMesh`'s recovery-acknowledgment
   timeout path or the in-flight sync holder below was actually waiting
   on, leaving that wait stuck until its own independent timeout (if any)
   eventually fires, or forever if it has none.

   **A completion FIFO merely sized to `FRAME_QUEUE_SIZE` is not
   actually overflow-proof, and claiming it was is a real, confirmed
   miscount, not just an unstated edge case** (critique high-priority
   #1, round twenty-nine): `shiftSendQueueLeft()` — confirmed at
   `SerialBLEInterface.cpp:211`, called immediately in all three
   resolution branches (`:314,318,323`) — removes a resolved entry from
   `send_queue` **the moment it resolves**, independent of whether
   `MyMesh` has polled that completion out of the FIFO yet. This means a
   resolved-but-unpolled completion can sit in the FIFO *while its freed
   `send_queue` slot is filled by a brand-new enqueue* — `send_queue_len`
   and `completion_fifo_len` are not mutually exclusive counts, and their
   *sum* can exceed `FRAME_QUEUE_SIZE`: start with all 12 slots queued,
   resolve one (11 queued + 1 unpolled completion), enqueue a new frame
   into the freed slot (12 queued + 1 unpolled completion = 13 total),
   then a bulk disconnect tries to push 12 more completions into a FIFO
   that already holds one and only has room for 12.

   **Fix: reserve completion capacity at enqueue-admission time, not
   just at send-queue-admission time** (design correction #1, two rounds
   back — critique's own "simplest and testable" option): the admission
   check becomes `send_queue_len + completion_fifo_len >=
   FRAME_QUEUE_SIZE` — reject (`REJECTED_WITH_ZERO_BYTES`) a new enqueue
   whenever no completion-FIFO capacity remains reserved for its eventual
   outcome, not only when the send queue itself is nominally full.

   **This bound only actually holds if every single insertion into
   `send_queue` goes through it — and the previous round's fix only
   touched the new `writeFrameChecked()` path, leaving the pre-existing
   `writeFrame()` virtual's own separate, unmodified admission check
   (`send_queue_len >= FRAME_QUEUE_SIZE`, `SerialBLEInterface.cpp:284`)
   free to bypass it entirely** (critique high-priority #1, round thirty
   — confirmed by counting: `MyMesh.cpp` has **54** existing call sites
   calling `_serial->writeFrame()` directly, the dominant enqueue path
   in this codebase today, not a remote edge case this design could
   afford to leave unconverted). A legacy `writeFrame()` enqueue can
   refill a send slot while the completion FIFO still holds unread
   events, recreating the exact combined-count overflow the fix above
   claims is now structurally impossible — and a legacy entry has no
   generated token to place in `send_queue_tokens[]` in the first place,
   leaving that array's metadata undefined for whichever slot it
   occupies once shifted, disconnected, or completed.

   **Fix: one internal primitive both public methods delegate to, so the
   combined-capacity rule and token bookkeeping are enforced exactly
   once, for every insertion, not duplicated per caller** (design
   correction #1, round thirty):
   ```cpp
   bool SerialBLEInterface::tryEnqueue(const uint8_t* frame, size_t len, SendToken token);
   ```
   `writeFrameChecked()` calls `tryEnqueue(frame, len,
   generateFreshToken())`. The existing `writeFrame()` virtual (its
   `size_t` signature and all 54 call sites **unchanged** — this is
   purely an internal routing fix, not a caller-facing migration) calls
   `tryEnqueue(frame, len, 0)` — **token `0` marks a legacy, untracked
   entry**. `tryEnqueue()` itself enforces the combined admission rule
   against *every* insertion regardless of which public method called
   it, and stores the token (`0` or nonzero) in `send_queue_tokens[]` in
   lockstep with the frame, so the array is never left with undefined
   metadata for any slot. **On resolution, a token-`0` entry still counts
   toward `send_queue_len` for admission purposes (so it can never bypass
   reserved completion capacity) but does *not* push anything onto the
   completion FIFO** — nothing is polling for token `0`, so there is
   nothing to report, and pushing one would waste reserved FIFO capacity
   the admission check is meant to protect. On disconnect,
   `checkRecvFrame()`'s existing clear becomes: push one
   `{token, DROPPED_DISCONNECTED}` completion per still-queued *nonzero
   -token* entry before clearing the queue array (token-`0` entries are
   simply dropped with no completion, matching their own no-completion
   contract) — not a bare length reset. Callers drain
   `pollSendCompletion()` in a loop each tick (or until it returns
   `false`) rather than checking it once, since more than one completion
   can be pending at a time. Add fixtures: critique's exact counterexample
   — resolve one checked send leaving its completion unpolled, enqueue
   into the freed slot via *legacy* `writeFrame()`, refill to capacity,
   then bulk-disconnect — asserting the combined bound still holds and
   every nonzero-token entry still produces exactly one completion; and a
   mixed-traffic fixture (legacy and checked enqueues interleaved)
   confirming `send_queue_tokens[]` stays correctly aligned with
   `send_queue[]` through shifts from either kind of entry.

   **A stable in-flight holder for RAM-queue sends, not "leave it queued
   and hope nothing else touches it" — the previous round never actually
   protected the still-`offline_queue`-resident head entry from
   concurrent mutation while its BLE completion was pending, a real,
   confirmed gap** (critique high-priority #2, design correction #2,
   round twenty-eight): leaving the head entry in `offline_queue` between
   `QUEUED` and its eventual completion means (1) a second
   `CMD_SYNC_NEXT_MESSAGE` call before completion would `peekOfflineQueue()`
   the *same* still-present head again and enqueue it a *second* time,
   creating duplicate in-flight sends for one record; (2)
   `addToOfflineQueue()`'s existing eviction logic (already documented
   elsewhere in this design as capable of shifting/deleting the oldest
   channel-message entry when the queue is full) could shift or delete
   the in-flight entry out from under its own pending completion. **Fix:
   make RAM-queue sync delivery single-flight, via a dedicated holder
   that removes the selected frame from `offline_queue` at the moment
   its enqueue is confirmed, not at the moment completion resolves**:
   ```cpp
   enum class InFlightState { FREE, PENDING, NEEDS_RETRY };
   struct InFlightSyncFrame {
     InFlightState state;
     uint8_t frame[MAX_FRAME_SIZE];
     size_t len;
     uint64_t record_id;   // 0 for RAM-only/live frames
     SendToken token;      // meaningful only while state == PENDING
   } _inflight_sync;
   ```
   Sequence: `peekOfflineQueue()` (still non-removing) → call
   `writeFrameChecked()` on the peeked frame → **on `QUEUED` specifically**
   (BLE): copy the frame/`record_id` into `_inflight_sync`, store the
   returned token, set `state = PENDING`, and **only now** call
   `popOfflineQueue()` — the frame is removed from the array at exactly
   the point it becomes durably tracked elsewhere, never leaving a window
   where it's both still in the array *and* already in flight. On
   `ACCEPTED` (USB, synchronous): `popOfflineQueue()` and
   `clearPendingSync()` immediately, `_inflight_sync` never populated. On
   `REJECTED_WITH_ZERO_BYTES`/`PARTIAL_FATAL`: leave `offline_queue`
   untouched exactly as already specified — nothing was queued, so
   nothing needs to move.

   **The previous round's drop-recovery design assumed a guarantee this
   plan's own eviction policy doesn't actually make, and its RAM-restore
   path had no capacity guarantee either — both confirmed against this
   design's own established rules, not new assumptions** (critique
   high-priority #2, round twenty-nine): for `record_id != 0`, discarding
   the holder on a drop and "assuming the persisted record remains
   available" is not safe — this design's own global slot-pressure
   eviction tier order (cleared CLI, pending CLI, cleared visible,
   **pending visible**, in that order) explicitly allows evicting a
   still-`PENDING_SYNC` visible record as its last resort, and
   `clearPendingSync()` already treats an evicted id as a silent no-op —
   so a record enqueued for BLE send, evicted by slot pressure before its
   completion resolves, then dropped, would leave nothing behind once the
   holder discards. Separately, for `record_id == 0`, "restore to the
   front of `offline_queue`" assumes room exists — but incoming traffic
   can fill the queue while the send is in flight, and the existing
   eviction policy only frees room by evicting the *oldest* channel
   message when *adding* a new one, not when *restoring* a previously
   -removed entry; there's no guaranteed free slot to restore into.

   **Fix: the holder itself is the retry source — never re-derive from
   `offline_queue` or flash after a drop, regardless of `record_id`**
   (design correction #2, round twenty-nine): on any dropped outcome
   (`DROPPED_DISCONNECTED`/`DROPPED_PARTIAL`), set `_inflight_sync.state
   = NEEDS_RETRY` (never discard the holder or fall back to
   `FREE`/re-queueing) — the frame bytes already captured in the holder
   at enqueue time are the retry source, independent of whatever
   happened to `offline_queue` or the flash record afterward. **A new
   `CMD_SYNC_NEXT_MESSAGE` call, seeing `state == NEEDS_RETRY`, retries
   directly from the holder** — calls `writeFrameChecked()` again on
   `_inflight_sync.frame`/`len` without touching `offline_queue` or
   flash at all — needing no queue reinsertion, working whether or not
   the flash record was evicted or `offline_queue` has room, and never
   losing the frame while it's the only durable copy in flight. Only on
   a confirmed `SENT_FULL` does the sequence complete: clear
   `PENDING_SYNC` **if** `record_id != 0` **and** the record still
   exists (`clearPendingSync()`'s existing evicted-id-is-a-no-op
   behavior handles the case where it doesn't, correctly, since the
   frame was already sent regardless of whether the flash bookkeeping
   still has anywhere to record that), then `state = FREE`.

   **While `_inflight_sync.state != FREE`** (either `PENDING`, still
   awaiting completion, or `NEEDS_RETRY`, about to be retried), **a new
   `CMD_SYNC_NEXT_MESSAGE` call does not peek `offline_queue` again** —
   it services the holder first (poll completion if `PENDING`; retry
   directly if `NEEDS_RETRY`), never falling through to a fresh
   `offline_queue`/flash-scan pull while the holder is occupied.

   **`DROPPED_PARTIAL` forces a BLE disconnect before any further framed
   message is sent** (unchanged from the previous round's reasoning,
   restated against the corrected API): a positive partial
   `bleuart.write()` risks leaving the companion app's framing parser
   desynchronized about how many more payload bytes to expect, the same
   class of risk USB's partial-header case has; BLE's connection
   -oriented semantics make a forced disconnect a genuine, peer-visible
   resync signal (unlike USB's discredited `disable()`/`enable()` no-op —
   a real BLE disconnect *is* observable by the companion app's OS-level
   Bluetooth stack).

   **The same single-flight/holder/token-table pattern applies to the
   identity-recovery acknowledgment** (Part A's fix, above) — its
   completion token is tracked in the same small `MyMesh`-owned table,
   drained by the same `pollSendCompletion()` loop, with its own already
   -specified timeout as the bounded fallback if the token's completion
   is ever lost to a disconnect that outpaces the FIFO fix above (should
   not happen given the FIFO is now lossless, but the existing timeout
   remains the correct backstop regardless).

   Add tests, rewritten this round around the preflight/short-retry/
   software-reset contract (design correction #2's explicit ask — the
   previous round's own test list still described the superseded
   open-ended-retry-plus-watchdog design and must not survive alongside
   the corrected mechanism): a fake `Stream` reporting insufficient
   `availableForWrite()` — asserting the write is declined atomically,
   zero bytes touch the fake wire, and the result is
   `REJECTED_WITH_ZERO_BYTES`; a fake `Stream` reporting sufficient space
   that then still returns a short write (the narrow residual race) —
   asserting the short bounded retry attempts completion and, on success,
   `ACCEPTED`; the same case but the short retry never completes —
   asserting the software reset primitive is invoked (a fake/mockable
   reset call in the native test build, not an actual device reset) and
   that no code path returns a result claiming partial success;
   **boundary fixtures for `USB_PARTIAL_WRITE_RETRY_TIMEOUT_MS`**
   (critique high-priority #3, round thirty — pinning a constant is
   incomplete without asserting its edges): a fake clock advanced to
   exactly `USB_PARTIAL_WRITE_RETRY_TIMEOUT_MS - 1` with the remainder
   still incomplete — asserting the retry has not yet given up; advanced
   to exactly `USB_PARTIAL_WRITE_RETRY_TIMEOUT_MS` with the remainder
   still incomplete — asserting the software reset now fires; and a
   fixture where the remainder completes one tick before the bound —
   asserting `ACCEPTED`, not a reset, confirming success-just-before
   -expiry is not misclassified as a timeout;
   **`SerialBLEInterface`'s `writeFrameChecked()`/`pollSendCompletion()`
   pair, tested separately per Part C's revised design above — not a
   trivial all-or-zero mapping** (an earlier draft of this note wrongly
   called BLE trivial; corrected this round, critique high-priority #1):
   `QUEUED` on successful enqueue, followed independently by
   `SENT_FULL`/`DROPPED_DISCONNECTED`/`DROPPED_PARTIAL` from a later
   `pollSendCompletion()` poll, exercised as their own fixtures per Part
   C's BLE post-enqueue completion-loss test above; and the
   `BaseSerialInterface` default `writeFrameChecked()`
   mapping exercised against a generic fake transport returning a
   short-but-nonzero result — asserting it maps to `PARTIAL_FATAL`, not
   `REJECTED_WITH_ZERO_BYTES`, confirming the conservative default
   actually is conservative. Hardware verification: confirm
   `availableForWrite()`'s real fidelity on the target USB-CDC stack, and
   that the chosen reset primitive both compiles and executes correctly
   while the BLE SoftDevice is active.

   - **On `SerialBLEInterface` specifically, `writeFrameChecked()` can
     also return `QUEUED`, which routes through the `_inflight_sync`
     single-flight holder (Part C's design above), not a deferred
     pop-in-place** (critique high-priority #1/#2, round twenty-eight,
     correcting the previous round's "leave it queued, defer the pop"
     design, which had no protection against a second concurrent pull or
     `addToOfflineQueue()`'s own eviction logic touching the still
     -in-`offline_queue` entry). This applies to all three call sites
     below (RAM-queue delivery, contact-record delivery, channel-record
     delivery) — stated once here rather than repeated at each one.
   - **If `_inflight_sync.state == PENDING`**: poll `pollSendCompletion()`
     for `_inflight_sync.token` first, before doing anything else this
     call. If it resolves to `SENT_FULL`: clear `PENDING_SYNC` if
     `record_id != 0` (and the record still exists — a no-op otherwise,
     per `clearPendingSync()`'s existing behavior), set `state = FREE`,
     then fall through to the normal servicing below using this same
     call. If it resolves to `DROPPED_DISCONNECTED`/`DROPPED_PARTIAL`:
     set `state = NEEDS_RETRY` (never discard the holder or touch
     `offline_queue`/flash — critique high-priority #2, round twenty
     -nine, corrected from the previous round's record-id-dependent
     discard-and-assume design); `DROPPED_PARTIAL` also forces a BLE
     disconnect before continuing. **If not yet resolved: send no
     response at all** — explicitly not `RESP_CODE_NO_MORE_MESSAGES`,
     which would incorrectly tell the app the backlog is fully drained
     while a delivery is still genuinely unresolved (critique
     high-priority #4, round twenty-nine — pinning one exact wire
     behavior rather than the previous round's ambiguous "as if nothing
     new is available," which could have been read either way). This
     matches the same silence-not-a-terminal-marker policy already
     established for a rejected/partial write elsewhere in this design,
     rather than introducing a third, distinct response shape.
   - **If `_inflight_sync.state == NEEDS_RETRY`**: retry directly from
     the holder — call `writeFrameChecked()` again on
     `_inflight_sync.frame`/`len`, without touching `offline_queue` or
     flash — and apply the identical `QUEUED`/`ACCEPTED`/rejected
     handling as a fresh send (updating `_inflight_sync.token` on a new
     `QUEUED`, `state = FREE` immediately on `ACCEPTED`, remaining
     `NEEDS_RETRY` on another rejection). This is the same holder, not a
     new one — no `offline_queue`/flash lookup is ever needed to retry
     it.
   - **Otherwise** (`_inflight_sync.state == FREE`): call
     `peekOfflineQueue(out_frame, popped_record_id)`. If it returns a
     frame: call `_serial->writeFrameChecked(out_frame, out_len)`. **If it
     returns `ACCEPTED`** (synchronous, e.g. USB): `popOfflineQueue()`,
     then, if `popped_record_id != 0`, call
     `_store->clearPendingSync(popped_record_id)` — see the failure
     policy immediately below for what "if this returns false" means.
     **If it returns `QUEUED` (BLE)**: copy the frame and
     `popped_record_id` into `_inflight_sync`, store the returned token,
     set `state = PENDING`, and **only now** call `popOfflineQueue()` —
     no clear/pop of `PENDING_SYNC` yet; that happens on a later call
     once polling (above) confirms `SENT_FULL`. **If it returns
     `REJECTED_WITH_ZERO_BYTES` or `PARTIAL_FATAL`**: do **not** pop, do
     **not** clear anything, and do **not** populate `_inflight_sync` —
     the frame stays at the head of `offline_queue` for the next poll,
     exactly as if this call had found nothing new to do differently
     (for `PARTIAL_FATAL` specifically, the interface layer itself
     withholds any further write attempt until its own connection-reset
     completes, per the transport fix above — the handler doesn't need
     its own separate wait). **Send no response at all — do not attempt
     an error frame through the same transport call that just failed to
     accept the data frame** (design correction #3, four rounds back —
     a rejected/partial write for the *data* frame most often means the
     transport itself is momentarily saturated, absent, or mid-reset;
     attempting a *second* write for an error response through that same
     transport is likely to fail identically, and the app's own
     request/response timeout is already the correct, existing recovery
     path here).
   - If `offline_queue` was empty (`out_len == 0`): **before** falling
     back to `RESP_CODE_NO_MORE_MESSAGES`, loop calling
     `_store->getOldestPendingAfter(after_id, rec)` (starting
     `after_id = 0`, see Part B's revised signature — a tri-state
     `PendingScanResult`, not `bool`, specifically so a storage failure
     can never be reported to the phone as "backlog fully drained"):
     - **`FOUND`, contact record**: build the frame via the shared
       builder, call `_serial->writeFrameChecked()`. **If it returns
       `ACCEPTED`**: `clearPendingSync(rec.record_id)`, stop the loop
       (one message per `CMD_SYNC_NEXT_MESSAGE` call, matching existing
       behavior). **If it returns `QUEUED`**: populate `_inflight_sync`
       with the **built frame bytes/length**, `record_id = rec.record_id`,
       and the returned token, set `state = PENDING`, stop the loop —
       capturing the frame bytes here too (not just `record_id`) is what
       lets a later `NEEDS_RETRY` retry directly from the holder without
       re-scanning flash or rebuilding the frame, the same guarantee the
       RAM-queue path already gets (critique high-priority #2, round
       twenty-nine — this applies uniformly to every `_inflight_sync`
       producer, not only the RAM-queue one). A later call's holder
       -servicing branch (above) performs the deferred `clearPendingSync()`
       once `SENT_FULL` resolves, or retries directly from the captured
       frame on a drop — never re-deriving from flash, which the eviction
       -during-flight finding above shows cannot be assumed still
       available. **Otherwise** (`REJECTED_WITH_ZERO_BYTES`/
       `PARTIAL_FATAL`): do **not** clear `PENDING_SYNC` — the record
       stays pending for a later poll — and, same correction as above,
       send no response rather than attempting an error frame through the
       transport that just rejected the data frame.
     - **`FOUND`, channel record**: look up the current `channel_idx` by
       comparing `sha256(channel.secret)` against `rec.source_id` for
       each configured channel slot. **If a match is found**: build, call
       `_serial->writeFrameChecked()`, and apply the identical
       accepted-or-queued-or-don't-clear-or-respond rule above. **If no
       match** (channel
       deleted/replaced since the message arrived — out of scope to
       *cause* this pass, per Part A #6, but the code must still handle
       it defensively, and is now a real possibility regardless of this
       plan's own scope — channel deletion already exists via the
       *existing* BLE protocol, `CMD_SET_CHANNEL` with an empty
       name/secret, `docs/companion_protocol.md:459-460`): do **not**
       clear `PENDING_SYNC` (the record isn't deliverable, but it also
       isn't resolved — leave it for a channel that might reappear), set
       `after_id = rec.record_id`, and loop again to try the next-oldest
       pending record within this same poll — no artificial cap, since
       `getOldestPendingAfter()` naturally terminates once it's scanned
       past the last pending record.
     - **`NONE`**: only now write `RESP_CODE_NO_MORE_MESSAGES` — this is
       the one result that means both queues are genuinely empty of
       anything deliverable.
     - **`ERROR`** (a real gap in the previous draft, which had no way to
       distinguish this from `NONE` at all): **must not** produce
       `RESP_CODE_NO_MORE_MESSAGES` — that would tell the phone the
       backlog is fully drained when it's merely unavailable right now,
       and the app may stop polling with no guaranteed later push once
       the store recovers. **This case is a *storage*-side failure
       (the flash scan itself failed), not a transport failure — the
       transport is presumed still capable of accepting a response here,
       unlike the `writeFrame()`-rejected cases above** (design
       correction #3, round twenty-two — the distinction that makes
       sending an explicit error response correct in this branch but
       wrong in the `writeFrame()`-failure branches). Produce the
       protocol's existing error response instead (or another explicit,
       retryable outcome — the exact wire code isn't critical, but it
       must be distinguishable from "drained" on the app side). Add a
       handler test: a transient storage failure
       occurs midway through pending drain — pending state remains set
       (nothing gets incorrectly cleared), and the app is told "error/try
       again," never "no more messages."
   - Flash reads only happen on the (already rare) "queue empty" branch,
     not the hot path.
   - **`clearPendingSync()` failure policy** (critique high-priority #3,
     six rounds back): the write-before-clear ordering already chosen
     (write to serial first, clear second) means this design accepts
     *possible duplicate delivery* over *possible message loss* as its
     tradeoff — so failure to clear should fail toward the same side: if
     `clearPendingSync()` returns `false` (the flash write to clear the
     flag didn't happen), log it and leave `PENDING_SYNC` set. The message
     may be resent on a later poll or after a reboot — consistent with the
     tradeoff already implied by the ordering, not a new risk introduced
     by this specific failure mode.
   - **The sync handler has two independent outcomes per attempt, and
     both must be part of its documented result contract, not just
     implicit in the mechanical steps above** (design correction #1, this
     round): (1) *found* — whether `peekOfflineQueue()`/
     `getOldestPendingAfter()` located something pending at all (`FOUND`/
     `NONE`/`ERROR` per the tri-state scan result), and (2) *transport
     accepted* — whether `_serial->writeFrameChecked()` then returned
     `ACCEPTED` for whatever was found (not merely "returned the full
     frame length,"
     now that `WriteOutcome` distinguishes `REJECTED_WITH_ZERO_BYTES`
     from `PARTIAL_FATAL` above). **A test asserting "the handler
     behaved correctly" must check both independently — "the builder
     succeeded" or "`writeFrame()` was called" is not evidence of
     delivery, only an `ACCEPTED` outcome is.** Only `ACCEPTED` permits
     `clearPendingSync()`/`popOfflineQueue()`; a *found*-but-not-
     *accepted* attempt must leave all persisted/queued state exactly as
     it was and **send no response** — corrected this round from an
     earlier draft's stale "respond with a retryable error" sentence,
     which survived here even after the mechanical rule and test list
     elsewhere in this same section were already updated to require
     silence (critique high-priority #3, round twenty-three, "one stale
     sentence" finding).
   - **Live-queue-first can starve flash-pending backlog** (critique
     high-priority #4): serving `offline_queue` before ever checking flash
     pending means a continuously busy device could in principle delay
     older reboot-recovered backlog indefinitely. **Accepted as-is for
     this pass**, given `OFFLINE_QUEUE_SIZE=256` is large and a connected
     app draining regularly will reach the empty-queue branch often in
     practice — but stated explicitly here as a known tradeoff, not
     silently assumed away. If real-world use shows backlog going stale,
     a future refinement could interleave one flash-pending frame every N
     live pops, or prefer pending records older than the live queue's
     oldest entry.
4. **Frame builders take the target-version layout explicitly** (critique
   design correction #5): existing live frames branch on
   `app_target_ver >= 3` for V3 response codes/SNR/reserved bytes
   (`MyMesh.cpp:432,545`). The shared builders take a `bool use_v3` (or
   the raw `app_target_ver`) as a **call-time parameter**, supplied by
   whichever call site invokes them (live path: current live
   `app_target_ver`; flash-fallback path: current `app_target_ver` at
   delivery time, same variable, just evaluated later) — never persisted
   per-record. A record written under a v2-app connection but delivered
   after the app negotiates v3 (or vice versa across a reconnect) should
   render in whatever layout is current *at delivery time*, matching how
   the live path already behaves moment-to-moment.
5. **Eviction can still drop an undelivered pending record — and can do
   so before every cleared record is exhausted, by design** (corrected:
   this item previously said the superseded "prefer evicting non-pending
   records first, a pending record is only reached once everything is
   pending" summary, which stopped being true once Part B adopted
   history-first global eviction — a pending **CLI** record is
   intentionally evicted *before* a cleared **visible** record, per Part
   B's explicit tier order: cleared CLI, pending CLI, cleared visible,
   pending visible. So pending-record loss is not restricted to the
   "everything is pending" extreme case — it can happen specifically
   whenever the pending record is CLI and cleared visible history still
   exists elsewhere in the file, exactly as designed.) See Part B's
   eviction-preference policy for the authoritative tier order; this item
   exists only to flag that *pending records can be lost at all*, not to
   restate (incorrectly) exactly when.
6. **On boot**: pending state is **not** inferred from "everything in the
   history file" (v2's bug) — it's simply whatever records still have
   `PENDING_SYNC` set, which `getOldestPendingAfter()` scans for directly.
   Delivered-and-retained history records have the flag already cleared
   from the prior session (or never gained a live RAM twin to begin with,
   for the same reason) and are correctly never resent.
7. **`needs_drain`, the RAM list from v2, is gone entirely** — superseded
   by scanning for `PENDING_SYNC` directly against the persisted file on
   the "queue empty" branch. Simpler than maintaining a parallel RAM
   structure, and the flash scan is bounded by the (currently ~100-slot)
   record file.

**Frame reconstruction — shared helper, not duplicated inline**: extract
two pure builders — `buildContactMsgFrame(fields..., bool use_v3)` and
`buildChannelMsgFrame(fields..., bool use_v3)` — matching the existing
`RESP_CODE_CONTACT_MSG_RECV(_V3)`/`RESP_CODE_CHANNEL_MSG_RECV(_V3)` byte
layouts exactly, taking plain scalar fields (not a live `mesh::Packet*`).
Use them from **both** the live receive paths (`queueMessage()`,
`onChannelMessageRecv()`) and the flash-fallback path in step 3 above, so
there's exactly one place that knows the wire layout — avoids byte-layout
drift, and gives native tests a stable, pure, host-testable target.

**Net effect, stated accurately** (critique design correction #2 —
"exactly once" overstated the actual guarantee): app behavior is
unchanged for anything actually pulled during the session it arrived in
(still delivered via the same live `offline_queue` path as today). The
only new thing it can see is backlog that was staged but never handed to
serial before a reboot — surfaced the next time it polls
`CMD_SYNC_NEXT_MESSAGE`. This is **best-effort delivery, biased toward
possible duplicates over possible loss** with the unchanged protocol (no
app-level ack exists to make a stronger guarantee possible): a
`clearPendingSync()` failure after a `writeFrameChecked()` returning
`ACCEPTED` can cause a resend on a later poll/reboot (duplicate); a BLE
link drop
between the device writing the frame and the app persisting it is not
retried (the one-sided loss case already true of the existing live path
today, unchanged by this plan). Neither "exactly once" nor "never
duplicated" is an accurate characterization — tests and any future caller
should not assume either.

## Part D — On-device message history UI

1. `ContactDetailScreen`: add a 4th widget — "View messages" `ActionWidget`
   → push a new shared `MessageHistoryScreen` configured with this
   contact's `MsgLogKey` (`type=1, id=pub_key`).
2. `ChannelDetailScreen` (Part A): same "View messages" entry, keyed by
   `type=0, id=sha256(channel.secret)` — **not** the raw secret (this had
   drifted out of sync with Part B's record format, which uses the digest;
   fixed here, see "Changes from this critique round" at the bottom).
   **UI code should never construct this by hand** — add a small facade
   helper, e.g. `MyMesh::makeChannelMsgLogKey(const ChannelDetails&)` /
   `makeContactMsgLogKey(const ContactInfo&)`, so `type=0/1` and
   raw-vs-digest are decided in exactly one place, not re-derived
   ad-hoc at every call site (which is exactly how this mismatch
   happened once already).
3. `MessageHistoryScreen` (new, generic): scrollable list, reads via a
   narrow `MyMesh` facade exposing the **same result semantics** as
   `DataStore::getVisibleMessagePage()` (one call returns both the page
   and the current total visible count together, see Part B) — corrected
   wording: "mirrors the API 1:1" (an earlier draft's phrasing) overstates
   what's wanted here. The facade should present this as a `MyMesh`-level
   operation with its own signature if that's cleaner for callers, not
   necessarily forward `DataStore`'s exact parameter list/types verbatim
   — the point is keeping storage/filesystem details out of UI code
   (`MsgLogRecord`, `MsgLogKey` internals, etc. stay behind the facade
   boundary), not making the facade a transparent passthrough. **Not**
   direct `DataStore` access from UI code, since `UITask` doesn't
   currently hold a `DataStore*` and shouldn't need to learn storage
   internals just to list messages. **CLI records are excluded by the
   API itself, not filtered after rendering** — an earlier draft had
   `MessageHistoryScreen` filter `txt_type == TXT_TYPE_CLI_DATA` out at
   render time while the underlying accessors still counted/indexed
   *all* types including CLI. That's a real bug: hidden records would
   still consume indices and scroll bounds, producing blank rows, a
   reported count exceeding what's actually displayable, or a source
   containing only CLI data showing an empty screen with a nonzero
   scroll range. Fixed by moving the filter into
   `getVisibleMessagePage()` themselves (Part
   B's API) — CLI records are simply outside this API's universe, never
   present to filter out later.
   **Page-fetched, not one record per call** (critique design correction
   #1 — a naive single-record-per-call design would scan the entire
   ~20-30-slot file once per visible row plus once for the count, i.e.
   up to 5 full-file scans per render/scroll step; `getVisibleMessagePage()`
   does one scan and fills `VISIBLE_ROWS` (4, matching
   `ContactListScreen`'s own constant) records at once — at most ~1 KiB
   decoded, owned by the screen, not a transient stack local in a
   `render()`/`handleInput()` callback, mirroring `ContactListScreen`'s
   existing per-visible-row fetch pattern in spirit while batching 4 at a
   time instead of 1). **Before implementing, measure `sizeof(MsgLogRecord)`
   in the target build** and include this ~1 KiB footprint in whatever
   RAM budget check this project already does for the board, alongside
   `sizeof(Frame)` and the queue-metadata array.

   **Never pass `record.text`/`record.origin` directly to
   `translateUTF8ToBlocks()` — a real buffer over-read, not a style
   preference.** `text[160]` has an explicit `text_len` and legitimately
   permits `text_len == 160` (the full field, no byte left over for a
   NUL). Both `DisplayDriver::translateUTF8ToBlocks()` and the Polish
   override (`DisplayDriver.h`/its override) scan with
   `for (...; src[i] != 0; ...)` and read `src[i + 1]` as a lookahead —
   fed a non-NUL-terminated 160-byte field directly, this reads at least
   one byte past `text[160]`'s end (into whatever follows it in the
   decoded `MsgLogRecord`), and the `src[i+1]` lookahead can read one byte
   further still. **Before rendering, copy exactly `text_len` bytes into
   a 161-byte scratch buffer, set `scratch[text_len] = 0`, and transcode
   from that buffer** — never the raw record field. Apply the same
   bounded-copy pattern to `origin` (32 bytes, no explicit length field of
   its own) into a 33-byte scratch, always forcing the last byte to `0`
   regardless of the field's actual content, since nothing in this
   record format guarantees `origin` is NUL-terminated either. Frame
   reconstruction (Part C, replaying a record into a BLE frame) continues
   using the explicit `text_len`/raw bytes directly — this bounded-copy
   requirement is specific to feeding `translateUTF8ToBlocks()`, which is
   the one consumer that scans for a NUL rather than taking an explicit
   length. Add a test: a full 160-byte non-NUL message whose last two
   bytes are a valid 2-byte UTF-8 lead+continuation pair, confirming the
   bounded copy renders correctly with no over-read (a native/host test
   can at least confirm no out-of-bounds read is attempted, e.g. via
   `ASAN` if available in `env:native`, alongside the correctness check).
4. Because history is now durable (Part B/C fix), this screen's contents
   do **not** shrink after a phone sync — it reflects the same
   last-N-visible ring regardless of BLE activity, which is the behavior
   actually implied by calling this "message history." (CLI records are
   never part of this "N," per Part B's revised eviction/cap policy —
   they're pending-sync backlog, evicted first once delivered, not
   competing with visible messages for the retention slots this screen
   shows.)

## Part E — Testing

**Host-test architecture, defined explicitly before the test list below —
without this, the list is aspirational, not runnable** (a real gap: this
plan assumed the extensive test list below could just run under the
existing native test setup. Confirmed it can't, as specified —
`[env:native]`'s `build_src_filter` (`platformio.ini:158-170`) excludes
everything except `../src/Utils.cpp`; it doesn't compile `DataStore.cpp`,
`MyMesh.cpp`, or anything in `examples/companion_radio/`. Meanwhile, this
feature's guarded code only exists behind `ENABLE_MESSAGE_HISTORY`, which
`env:native` doesn't define at all. Neither gap is something "add a test"
fixes by itself — the environment has to exist first):

1. **Extract testable logic into production units with no Arduino/`File`
   dependency**, taking plain buffers or a small fake-store interface
   instead of real `DataStore`/`File` objects: the record
   encode/decode/CRC/semantic-validation routine, the eviction/selection
   scan logic (both mechanisms), and the pending-drain decision logic
   (`CMD_SYNC_NEXT_MESSAGE`'s branching, as a pure function over a fake
   `offline_queue`/store) all qualify — this is the same shape
   `Widgets.h`/`Nav.h` already take to be host-testable today, applied to
   this feature's logic instead of writing it directly against
   `Adafruit_LittleFS::File` where it can't be exercised without real
   hardware.
2. **Add a dedicated, feature-enabled native test environment** (e.g.
   `env:native_history`) with `-DENABLE_MESSAGE_HISTORY` in its
   `build_flags` and a `build_src_filter` that actually includes the new
   production units from step 1 (plus whatever mocks they need, following
   `test/mocks/`'s existing pattern). This is a new environment, not a
   modification to the existing `[env:native]` — the ordinary
   `[env:native]`/`test_ui_handheld` setup stays exactly as it is today,
   compiled *without* the flag, and doubles as the disabled-path
   regression (proving the rest of `Widgets.h`/`Nav.h` is unaffected by
   this feature existing).
3. **Name both environments explicitly in "Revised implementation order"**
   (done below) rather than leaving "add native tests" as an
   unattributed phrase — every test bullet in the list that follows
   belongs to one of these two environments, and the implementation step
   that introduces each piece of testable logic should say which.
4. **A second, separate category of testable logic needs its own fake
   filesystem adapter — the migration/`saveChannels()` hardening (Part A/B's
   revised design) is not covered by step 1's extraction** (a real gap:
   step 1's production units take plain buffers/a fake-store interface
   because the message-history *record* logic doesn't inherently need to
   simulate file operations — but the migration/`saveChannels()`
   transaction logic **is** file operations: open, read, write, seek,
   close, `rename()`, and their individual failure modes, which is
   exactly what the fault-injection tests specified for those two pieces
   need to exercise deterministically. Part E already correctly
   classifies *actual* `LittleFS` I/O as hardware-only — but the
   *decision logic* around it (when to verify, when to remove a source,
   when to fall back) can and should be host-testable, the same way the
   message-history record logic is). Define a small filesystem adapter
   interface (open/read/write/seek/close/exists/remove/rename) that the
   production migration/`saveChannels()` code is written against instead
   of calling `Adafruit_LittleFS`/`File` directly; provide a real
   implementation (used on target hardware) and a fake, host-testable
   implementation (used under `env:native_history`, following
   `test/mocks/`'s existing pattern) that can inject open/short-write/
   close/rename failures on command. This is what makes the fault-
   injection matrix in steps 3-4 below actually runnable as specified,
   rather than aspirational — and it needs to exist **before** those
   steps are implemented, not discovered as a gap once their tests won't
   compile.

- **Portable/host-testable** (via the `env:native_history` environment
  from step 2 above, testing the production units extracted in step 1 —
  not `test/test_ui_handheld/`, which stays scoped to `Widgets.h`/`Nav.h`
  and does not gain a `DataStore`/`MyMesh` dependency):
  - Scope regression: no test constructs an `appendMessage()` call from
    `onChannelDataRecv()`/`RESP_CODE_CHANNEL_DATA_RECV` — channel data
    datagrams are out of scope for persistence (Part C's scope note) and
    should stay that way unless this plan is explicitly revised. Same for
    outgoing sends (`CMD_SEND_TXT_MSG`/`CMD_SEND_CHANNEL_TXT_MSG`) — this
    is received-message history only (Part B's scope decision).
  - **Record serialization round-trip** (previously untested despite the
    field-by-field encoding requirement): encode a record, decode it,
    fields match exactly; an exact serialized-size assertion (`253`
    bytes, not approximate); a record with `version = 0` or a
    deliberately-corrupted `crc32` is rejected by **all three** readers
    (max-`record_id` scan, `getOldestPendingAfter()`, **and**
    `getVisibleMessagePage()` — all readers
    must share one decode-and-validate routine, not just the delivery-path
    scans) rather than parsed as data; maximum `text_len` (160)
    round-trips correctly; `extra_len = 4` (signed message) round-trips
    its 4 `extra` bytes correctly; a record truncated mid-field
    (simulating a torn read) is rejected, not partially parsed.
  - **The core v6 fix, directly tested**: encode a record with
    `PENDING_SYNC` set, call the real `clearPendingSync()` path, then
    confirm the record is still `crc32`-valid and still returned by
    `getVisibleMessagePage()` after a simulated reopen — this is the
    regression for "clearing pending must never invalidate the record"
    (critique high-priority #1).
  - **Visible-count/page correctness with mixed CLI and visible records**:
    a source with CLI records interleaved among visible ones has
    `getVisibleMessagePage()`'s `out_total_visible` match only the
    visible ones, and its returned page contains contiguous newest-first
    *visible* indices with no blank rows; a source containing only CLI
    data reports
    a count of zero and an empty page, not a nonzero count with nothing
    renderable.
  - **Per-source visible-cap boundary regressions** (the two real bugs
    this round's critique found, tested directly): 19 cleared + 1 pending
    visible record for one key, then a new visible append — the 21st
    visible record is rejected/evicts one of the existing 20, never
    grows past 20 (Bug 1's off-by-one); this key also has a cleared CLI
    record present at the same time — the new visible append does **not**
    evict the CLI record to make room (mechanism 1 excludes CLI
    entirely), it evicts per mechanism 1's own visible-record preference
    instead; all 20 of this key's visible records pending (none cleared)
    — the fallback correctly evicts this key's own oldest pending visible
    record rather than failing the append or reaching for CLI/another
    key's records.
  - **History-first eviction priority, tested explicitly** (Bug 2's fix —
    replaces the previous, self-contradicting "CLI never evicts visible
    history" claim with the actual chosen and now-consistent policy):
    construct a file with a globally pending CLI record and a globally
    cleared visible record (different sources, no empty slots left);
    appending a new record that triggers global eviction (mechanism 2)
    evicts the pending CLI record, not the cleared visible one — visible
    history is protected ahead of CLI reboot-survival, exactly per the
    history-first tier order (cleared CLI, pending CLI, cleared visible,
    pending visible), and no test anywhere claims a stronger guarantee
    (e.g. "CLI reboot backlog always survives") that this design doesn't
    actually provide.
  - Canonicalization regression (critique design correction #3): a record
    written with a short `text`/`origin` and non-signed `extra_len = 0`
    has its unused tail bytes and `extra[4]` zeroed, not left holding
    stale bytes from whatever occupied that slot previously — otherwise
    fixtures become non-deterministic and old message fragments could
    theoretically outlive their logical record.
  - `appendMessage`'s scan/evict decision logic (per-source cap of 20,
    empty-slot preference, global-oldest fallback) — pure logic over
    plain structs, no real filesystem needed. **Regression**: eviction
    ordering is driven by `record_id` alone — construct fake records with
    zero, duplicate, and backward-moving `timestamp` values and confirm
    they have no effect on which record gets evicted (critique
    high-priority #2).
  - `buildContactMsgFrame`/`buildChannelMsgFrame` — byte-for-byte against
    known-good live-frame layouts, for both `TXT_TYPE_PLAIN` and
    `TXT_TYPE_SIGNED_PLAIN` (the latter specifically to catch the
    `extra`/`extra_len` signed-prefix case).
  - `getOldestPendingAfter()`/`clearPendingSync()` against a fake set of
    persisted records: confirms only `PENDING_SYNC`-flagged records are
    returned, **smallest-`record_id`-greater-than-`after_id`-first** (not
    timestamp — critique high-priority #4), and clearing one doesn't
    affect others.
  - Regression (the core v2→v3 fix, directly tested): a record whose
    `PENDING_SYNC` was already cleared (simulating "delivered last
    session, retained for browsing") is **never** returned by
    `getOldestPendingAfter()` — this is what stops the "resend every
    reboot" bug from recurring.
  - Regression: `clearPendingSync(record_id)` for an id that no longer
    exists (slot evicted/reused since it was queued) is a safe no-op, not
    an error or a wrong-record mutation.
  - `getOldestPendingAfter()` skip iteration: oldest pending is an
    unresolvable channel record, next-oldest is a deliverable one — the
    handler's loop (Part C step 3) reaches and delivers the second record
    within the same simulated poll, without an artificial retry cap.
  - `clearPendingSync()` returns `false` (simulated flash write failure)
    after `writeFrameChecked()` returns `ACCEPTED`: `PENDING_SYNC` stays
    set, consistent with the documented "accept possible duplicate over
    possible loss" policy.
  - **`_serial->writeFrameChecked()` returns `REJECTED_WITH_ZERO_BYTES`
    or `PARTIAL_FATAL`, on all three paths this design has** (critique
    high-priority #1, six rounds back — directly reproducing the
    confirmed `SerialBLEInterface::writeFrame()` full-send-queue and
    disconnected cases, plus the USB partial-write case, four rounds
    back): (1) the RAM `offline_queue`
    path — assert `popOfflineQueue()` is never called, the frame remains
    at the head of the queue and is delivered on a subsequent successful
    poll, and (for a nonzero `record_id`) `clearPendingSync()` is never
    called either; (2) the flash-scan contact-record path — assert
    `PENDING_SYNC` remains set and the record is still returned by
    `getOldestPendingAfter()` on a later poll; (3) the flash-scan
    channel-record path — same assertion. **All three assert the handler
    sends no response at all** (design correction #3, round twenty-two —
    corrected from an earlier draft's "retryable error code," which
    doesn't hold up against a transport that just rejected a frame for
    saturation reasons and likely can't accept a second one either) and
    never a success response or `RESP_CODE_NO_MORE_MESSAGES` for the
    frame that wasn't actually accepted. A separate fixture confirms the
    *storage*-scan `ERROR` case (distinct code path, transport presumed
    healthy) still gets an explicit error response, not silence — the two
    cases must not be conflated by a shared test helper.
  - **A full BLE send queue specifically** (`FRAME_QUEUE_SIZE` already
    full, `SerialBLEInterface.cpp:284-287`), not just a synthetic
    zero-return fake — confirms the fake transport used elsewhere in
    these tests models this real, reachable condition rather than only a
    disconnected/no-op stand-in, and that the handler sends nothing
    rather than attempting a second write through the same full queue.
  - **BLE post-enqueue completion loss, critique's explicit ask, round
    twenty-seven — a real gap the previous rounds' tests couldn't catch
    since they all stopped at the first `QUEUED`/`ACCEPTED` result**:
    enqueue a frame successfully (`writeFrameChecked()` returns `QUEUED`),
    then inject a `DROPPED_PARTIAL` (`bleuart.write()` returning a
    positive-but-short count) or `DROPPED_DISCONNECTED` (connection lost
    before the queued frame drains) via `pollSendCompletion()` — asserting
    `clearPendingSync()`/`popOfflineQueue()` were **never** called (the
    handler must not have acted on `QUEUED` alone), the persisted record
    remains pending after the drop, and — for `DROPPED_PARTIAL`
    specifically — the connection-disconnect primitive was invoked before
    any subsequent frame write was attempted. A parallel `SENT_FULL`
    fixture confirms the deferred clear/pop *does* eventually fire once
    real completion is reported.
  - **USB (`ArduinoSerialInterface::writeFrameChecked()`) fixtures,
    replaced this round with the three exact cases the current preflight
    /short-retry/reset contract actually produces** (critique's explicit
    ask, round twenty-eight — the previous version of this paragraph
    still named `writeFrame()`, described a bounded-retry-then-report
    -failure shape, and asked for a "subsequent frame after failure"
    fixture that cannot exist under the current contract, since a
    positive partial write either completes within the pinned retry
    timeout or triggers a software reset and **never returns** — there is
    no boot-surviving "failure" result to send a subsequent frame after):
    (1) **insufficient preflight capacity** — a fake `Stream` reporting
    too little `availableForWrite()`: zero bytes touch the fake wire,
    result is `REJECTED_WITH_ZERO_BYTES`, no retry attempted; (2)
    **post-preflight zero-total-byte write** — preflight passes but the
    actual write still returns `0` (the confirmed TinyUSB host
    -disconnects-just-in-time case): clean `REJECTED_WITH_ZERO_BYTES`,
    no retry, no reset, since nothing was emitted; (3) **positive partial
    write** — a nonzero-but-incomplete write after a passed preflight
    check: completion within the pinned retry timeout reports `ACCEPTED`;
    exceeding the timeout invokes the mock reset primitive (native test
    build) and the call never returns a result at all.
  - Starvation-acceptance regression: with `offline_queue` non-empty,
    `getOldestPendingAfter()` is never consulted (documents the accepted
    live-queue-first tradeoff as an explicit, tested behavior rather than
    an implicit one).
  - **Parallel queue metadata stays in lockstep with `offline_queue[]`**
    (critique design correction #4, six rounds back): every shift, pop,
    and channel-frame-eviction path in `addToOfflineQueue()`/
    `peekOfflineQueue()`/`popOfflineQueue()` (renamed from the previous
    single `getFromOfflineQueue()`, critique high-priority #1, round
    twenty-one — `popOfflineQueue()` specifically is where the shift
    happens now) must move/clear `offline_queue_record_ids[]` entries
    exactly in step with the `Frame` entries they correspond to.
    Specific case to test: fill the queue, trigger the existing
    oldest-channel-message eviction (`MyMesh.cpp:219-231`) by appending
    with no room left, then confirm every *surviving* frame still reports
    its own original `record_id` afterward — a shift that moves `Frame`
    entries but not `offline_queue_record_ids[]` (or vice versa) would
    silently attach the wrong pending record to a later
    `clearPendingSync()` call.
  - `record_id` counter resumes from the max found in the file at boot,
    not reset to 1 — regression for the reboot-collision risk (critique
    design correction #3).
  - `appendMessage()` failure still leaves the live path fully functional:
    `record_id = 0` gets threaded through to `addToOfflineQueue()`, the
    frame is still enqueued and still deliverable (critique design
    correction #2 / lower-priority #3).
  - **(Removed a stale, self-contradicting test here)**: an earlier round
    had a regression asserting "eviction always picks a non-pending
    record over a pending one whenever both exist" — this directly
    contradicted the history-first test above it (which correctly asserts
    a pending CLI record gets evicted before a cleared visible one) and
    was left over from before Part B's two-mechanism redesign. The two
    tests can't both pass against the same implementation; the
    history-first test above is the one that matches the current design,
    this one is deleted rather than "fixed," since nothing about its
    claim survives the redesign.
  - Per-source visible-cap replacement, tested independently from global
    eviction (matching Part B's mechanism 1): for the same key, a cleared
    visible record is replaced before a pending visible record when the
    per-source cap of 20 is reached and both exist for that key.
  - Missing-channel behavior: a pending channel record whose
    `sha256(channel.secret)` matches no currently-configured channel is
    skipped (not cleared, not stuck retrying forever) by the
    flash-fallback lookup (critique design correction #4 / lower-priority
    #3).
  - `CMD_SYNC_NEXT_MESSAGE` handler logic (as a pure function over a fake
    `offline_queue`/store, if practically extractable — otherwise
    documented as hardware-only): live-queue-has-frame path clears the
    associated `record_id`; empty-queue-with-pending-record path builds
    and "sends" the flash record then clears it; empty-both path returns
    `RESP_CODE_NO_MORE_MESSAGES`; V3-vs-legacy layout selected by
    call-time `app_target_ver`, not anything stored per-record.
  - Needs `-funsigned-char` already set for `env:native` (see
    `meshcore-native-test-suite` note) — watch for the same signed-char
    class of bug if any new byte comparisons show up.
- **Hardware-only** (native tests can't cover this): actual LittleFS/
  CustomLFS file I/O (`appendMessage`'s real read/seek/write against
  `_getContactsChannelsFS()`, which resolves to `ExtraFS` on this
  variant — see the corrected "Current state" note), and the full
  on-device UI flow (Channels list, hashtag join, message history
  browsing) — verified by flashing + visual confirmation, now that Polish
  font transcoding is confirmed correct. **Required, not optional**: the
  power-cycle-between-write-phases test, using the **same corrected
  expected-result matrix already defined in Part B** (this paragraph
  previously duplicated an older, contradictory version of this test that
  said "absent in every case" including after phase 3 — removed; that
  was simply wrong, since phase 3 completing successfully is the normal
  success path, not a failure to detect):
  - Power loss during/after phase 1, or during/after phase 2 (before
    phase 3's `version` write lands): slot reads back as absent.
  - Phase 3 completes successfully: slot contains the exact new record,
    present and `crc32`-valid — never absent, never a mixed/garbled
    record.
  Also verify the file-level format header (magic/version/record_size/
  **slot_count**) triggers a full reinitialize when deliberately
  corrupted or mismatched, but does **not** reinitialize on a simulated
  transient read failure (open/read error without a successful header
  comparison) — the two failure classes must be handled differently.
- Regression check: run the full existing `pio test -e native -f
  test_ui_handheld` suite before and after (count it fresh at
  implementation time rather than trusting a number recorded in this
  document — the count has already changed across sessions and will
  again; treat "21 tests as of the prior session" as a historical
  snapshot, not a live invariant to check against), to confirm nothing in
  `Widgets.h`/`Nav.h` broke.

## Storage sizing (not finalized — explicit pre-step required, and the
math changed materially this round)

Record size grew from v1's 208 bytes to an exact 253 bytes once
`record_id` (now `uint64_t`, +4 bytes over the earlier `u32` estimate),
`crc32` (+4 bytes, torn-write defense — upgraded from an earlier 1-byte
XOR draft, too weak a discriminator), `version`/`flags`/`extra`/
`text_len` were added for correctness.

**Corrected budget — `MAX_BLOBRECS` is 100, not 20, when `EXTRAFS` is
defined** (`DataStore.cpp:4-8`, `#if defined(EXTRAFS) || defined(QSPIFLASH)
... #define MAX_BLOBRECS 100`) — this variant does define `EXTRAFS` (see
"Current state"), so the earlier "~4.3 KiB for `adv_blobs`" estimate,
based on the wrong `MAX_BLOBRECS=20` fallback, was off by roughly a
factor of five. Recalculated at each store's compiled maximum:

| Store | Calculation | Bytes |
|---|---|---|
| Contacts | `350 × 152` (`MAX_CONTACTS`) | 53,200 |
| Channels | `40 × 68` (`MAX_GROUP_CHANNELS`) | 2,720 |
| Advert blobs | `100 × 180` (`MAX_BLOBRECS`, `BlobRec` ≈ 178 bytes raw, ~180 aligned — `data[MAX_ADVERT_PKT_LEN]` where `MAX_ADVERT_PKT_LEN = 2+32+PUB_KEY_SIZE(32)+4+SIGNATURE_SIZE(64)+MAX_ADVERT_DATA_SIZE(32) = 166`) | 18,000 |
| Proposed history (100 slots) | `100 × 253 + 9` (header) | 25,309 |
| **Total** | | **≈99,229 (≈96.9 KiB)** |

`ExtraFS` is a fixed `0x19000 = 102,400` bytes (100 KiB) total. **≈96.9
KiB before any LittleFS block-rounding/metadata overhead, in a 100 KiB
partition (only ~3.2 KiB raw margin), means a 100-slot history file is
not a conservative starting point — it's essentially incompatible with
the other three stores ever
reaching their compiled maxima simultaneously.** This is a real capacity
constraint discovered by arithmetic, not something a single hardware
free-space check with today's (likely much lower) contact count would
have caught before it became a field problem after the device
accumulates more contacts/adverts over time.

**Sizing methodology, corrected**: a preallocated-once file cannot safely
be sized from *today's* free space, because **contacts specifically**
grow *after* history is already preallocated — sizing against current
usage risks leaving no room for future contact saves, which would then
fail silently or noisily depending on how `saveContacts()` handles a full
filesystem (not analyzed here, but worth checking). (Correction, critique
lower-priority #3: `adv_blobs` itself does **not** grow the way contacts
do — `checkAdvBlobFile()` preallocates all `MAX_BLOBRECS` records
up front, unconditionally, the first time the file doesn't exist, so its
~18 KiB cost is already fully committed from day one, not something that
creeps up over the device's life the way contact count does. The
headroom policy below should treat `adv_blobs`'s cost as a fixed,
already-allocated constant and reserve *growth* headroom specifically
against contacts and general filesystem working space, not against
`adv_blobs`.) Instead: **define a fixed headroom policy** — reserve space
against a realistic *expected* future contact count (not necessarily the
full 350 compiled ceiling, which may never be reached in practice, but a
deliberately
chosen planning figure), plus LittleFS metadata overhead, plus at least
one erase-block's worth of safety margin, **plus peak transactional
workspace, not just the steady-state total** (a real gap: the headroom
figured so far only accounts for what's on disk once everything is
settled — it must also cover the largest *momentary* footprint during a
write, since that's when `ExtraFS` is most likely to actually run out).
Four transient cases specifically: the channel-save temp-file protocol
above (old `/channels2` + new `/channels2.tmp` coexisting briefly, ~2,720
extra bytes at the 40-channel maximum), **ordinary contacts-rewrite
temp-file protocol** (critique high-priority #2, round twenty-one —
`saveContacts()` gets the identical hardening `saveChannels()` already
has, per Part A's new item 7; old `/contacts3` + new `/contacts3.tmp`
coexisting briefly is the single largest transient peak this design
produces, up to ≈106.4 KiB combined at `MAX_CONTACTS` — larger than any
migration/salvage peak below, and the reason this design states an
explicit reject/defer product behavior rather than a destructive
fallback when it doesn't fit), any future message-history file
reinitialization (the byte-exact fresh-file creation sequence writes a
full new zero-filled file — if that ever needs to coexist with anything
else mid-write, size for that peak too, not just the final settled file
size), and **migration/reconciliation/salvage** (critique high-priority
#4, this round — the previous round's fix here relied on staging
full-size scratch files on primary FS (`_fs`), which is a separate,
independently-sized 28 KiB partition (`7 × FLASH_NRF52_PAGE_SIZE`,
confirmed `InternalFileSystem.cpp:34`, `flash_nrf5x.h:30`) already
holding `/_main.id`/`/new_prefs` — nowhere near large enough for a
contacts-scale scratch file, and the previous round never actually
measured it before assuming otherwise). The design has since changed
per-store, specifically to fit both filesystems' *real* measured sizes,
not an assumed one:
- **`adv_blobs` reconciliation and reinit**: no `_fs`-side file at all —
  the merge/replacement is held in a fixed-size in-RAM table (≈18 KiB,
  bounded to exactly `MAX_BLOBRECS` records) instead. Peak `ExtraFS`
  usage is the existing destination plus the new `ExtraFS`-side temp,
  ≈36 KiB at `MAX_BLOBRECS`, comfortably within the 100 KiB partition.
  Peak `_fs` usage is unchanged from today (just the source file, ≈18 KiB,
  never duplicated). Peak **RAM** usage is the new cost this design adds
  here: the fixed ≈18 KiB in-RAM table, a concrete static/stack
  allocation to measure and approve against this device's actual RAM
  budget alongside the contacts table/offline-queue/record-ID-array
  allocations already accounted for elsewhere in this plan (design
  correction #2 — this replaces the previous round's unbounded "up to 200
  records, ≈36 KiB" concern with a fixed, known number).
- **Contacts/channels salvage**: gated by a runtime capacity check
  against `_fs`'s *actual measured* free space (not an assumed budget)
  before attempting anything — `_fs` has room for at most one store's
  worth of scratch at a time in the realistic case (a small-to-moderate
  invalid file), and explicitly does **not** have room for a
  near-`MAX_CONTACTS` (≈53.2 KiB) scratch on its own 28 KiB partition,
  full stop, regardless of anything else. When the check fails, salvage
  is declined (verified-empty reinit instead — no scratch file, no
  capacity question). When it passes, peak `_fs` usage is the salvaged
  output's size (≤ the invalid file's own size, checked before starting)
  plus a small manifest file (magic/version/phase/byte-count/CRC32 —
  well under 100 bytes); peak `ExtraFS` usage is one file at a time
  (invalid-original-alone, then replacement-alone, never both), the
  manifest being exactly what makes that safe across a reboot.
- **Ordinary `saveContacts()` rewrite** (critique high-priority #2, round
  twenty-one): both `/contacts3` and `/contacts3.tmp` are on `ExtraFS`
  simultaneously during every rewrite, up to ≈106.4 KiB combined at
  `MAX_CONTACTS` — this alone exceeds the 100 KiB partition, independent
  of every other store, which is exactly why this design states an
  explicit `checkCapacity()`-gated reject/defer behavior for this write
  path rather than a "should fit in practice" assumption. This is the
  single largest transient peak this design produces and the one most
  likely to actually bind at realistic contact counts well below the
  compiled maximum.

The hardware measurement in the implementation order's headroom-decision
step must independently measure **both** filesystems' free space (`_fs`
and `ExtraFS`), not just `ExtraFS` — `_fs`'s free space is what the
contacts/channels salvage capacity gate above actually checks at runtime,
so its real, measured size (not the nominal 28 KiB minus nothing) needs
to be known during bring-up, the same way `ExtraFS`'s real usable size is
already being measured here — and must include an ordinary
`saveContacts()` rewrite at a realistic-to-maximum contact count among
the peaks it tests, not only the migration/salvage/channel-save peaks
already listed.

**Define the `ENOSPC`-during-migration/reconciliation/salvage path
explicitly**: a write failure can still occur on either filesystem. If it
does: leave whichever of the existing `ExtraFS` destination, the primary
source, the in-RAM table (for `adv_blobs` — simply abandoned, nothing to
clean up on disk), or the verified `_fs`-side scratch/manifest (for
contacts/channels salvage) are still present at that point exactly as
they are (each store's resolution above already guarantees nothing
further is deleted until the next verified step succeeds); per design
correction #4, remove only the partial, unverified temp file the current
attempt was writing when it failed, immediately, in the same attempt —
and leave that store unresolved for this boot (not counted toward the
`/migration_complete` marker; message history stays gated `UNAVAILABLE`
on this store's account if it has no usable destination yet). Retry on a
later boot rather than treating a partial temp file as canonical.

The hardware check becomes "does this policy's chosen slot count actually
fit with room to spare, including these transient peaks," not just "how
much is free right now, steady-state." **Concretely, this likely means a
message-history slot count materially smaller than 100** — a 20-30 slot
history (~5-7.6 KiB) is far more clearly compatible with the other
stores' realistic growth than 100 was; the exact number is a product
decision (how much standalone history depth matters vs. how much
headroom to reserve) that should be made explicitly, not left as "100,
subject to a check" the way this section previously stated it.

**The free-space check must still measure actual allocated file
footprint, not just arithmetic serialized-payload bytes** — LittleFS/
CustomLFS allocates in fixed blocks with its own per-file metadata
overhead, on top of the raw record bytes (the same reason `adv_blobs`'s
real footprint already exceeds `MAX_BLOBRECS × sizeof(BlobRec)`). Read
the actual file size (or `getStorageUsedKb()` before/after creating it)
on hardware, not just the table above, before finalizing the slot count
— the table establishes the ceiling-case *shape* of the problem, real
measurement still sets the final number.

## Revised implementation order

(Adopting the critique's suggested sequencing — channel UI is genuinely
lower-risk and doesn't depend on any of the storage design, so it goes
first and de-risks/validates the screen patterns before the harder part.)

1. Add the `ENABLE_MESSAGE_HISTORY` build flag to
   `wio-tracker-l1-promicro/platformio.ini` (both `_ble`/`_usb` envs) —
   the two **firmware** environments (the one other place it's defined,
   `env:native_history`, is set up in step 3 below when that environment
   itself is created; not a contradiction of "only," just introduced
   later in this sequence) — this gates every subsequent step's changes
   to `MyMesh.*`/`DataStore.*`, so it needs to exist before any of that
   code is written, not retrofitted afterward. Confirm at least one other
   companion-radio variant still builds with the flag undefined once the
   first `#ifdef`-guarded code exists (doesn't need to wait for the full
   feature — a stub is enough to prove the gating mechanism itself
   works). **Also add the narrower `ENABLE_ADVERT_RECONCILIATION` flag
   here**, same two firmware envs plus `env:native_history` (critique
   high-priority #3, this round — "Feature gating"'s third category):
   this one gates only the static-table-dependent `adv_blobs`
   reconciliation piece of step 5 below, not the rest of the shared
   hardening, and needs to exist before step 5 is written for the same
   reason `ENABLE_MESSAGE_HISTORY` needs to exist before step 4.
2. `TextFieldWidget` charset-mode parameter (`ASCII_ONLY` vs. the existing
   default `FULL`) — small, isolated, and everything else in Part A
   depends on it existing before `AddHashtagChannelScreen` can be built
   correctly.
3. **Define the filesystem adapter and set up `env:native_history`
   before writing any migration/`saveChannels()` hardening** (a real
   ordering gap: the previous round's plan didn't introduce the native
   test environment until step 7, but steps 4-5 below need to write
   fault-injection tests as they go, not retrofit them afterward). Define
   the small open/read/write/seek/close/exists/remove/`rename` adapter
   interface (Part E), with a real implementation (target hardware) and a
   fault-injectable fake (host tests). Stand up `env:native_history`
   itself here too (this is earlier than where the rest of Part B's
   native tests need it, but the adapter and environment are needed by
   steps 4-5 regardless). **Pin the local CRC32 implementation and its
   `"123456789" → 0xCBF43926` fixture here too, not at step 8** (design
   correction #1, this round — step 5's contacts/channels salvage
   manifest needs a CRC32 digest, and step 5 runs before step 8; CRC32
   was previously introduced alongside the message-history frame builders
   at step 8, a step *inside* `ENABLE_MESSAGE_HISTORY`-gated work, but
   migration hardening is shared/portable-scope and must build in
   feature-disabled nRF52/STM32 configurations too — so the CRC32 utility
   itself must **not** be gated behind `ENABLE_MESSAGE_HISTORY` either,
   unlike the message-history-specific code that also happens to use it).
   Step 8 below then just reuses this already-pinned implementation
   rather than introducing it a second time.
4. **Harden `DataStore::saveChannels()`/`MyMesh::saveChannels()`** (shared,
   portable-scope bug fix, not gated behind `ENABLE_MESSAGE_HISTORY` —
   see Part A's revised description), written against the adapter from
   step 3: change to `bool`, implement the temp-file-write-**content**-
   verify-then-`rename()` sequence on the `NRF52_PLATFORM`/`STM32_PLATFORM`
   branch, update the existing `CMD_SET_CHANNEL` handler **and the CLI
   `rebuild` handler** (`MyMesh.cpp:2035-2045`, found by auditing every
   `saveChannels()` call site) to check the new return value — the former
   also rolls back its in-RAM mutation on failure (same shared helper
   `AddHashtagChannelScreen` uses), the latter just reports the error
   since `formatFileSystem()` already cleared any RAM state to roll back
   to. Remove the pre-existing unconditional post-migration cleanup
   block's role in this (see step 5 — that block is migration's concern,
   not this one's). Build-check on at least one ESP32/RP2040 target to
   confirm the unhardened branches there still compile unchanged, **and**
   at least one other nRF52/STM32 `ExtraFS`/QSPI variant to confirm the
   hardened branch itself compiles and runs against that variant's own
   configuration constants (design correction #3 — a compile check on the
   *unhardened* platforms alone doesn't cover the code that actually
   changed). Tests (`env:native_history`, via the adapter):
   open/short-write/verify/rename failure and the
   power-loss-during-rename "exactly one complete version" invariant,
   each asserting the original file survives (or, for the rename case,
   that exactly one valid version does) and no caller reports success;
   stale `.tmp` boot-time cleanup. **Apply the identical hardening to
   `DataStore::saveContacts()` in this same step, returning the tri-state
   `SAVED`/`IO_ERROR`/`NO_SPACE` result (design correction #1, round
   twenty-two) and fixing `MyMesh::loop()`'s retry scheduling to always
   re-arm a fresh future deadline** (critique high-priority #2, round
   twenty-two — the naive "just leave `dirty_contacts_expiry` set"
   retry from round twenty-one is itself a hot-loop bug, since
   `millisHasNowPassed()` stays true forever once passed unless
   reassigned; also correct the false claim that message-history eviction
   frees `ExtraFS` space — ring eviction reuses slots in place and frees
   none) and **to the `/_main.id`/`/new_prefs` branches inside
   `migrateToSecondaryFS()`, with the destination-wins-when-both-valid
   policy and the identity/prefs validators (`LocalIdentity::
   isSelfConsistent()`, a new small addition to `Identity.h`/`.cpp`, plus
   the `/new_prefs` compatibility-table decoder — not a single
   exact-length check, corrected wording, design correction #3, round
   twenty-four, since the earlier phrase survived here even after the
   active body moved to a table) specified across rounds twenty-one
   through twenty-three** (same
   source-to-temp-verify-atomic-rename-then-checked-source-removal
   pattern, opposite copy direction, no capacity complexity since both
   files are small, but a real source-validation and source-vs-
   -destination-policy gap closed those rounds) — all three use the same
   adapter and temp-verify-rename discipline already being built for this
   step, so
   land them alongside it rather than as separate follow-up work. **Round
   twenty-five additions to this same step**: correct the `/new_prefs`
   current length to 140 bytes (not 137 — a stale inline-comment bug in
   `DataStore.cpp` itself, traced and corrected this round) and complete
   the remaining legacy-length table entries via the committed
   git-archaeology procedure before this step's code lands; give
   `savePrefs()`'s callers the snapshot-persist-then-side-effect ordering
   (or one shared preference-transaction helper), not "report or roll
   back" as alternatives; add `MyMesh::begin()`'s `MyMeshBeginResult`
   /`IDENTITY_RECOVERY_REQUIRED` boot-state machine (including the
   `ABSENT`-generation-save-failure case), the per-build-environment
   -conditional recovery command allow-list (`_ble` env: BLE companion
   protocol plus a new, narrow recovery-only CLI command set, not the
   unrestricted `checkCLIRescueCmd()`; `_usb` env: companion protocol
   only, no CLI rescue during recovery, since both would share one
   physical stream), and the central command-dispatch gate. **Round
   twenty-six corrections to the same additions**: the `/new_prefs`
   compatibility table's 92/93-byte entries need per-layout field maps,
   not a shared prefix order — `git show` on the actual insertion commit
   confirmed `autoadd_max_hops` was inserted *before* the pre-existing
   `rx_boosted_gain` field, not appended after it, so a 92-byte file's
   last byte is `rx_boosted_gain`, not `autoadd_max_hops`; complete the
   remaining older boundaries with the same per-commit `git show`
   verification, not an append-only assumption. Give the recovery-only
   CLI `import` command its own ≥137-byte buffer (a named
   `RECOVERY_CLI_BUFFER_SIZE` constant, not the existing 80-byte
   `cli_command`, which cannot hold it), with exact-length/hex validation,
   atomic overflow rejection, and post-use wiping; route both
   `CMD_IMPORT_PRIVATE_KEY` and CLI `import` through one shared
   validate-and-persist helper only — **not** a shared
   "persist-then-flush-confirmed-then-reboot" response ordering (critique
   high-priority #3, round thirty-one: that phrasing survived here
   unrevised even after round twenty-nine/thirty split the two
   acknowledgment paths apart in the active body, and raw `Serial.flush()`
   is explicitly not confirmation — response transport cannot be part of
   a helper shared between two frontends with different completion
   strengths). After the shared helper persists successfully, the two
   paths diverge for acknowledgment: **binary BLE** enqueues its success
   response via `writeFrameChecked()`, polls `pollSendCompletion()` on
   later `loop()` ticks, and reboots on `SENT_FULL` or, failing that,
   after `IDENTITY_RECOVERY_ACK_TIMEOUT_MS = 5000` as an explicit,
   logged, unconfirmed fallback; **raw-Serial CLI** writes the
   acknowledgment text with the same checked-write discipline, calls
   `Serial.flush()` (best-effort only — proves nothing about host
   receipt on this platform's TinyUSB CDC stack), waits the fixed
   `CLI_RECOVERY_ACK_SETTLE_MS = 200` settling delay, then reboots
   unconditionally, never claiming confirmed delivery. **Also land, in
   this same step, the v3.29 preference-boot-state work that the active
   body and changelog already specify but this numbered step never
   previously called out explicitly** (critique high-priority #3, round
   thirty-one): the `PrefsLoadResult{ABSENT,VALID,INVALID,AMBIGUOUS,
   IO_ERROR}` enum shared by `loadPrefsInt()`/`loadPrefs()` and the
   migration-time validator; `MyMesh::begin()` branching on it and
   setting `_prefs_load_degraded`; the `PrefsSaveResult`-typed
   `MyMesh::savePrefs()` wrapper and its degraded-save lock (see the new
   step below); and the operator-confirmed preference-reset recovery
   operation and its `CMD_DEVICE_QUERY` degraded-flag exposure (also
   below) — these are boot/save-path changes to the same files this step
   already touches and must not be deferred to a later, unnumbered pass.
   **Round thirty-two corrections to this same step's reset work**: the
   reset must go through a new `MyMesh::resetPrefsToDefaultsConfirmed()`
   that bypasses `MyMesh::savePrefs()` entirely (calling `DataStore::
   savePrefs()` directly), since the public wrapper's own degraded-state
   gate would otherwise make the reset's own write path a guaranteed
   no-op; add `writeOKFrameChecked()` and use it (not the token-`0`,
   unpollable `writeOKFrame()`) for the companion-command response that
   gates the reset's reboot, with the physical on-device trigger
   rebooting directly after confirmed persistence instead of entering
   that response state machine at all; extend `PrefsSaveResult` handling
   to all eight shared `savePrefs()` call sites across
   `ui-orig`/`ui-tiny`/`ui-new`/`ui-handheld` (this preference hardening
   is shared, portable scope, not gated by `ENABLE_MESSAGE_HISTORY`, so
   all four UI variants are in scope for the rollback fix specifically —
   corrected, round thirty-five: `CMD_RESET_PREFS` and the query byte are
   **also** shared, portable scope, since they live in the same
   `MyMesh.cpp` dispatch every variant compiles; only
   `ResetPreferencesScreen` itself is genuinely `ui-handheld`-only); add
   `MyMesh::arePrefsDegraded()` and the
   `ResetPreferencesScreen` class (`ui-handheld` only, new `root_items[]`
   entry); and document `CMD_RESET_PREFS` plus the new
   `PACKET_DEVICE_INFO` byte 82 in `docs/companion_protocol.md` as part
   of this same step, not a follow-up. **Round thirty-three corrections
   to the same reset work**: bump `FIRMWARE_VER_CODE` to 14 and label
   byte 82 as v14+, not v13+ (the currently-shipping version already
   ends at byte 81); extract `MyMesh::initializeDefaultPrefs()` from the
   constructor's/`begin()`'s scattered default-assembly and call it from
   both `begin()` and `resetPrefsToDefaultsConfirmed()`, including the
   reset-value handling for `sensors.node_lat`/`node_lon`, which are not
   `NodePrefs` members; add `_prefs_reset_reboot_pending` as a terminal
   state set only on a successful reset write, gated at the same central
   command-dispatch point as `_identity_recovery_mode`, with
   `_prefs_load_degraded` itself left set until the *next* boot's
   `loadPrefs()` naturally resolves `VALID` — reset no longer clears
   either flag or adopts values into live `_prefs` itself; and split the
   post-persistence acknowledgement into `finishConfirmedResetCompanion()`
   (checked-response/poll/reboot) and `finishConfirmedResetPhysical()`
   (`board.reboot()` directly), both called only after
   `resetPrefsToDefaultsConfirmed()` returns success. **Round
   thirty-four corrections to the same reset work**: split
   `initializeDefaultPrefs()` into `initializeBaselineDefaultPrefs()`
   (identity-independent, restored to the constructor so `_prefs` is
   always well-defined even when `begin()` returns
   `IDENTITY_RECOVERY_REQUIRED` before any identity is confirmed) and
   `applyIdentityDependentPrefDefaults()` (the hex-pubkey name fallback
   and default-scope derivation, called from `begin()` only once
   identity load/generation actually succeeds); gate the new
   `CMD_DEVICE_QUERY` byte 82 on `frame_len >= 83 && fw_ver >= 14` in
   client-side pseudocode, never version alone; and remove the
   preference-load-policy section's stale "clears the moment the
   operator confirms reset" sentence so the flag lifecycle is stated
   once, matching the terminal-state design. **Round thirty-five
   corrections to the same reset work**: `CMD_RESET_PREFS`, the byte-82
   query exposure, and their `MyMesh` state machine are shared,
   portable-scope code reachable on every `NRF52_PLATFORM`/
   `STM32_PLATFORM` companion-radio variant (corrected, round
   thirty-six — not literally "every companion-radio variant," which
   would wrongly include ESP32/RP2040; see the platform capability
   guard added below), not `ui-handheld`-scoped — only
   `ResetPreferencesScreen` and its `root_items[]` entry are UI-specific;
   drop `lat`/`lon` parameters
   from `initializeBaselineDefaultPrefs()` entirely (it must never touch
   the separately-defined-in-another-translation-unit `sensors` global
   from constructor-time code) and instead zero `sensors.node_lat`/
   `node_lon` at the start of `MyMesh::begin()`, once all global
   construction has completed; and make `docs/companion_protocol.md`'s
   byte-82 pseudocode implement the full `frame_len >= 83 && fw_ver >=
   14` conjunction already stated as the active contract, not a
   length-only shortcut. **Round thirty-six corrections to the same
   reset work**: wrap the entire preference-hardening/recovery contract
   (`DataStore::savePrefs()`/`loadPrefs()` signatures, `MyMesh::
   savePrefs()`/`arePrefsDegraded()`/`resetPrefsToDefaultsConfirmed()`
   and its finish functions, both flags, `CMD_RESET_PREFS`'s dispatch
   registration, and the byte-82 append) in the same
   `#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)` guard
   `DataStore.cpp` already uses throughout, and move `FIRMWARE_VER_CODE`
   itself (`14` vs. `13`) behind that identical guard so a client's
   `fw_ver >= 14` check remains an unconditional promise that byte 82 is
   present; and while `_identity_recovery_mode` is set, omit byte 82
   from `CMD_DEVICE_QUERY`'s response entirely rather than reporting
   `_prefs_load_degraded`'s unchanged `false` initial value as a
   confirmed-healthy status for preferences that were never opened.
5. **Harden `migrateToSecondaryFS()`/`checkAdvBlobFile()` per the
   per-store design** (Part B's migration redesign — resolve each of
   contacts/channels/adv_blobs independently: trust a structurally-valid
   existing destination outright, never comparing it against a possibly-
   stale source), written against the same adapter from step 3, and
   **respecting the real, measured capacity of both filesystems**
   (critique high-priority #1, this round — `_fs` (`InternalFS`) is only
   ≈28 KiB total, confirmed `InternalFileSystem.cpp:34`, not the
   "independent budget" a previous round assumed without checking) and
   **the one-open-file-per-filesystem-instance constraint**
   (`Adafruit_LittleFS.h:48`, critique high-priority #2, this round —
   no design here may read and write two files on the same filesystem
   instance simultaneously): remove the trailing unconditional cleanup
   block's role in deleting primary sources (source removal happens in
   exactly one place, after final verification, per store); fix the
   `adv_blobs` copy to copy+zero-pad to exactly `MAX_BLOBRECS *
   sizeof(BlobRec)` with per-store-correct verification (content-match
   for the copied prefix, all-zero check for the padded tail); **add a
   single shared `BlobRec` validator** (key non-zero, `len` within
   `putBlobByKey()`'s own write-time range) used by reconciliation, both
   `getBlobByKey()` implementations, and tests (design correction #1);
   **add `adv_blobs`'s destination-plus-source reconciliation as a
   bounded, in-RAM, single-boot streaming merge** (critique high-priority
   #1 and #2 from the previous round, plus this round's #1/#2 fix to how
   it's built: load the existing destination into a fixed
   `MAX_BLOBRECS`-record in-RAM table, stream the source against it with
   validate-then-merge-by-key/newest-timestamp-wins/destination-wins-tie
   -break/bounded-top-`MAX_BLOBRECS`-eviction, then write straight to an
   `ExtraFS`-side temp — no `_fs`-side file, no RAM budget above the
   fixed ≈18 KiB table, no cross-boot-resumable state to lose track of;
   source is retained on disk until the final `ExtraFS` `rename()`
   succeeds, resolving design correction #3's contradiction rather than
   working around it); **add the invalid-destination-with-no-source
   branch per store**: `adv_blobs` builds its fixed all-zero replacement
   directly on `ExtraFS`, verifies it, *then* renames the invalid original
   aside as a same-boot-only safety net (never persisted — deleted in the
   same attempt once the replacement installs, critique high-priority
   #4); contacts/channels first check `_fs`'s **actual measured** free
   space against the invalid file's size and decline salvage (falling
   back to the same verified-empty-plus-transient-safety-net-rename
   pattern) if it doesn't fit, or, if it fits, stream-salvage
   structurally-and-semantically-valid records onto `_fs` and commit a
   small **CRC32'd transaction manifest** (store type, phase, expected
   byte count, digest) before deleting the invalid `ExtraFS` original —
   critique high-priority #3, this round: this is the one remaining case
   where a cross-boot-resumable intermediate state is genuinely
   unavoidable (capacity requires deleting the original before the
   replacement can be installed), so it's the one case that gets a
   digest-backed manifest rather than relying on file existence/structure
   alone to prove a scratch was actually verified; **add semantic
   validation for salvaged contacts/channels records**, not structural
   size alone (design correction #2, two rounds back, and design
   correction #1, this round, which fully specifies the channel side
   rather than deferring it — contact `out_path_len == OUT_PATH_UNKNOWN
   || <= MAX_PATH_SIZE`, `name[32]` contains a `NUL`; channel `name[32]`
   contains a `NUL`, empty name is a valid empty-slot marker not a
   rejection, `hash`/`secret` have no semantic constraint beyond their
   fixed sizes already covered by structural validation); **add the
   `MAX_CONTACTS`/`MAX_GROUP_CHANNELS` count bounds to structural
   validation**; **give migration/salvage temp and manifest files their
   own names** (`/adv_blobs.mig.tmp`/`/contacts3.mig.tmp`/
   `/channels2.mig.tmp` on `ExtraFS`, `.salvage.tmp`/`.manifest` on `_fs`
   for contacts/channels only, transient `.corrupt` on `ExtraFS` for both
   no-salvage reinit paths), distinct from `saveChannels()`'s
   `/channels2.tmp`, with matching immediate-on-failure **and**
   boot-time cleanup including stray `.corrupt`/`.manifest` files (design
   corrections #2 and #4, previous round); **split
   `/migration_complete` into an always-run cheap precondition check**
   (no primary legacy file exists for any store, every destination still
   validates structurally) **plus the expensive migrate/reconcile/salvage
   work, only the latter skippable** (critique high-priority #1, previous
   round), **explicitly distinguishing a transient I/O error in that
   precondition check from a confirmed result** (design correction #4,
   this round — a failed check leaves everything untouched and retries
   via the existing backoff, never triggers salvage/reinit on an
   unconfirmed guess), writing the marker itself through
   temp-verify-rename with a magic/version payload; **fix
   `getBlobByKey()`'s two genuinely different platform-specific bugs
   separately, rejecting oversized reads rather than truncating them**
   (design correction #1, this round — a silently truncated packet is
   indistinguishable from a genuinely short one to the caller): the
   `NRF52_PLATFORM`/`STM32_PLATFORM` `BlobRec` implementation
   (`DataStore.cpp:523-535`) needs the shared validator plus a
   reject-if-`len > dest_buf_size` check before its `memcpy()`; the
   `#else` file-per-blob implementation (`DataStore.cpp:588-601`) needs
   its file size checked *before* reading and rejected (not read-and-
   truncated) if it exceeds a caller-supplied `dest_buf_size`, since
   `exportContact()`'s real caller (`MyMesh.cpp:1341`) already supplies
   only 176 bytes, not the hardcoded 255. **Add the same capacity
   precondition to branch 2 (source-plus-invalid-destination migration)
   that salvage already has** (critique high-priority #1, this round — a
   real gap: only the no-source salvage branch got a capacity check in
   the previous round, but an invalid destination coexisting with its own
   full-size `.mig.tmp` replacement can exceed `ExtraFS` on its own at
   `MAX_CONTACTS`, same as salvage; unlike salvage, when it doesn't fit
   the fix is simply to delete the already-untrustworthy invalid
   destination first, since the primary source is the real fallback here
   and there's nothing worth preserving in the invalid file). **Fix the
   `adv_blobs`/no-source-reinit and salvage-decline paths' rename-aside
   sequence to survive power loss in either of its two windows**
   (critique high-priority #2, this round — canonical/`.mig.tmp`/
   `.corrupt` boot-time recovery table, checked before generic temp
   cleanup, shared by both paths). **Decide the in-RAM reconciliation
   table's allocation class now** (critique high-priority #4, this round
   — static, not stack, with the relevant task's stack size identified
   and recorded, not deferred to a later measurement that can't prevent
   an overflow happening before it runs). **Reorder `adv_blobs`
   reconciliation's final two steps so the atomic `rename()` commits
   before the source is removed**, not after (critique high-priority #3,
   this round — the two contradictory statements resolved in the source's
   favor, since nothing forced the unsafe order to begin with). **Fix the
   contacts/channels salvage capacity check to include manifest and
   temp-write overhead**, not just the raw invalid-file-size comparison,
   and **check canonical destination validity before consulting the
   manifest on boot**, not after (design corrections #2 and #3, previous
   round). **Fix contacts/channels branch 1 to remove a redundant primary
   source in the same boot its destination is confirmed valid**, not
   "opportunistically" (critique high-priority #1, this round — the
   marker precondition invalidates on any reappeared primary legacy file
   every boot, so a source left indefinitely next to an already-trusted
   destination — a real, reachable post-downgrade or post-power-loss
   state — previously meant per-store resolution re-ran forever without
   ever converging; this fix, plus **making every source-removal step in
   this design (this one, `adv_blobs` reconciliation's, and branch 2's)
   check and surface `remove()`'s own failure** rather than assuming it
   always succeeds (design correction #3, this round), closes the gap).
   **Fully specify the channel-record semantic validator** rather than
   deferring it (design correction #1, this round — `ChannelDetails`'s
   only real field is `name[32]`'s `NUL`-termination; `hash`/`secret` have
   no semantic constraint, and an empty name is a valid empty-slot marker,
   not a rejection). **Add an explicit reentrancy invariant for the static
   reconciliation table** — owned by `DataStore::begin()`'s single
   -threaded boot path, cleared before each use, never entered
   concurrently with ordinary blob reads/writes (design correction #2,
   this round). **Gate the static ≈18 KiB reconciliation table's shared
   -scope rollout on a per-variant RAM-budget check**, not an automatic
   inheritance of "shared, portable-scope" — extend the representative
   cross-platform build check to also collect each tested variant's RAM
   map (critique high-priority #2, previous round — since superseded by
   this round's allow-list flag, below). **Correct branch 2's
   capacity formula** (it was comparing `destination_size + temp_size`
   against free space, double-counting the destination, which is already
   excluded from "free") **by introducing one shared `checkCapacity()`
   helper reused by every capacity gate in this design** — `saveChannels()`,
   branch 2, `adv_blobs` reconciliation, and salvage (critique
   high-priority #3, this round). **Require source validation before
   branch 2 deletes an invalid destination in favor of the source**,
   failing closed with both files retained if the source also doesn't
   validate, rather than assuming any present source is automatically
   trustworthy (critique high-priority #4, previous round). **State the
   shared-hardening exception to this plan's top-level feature-gating
   promise explicitly** (design correction #4, previous round — "Feature
   gating" section). **Extend branch 1's destination check into a full
   structural-plus-semantic validator, wired into the marker precondition
   too, not just salvage and branch 2** (critique high-priority #1, this
   round — the most serious fix this round: a size-and-count-valid
   contacts/channels file with a corrupted `out_path_len` or a
   non-`NUL`-terminated `name` previously passed the trusted fast path
   unchecked, and `out_path_len` then reaches `sendDirect()`
   (`BaseChatMesh.cpp:41-54`) as an unbounded length against a fixed
   64-byte buffer — a real out-of-bounds read this design was otherwise
   leaving undefended). **Replace the capacity helper with a tri-state,
   fail-closed, block-based `checkCapacity()` computed from each
   filesystem's own `lfs_config` directly**, not the existing
   `getStorageUsedKb()`/`getStorageTotalKb()` API, which reports a failed
   `lfs_traverse()` as zero-used/maximally-free (confirmed
   `DataStore.cpp:92-119`) and is hardcoded to `ExtraFS` only — every
   `IO_ERROR` result must fail closed, never fall through to a destructive
   fallback (critique high-priority #2, this round). **Narrow the static
   ≈18 KiB `adv_blobs` reconciliation table to its own
   `ENABLE_ADVERT_RECONCILIATION` allow-list flag**, starting with only
   this variant — every other `NRF52_PLATFORM`/`STM32_PLATFORM`
   `ExtraFS`/QSPI variant keeps `adv_blobs`'s current, unfixed behavior
   until individually reviewed and added, an explicit accepted scope
   reduction rather than an unenforceable "gate" (critique high-priority
   #3, this round — "Feature gating" section). **Return an explicit
   `StoreResolution{destination_usable, cleanup_pending, error}` from
   every store's resolution**, not the informal "valid/done/available"
   vocabulary used so far, with message-history readiness requiring
   `destination_usable` and marker creation additionally requiring
   `!cleanup_pending` — and require the full validator to re-run before
   any retried cleanup, not skip revalidation as an optimization (design
   correction #1, this round). Add the message-history precondition check
   (skip `ensureMessageStoreReady()`, stay `UNAVAILABLE`, unless all three
   stores independently resolve). Two-boot, per-store, mixed-per-store,
   `adv_blobs`-reconciliation (including disjoint-100-plus-100,
   duplicate-within-one-file, equal-timestamp, zero-timestamp, and
   invalid-record fixtures, all against the bounded in-RAM table, with a
   RAM-high-water-mark assertion), invalid-destination-no-source
   (including the full canonical-file end-to-end transition — branch 1
   rejects on semantic grounds, branch 3 runs, the replacement validates,
   a second boot accepts it via the fast path — for contacts and channels
   both, an `_fs`-capacity-check-declines-salvage case accounting for
   manifest/temp overhead, a manifest-digest-mismatch-on-reboot case, and
   a canonical-already-valid-manifest-still-present case),
   maximum-size source-plus-invalid-destination migration (contacts and
   channels, covering: fits under the corrected formula and proceeds
   without deletion; doesn't fit, source validates, deletes-then-migrates;
   doesn't fit, source also invalid, fails closed with both retained; a
   block-rounding boundary case; and an `IO_ERROR`-during-capacity-check
   case), `.corrupt`/`.mig.tmp` rename-window power-loss fixtures injected
   both before and after each rename, a two-boot and three-boot
   valid-destination-plus-leftover-source convergence fixture asserting
   the marker reaches a stable state and stops re-running resolution, a
   source-removal-failure fixture asserting `cleanup_pending` while
   `destination_usable` stays true and a subsequent boot revalidates
   before retrying, marker-present-then-downgrade,
   marker-precondition-transient-I/O-error, oversized-blob-rejected-not
   -truncated, `lfs_traverse()`-failure-during-capacity-check fixtures on
   every destructive fallback this gates, and migration-`ENOSPC`-on-both
   -filesystems fixture tests per Part B's revised test list.
6. Hashtag channel UI (Part A), using the now-hardened `setChannel()` +
   `saveChannels()` sequence, the `ASCII_ONLY` charset from step 2,
   reject-not-truncate for overlong names, the channels-full/duplicate
   rejection paths, and the visual-row-to-slot-index mapping fix for
   `ChannelListScreen`.
7. Decide a fixed headroom policy against expected future contact
   growth on `ExtraFS` (100 KiB total, shared, and now known to reach
   ~72.2 KiB at the other three stores' compiled maxima alone (not 96.9
   KiB — that figure includes the proposed history file itself, a
   misattribution corrected elsewhere in this document too) —
   `adv_blobs`'s cost is fixed/already fully allocated, only contacts
   realistically grow further — see "Storage sizing"), then **measure
   real free space on both filesystems independently** (`ExtraFS` and
   `_fs` — critique high-priority #1, this round — `_fs` is only ≈28 KiB
   total and was never measured by the previous round before that
   round's design assumed it had room to spare) to confirm the chosen
   slot count actually fits with margin on `ExtraFS`, **including the
   `adv_blobs` reconciliation peak (destination + `ExtraFS`-side temp,
   ≈36 KiB at `MAX_BLOBRECS`, no `_fs` involvement) and confirm the
   contacts/channels salvage capacity gate's threshold against `_fs`'s
   real measured free space**, not just the channel-save and
   history-reinit peaks already accounted for here, and not just the
   steady-state totals. This is a product decision (how much history
   depth vs. how much headroom), not just a hardware reading — likely
   lands materially below the earlier
   100-slot guess (20-30 slots is a
   more defensible starting range).
8. `env:native_history` already exists from step 3 — confirm the
   `[env:native]`/`test_ui_handheld` setup remains untouched (disabled-path
   regression, no `ENABLE_MESSAGE_HISTORY`) as this step's production
   units start landing in the feature-enabled environment instead. Pure
   frame-builder helpers (`buildContactMsgFrame`/`buildChannelMsgFrame`) +
   native tests against current live-frame layouts — written and verified
   **before** anything is wired to the real receive paths, so drift is
   caught by tests, not by hardware behavior. Reuse the CRC32
   implementation already pinned at step 3 (design correction #1, this
   round) for the message-history record format below — no second
   introduction needed here.
9. `DataStore` durable message-history store (Part B), all behind
   `ENABLE_MESSAGE_HISTORY`, as production units extracted per Part E's
   host-test architecture (plain buffers/fake-store interface, no direct
   `Adafruit_LittleFS::File` dependency in the testable core): unified
   32-byte source keys, `uint64_t record_id` (consumed unconditionally on
   every `appendMessage()` call, even a failed one), `crc32` (immutable
   fields only, never `flags`), reject-on-unknown-flag-bits (not
   mask-and-accept), the three-phase torn-write protocol plus the
   byte-exact fresh-file creation sequence, the file-level format header
   (including `slot_count` and total-file-size validation, with
   confirmed-incompatible vs. transient-I/O-failure handled
   differently), the `/migration_complete`-marker precondition check
   (from step 4), the `ensureMessageStoreReady()` mechanical retry gate
   (`UNINITIALIZED`/`READY`/`UNAVAILABLE`, including the runtime
   operation-local-vs-store-invalidating failure distinction, and the
   I/O-error-vs-invalid-record distinction across all three readers),
   **two separate eviction mechanisms** — per-source visible-cap
   enforcement (never satisfiable by evicting CLI) and global
   history-first slot-pressure eviction (cleared CLI, pending CLI,
   cleared visible, pending visible, in that order) — plus semantic
   bounds validation (not just CRC/version) shared by all record readers.
   Native tests (under `env:native_history`) for both eviction mechanisms
   independently (including the per-source boundary cases and the
   history-first-vs-CLI-priority case), the
   record-id-consumption-on-failure regression, and the serialization
   round-trip suite (Part E, including the clear-then-reopen regression
   and the CRC-valid-but-semantically-invalid fixtures).
10. **Flash-latency AND endurance benchmark gate — both with acceptance
   criteria**. With the Part B prototype from step 9 built (on real
   hardware, at the slot count chosen in step 7), measure and record:
   - Worst-case and typical `appendMessage()` duration; whether that
     duration measurably delays the next radio receive/BLE response
     compared to before this feature existed. **Latency decision point,
     before proceeding to step 12**: if the measured latency risks
     delaying radio/BLE handling, revise the architecture now (in-RAM
     slot-index/max-id cache, and/or a bounded deferred-write policy with
     its reboot-loss window explicitly stated) — do not treat this as a
     post-implementation optimization to revisit later; step 12 wires
     this synchronously into the live receive path, so the decision
     belongs before that wiring exists, not after.
   - **Endurance decision point, same gate, same "before step 12"
     timing**: define, before measuring, the expected message rate this
     device should tolerate and the required service life (both
     product-level assumptions, not something the benchmark itself can
     supply — pick concrete, stated numbers, e.g. "N messages/day for M
     years," even if the specific numbers are provisional). Compute
     estimated erase-cycle count per flash sector at the chosen slot
     count and that rate, compare against the flash's rated
     endurance, and treat exceeding it as a failing result requiring the
     same architectural response as a latency failure (batching writes,
     deferred writes with a stated loss window, or a different record/
     slot layout that spreads writes across more of the flash) — not
     something to notice and defer.
11. Record `sizeof(Frame)` for the actual target build; add the parallel
   `offline_queue_record_ids[OFFLINE_QUEUE_SIZE]` array (not a `Frame`
   field, per the RAM-cost fix, also behind `ENABLE_MESSAGE_HISTORY`) and
   confirm its size against this project's RAM budget for the board.
12. Wire `onMessageRecv`/`onChannelMessageRecv` to call `appendMessage()`
   with `PENDING_SYNC` set (respecting the store-state gate — falls back
   to `record_id = 0` while `UNAVAILABLE`), thread `record_id` through
   into the parallel array alongside `offline_queue`. Purely additive to
   existing live behavior otherwise, and a no-op with
   `ENABLE_MESSAGE_HISTORY` undefined.
13. **Add `BaseSerialInterface::writeFrameChecked()` (returning
   `SendResult{WriteOutcome, SendToken}`) and `pollSendCompletion()`**
   (two new virtuals, not a change to the existing `writeFrame()`
   signature — `SendToken` and the `QUEUED` outcome added this round,
   critique high-priority #1, round twenty-eight, after the previous
   round's token-less signature was confirmed unable to express the
   behavior it described), with a **conservative** default
   `writeFrameChecked()` mapping in the base class — only an exact-`len`
   return is `{ACCEPTED, 0}`, everything else (including `0`) defaults to
   `{PARTIAL_FATAL, 0}` — and a default `pollSendCompletion()` that
   always returns `false` (nothing to report; correct as-is for any
   transport whose `writeFrameChecked()` is already synchronous-to
   -completion). Override both per transport:
   - `ArduinoSerialInterface::writeFrameChecked()`: preflight
     `Stream::availableForWrite()` check before writing any byte
     (declining the entire write atomically as `REJECTED_WITH_ZERO_BYTES`
     if insufficient); a post-preflight zero-total-byte write is also
     `REJECTED_WITH_ZERO_BYTES` (no retry); only a positive-but
     -incomplete write enters a **short**, bounded retry, then a direct
     software reset (not a watchdog — none is configured anywhere in this
     firmware, confirmed by repository-wide search) if that short retry
     doesn't complete. `pollSendCompletion()` keeps the base default —
     this override is synchronous-to-completion, always token `0`.
   - `SerialBLEInterface::writeFrameChecked()`: on successful enqueue,
     generates a fresh `SendToken` (a monotonically-increasing counter,
     unique only among currently-outstanding sends), stores it in a new
     `send_queue_tokens[]` parallel array (transport-owned, no
     message-history knowledge), returns `{QUEUED, token}`;
     `REJECTED_WITH_ZERO_BYTES` if `send_queue_len +
     completion_fifo_len >= FRAME_QUEUE_SIZE` at enqueue time — reserving
     completion capacity at admission, not just send-queue capacity
     (critique high-priority #1, round twenty-nine — a check on
     `send_queue_len` alone is not actually overflow-proof, since a
     resolved-but-unpolled completion frees its `send_queue` slot for
     reuse while still occupying FIFO space, letting the combined count
     exceed `FRAME_QUEUE_SIZE`). Overrides `pollSendCompletion()` backed
     by a **bounded completion FIFO sized to `FRAME_QUEUE_SIZE`**
     (genuinely overflow-proof now that admission reserves for it),
     pushing one `{token, outcome}` entry per resolved send — `SENT_FULL`,
     `DROPPED_DISCONNECTED` (one push per queued token on disconnect, not
     a bare length reset), or `DROPPED_PARTIAL` (the previously-silent
     positive-short-write case, now labeled). `DROPPED_PARTIAL` also
     forces the BLE connection to disconnect before any further frame
     write. `MyMesh` owns a small token-to-action table (mapping
     outstanding tokens to what should happen on completion — the
     in-flight sync holder or the identity-recovery acknowledgment; an
     unrecognized/untracked token is a valid, ignored outcome) and drains
     `pollSendCompletion()` in a loop each relevant tick, not a single
     check.
   Add the `_inflight_sync` single-flight holder (Part C's design above,
   using a three-state `FREE`/`PENDING`/`NEEDS_RETRY` model, not a bare
   occupied flag) for RAM-queue *and* flash-scan sync delivery — critique
   high-priority #2, two rounds back, and its round-twenty-nine
   correction: without the holder, a second `CMD_SYNC_NEXT_MESSAGE`
   before completion re-peeks the same still-queued head, and
   `addToOfflineQueue()`'s existing eviction logic can mutate an entry
   whose completion is still pending; and a dropped send must retry
   directly from the holder's own captured frame bytes on any outcome,
   never assuming the source record survived in flash (this design's own
   slot-pressure eviction can remove a still-pending record) or that
   `offline_queue` has room to receive a restored frame back. The holder
   removes the frame from
   `offline_queue` at the moment its `QUEUED` enqueue is confirmed, not
   at the moment completion resolves, and gates further RAM-queue
   delivery to one at a time. Extend `CMD_SYNC_NEXT_MESSAGE` (Part C):
   clear-on-live-pop (checking the tri-state `PendingScanResult`, never
   treating `ERROR` as `NONE`), plus the empty-queue flash-fallback
   branch, requiring `ACCEPTED`/completed-`SENT_FULL` (never `QUEUED`
   alone) before any `clearPendingSync()`/`popOfflineQueue()` call on all
   three paths, and sending no response when the data frame isn't
   accepted/completed, reserving an explicit error response for the
   separate storage-scan `ERROR` case only. Apply the same
   token/completion mechanism to the identity-recovery success response,
   with its pinned timeout/degraded-reboot path.

   Native tests (under `env:native_history`) per Part E's revised list:
   the three exact USB `writeFrameChecked()` cases (insufficient
   preflight, post-preflight zero-total-byte, positive-partial-then
   -timeout-invokes-reset); the BLE post-enqueue completion-loss fixture
   (`QUEUED` followed by a later `DROPPED_PARTIAL`/`DROPPED_DISCONNECTED`
   via the FIFO, asserting no premature clear/pop); a multi-frame BLE
   disconnect fixture asserting every queued token gets its own FIFO
   completion, not just the most recent; a second-`CMD_SYNC_NEXT_MESSAGE`
   -before-completion fixture asserting the single-flight holder prevents
   a duplicate in-flight send; a queue-overflow-while-a-frame-is-in
   -flight fixture asserting the in-flight frame (already moved out of
   `offline_queue`) is unaffected by `addToOfflineQueue()`'s eviction
   logic; a pending-record-eviction-while-in-flight fixture and a
   full-`offline_queue`-at-drop-time fixture, both confirming
   `NEEDS_RETRY` retries directly from `_inflight_sync`'s own captured
   frame bytes without depending on flash or `offline_queue` state
   surviving (critique high-priority #2, round twenty-nine); the FIFO
   -overflow-avoidance fixture (combined send-queue-plus-completion
   -FIFO admission, critique high-priority #1, round twenty-nine); the
   binary-path identity-recovery response completion-and-timeout
   fixtures and the separate, weaker CLI-path settling-delay fixtures
   (critique high-priority #3, round twenty-nine — not the same
   assertions reused across both); the pinned silence (not
   `RESP_CODE_NO_MORE_MESSAGES`) response for an unresolved second sync
   pull (critique high-priority #4, round twenty-nine); and the
   `BaseSerialInterface` default mapping's conservative
   -`PARTIAL_FATAL`-not-`REJECTED_WITH_ZERO_BYTES` behavior against a
   generic fake transport.
14. On-device history UI (Part D) via the `the_mesh` read facade, using
   the page-based `getVisibleMessagePage()`
   accessors (CLI records excluded by the API itself, not filtered after
   rendering — Part D's corrected design) mirroring `ContactListScreen`'s
   existing per-row-fetch pattern in spirit, labeled "Received messages"
   (Part B's scope decision), not "Conversation"/"Chat." Measure
   `sizeof(MsgLogRecord)` in the target build as part of this step's RAM
   check.
15. Full `pio test -e native -f test_ui_handheld` (disabled-path
   regression) **and** `pio test -e native_history` (feature-enabled)
   passes (record each environment's current test count fresh, don't
   compare against a stale number from this document), confirm at least
   one other companion-radio variant still builds with
   `ENABLE_MESSAGE_HISTORY` undefined, then the **required** hardware
   power-cycle-between-write-phases test (Part E), the two-boot/per-store
   migration fixtures (step 5), the channel-persistence failure tests
   (step 4), then flash + hardware verification of the whole flow
   (channel join, standalone accumulation, reboot,
   reconnect-and-observe-backlog, on-device history browsing).

## Changes from v1 (for reference)

1. **Durable history vs. backlog-only, resolved in favor of durable.**
   v1 conflated "message history" with "undelivered BLE backlog" by
   erasing on drain. v2 keeps history permanently (ring-evicted only),
   and tracks pending BLE delivery completely separately (Part C),
   satisfying the stated goal ("persisted message history ... survives
   reboot") literally.
2. **Duplicate-delivery bug fixed.** v1's unconditional
   persist-then-drain would double-deliver anything received while
   connected. v2's RAM-only `needs_drain` list, built once at boot,
   structurally can't contain session-local messages — no flag, no
   connection-state heuristic, no race.
3. **Source key unified to 32 bytes for both contacts and channels.** v1
   used an 8-byte pubkey prefix (contacts) and a mutable slot index
   (channels) — both flagged as collision/instability risks. v2 uses the
   full `pub_key`/`channel.secret`, matching how the codebase already
   establishes identity elsewhere.
4. **`OFFLINE_QUEUE_SIZE` corrected to 256** for this variant (v1 assumed
   the 16-slot default and reasoned about drain pacing accordingly).
5. **Channel persistence corrected** to use the already-existing
   `setChannel()` + `saveChannels()` pair (same as `CMD_SET_CHANNEL`),
   not an invented path — v1 had flagged this as an open question rather
   than checking source.
6. **Record format gained**: `version`, `flags` (reserved), `record_id`,
   `extra`/`extra_len` (signed-message fidelity), `text_len` (explicit,
   not NUL-reliant). Record size 208 → ~245 bytes; slot-count default
   lowered from 200 to a provisional 100 pending a real free-space check
   on hardware (v1 hadn't verified this either, just macro-inferred it).
7. **Frame construction extracted to shared pure helpers**, used by both
   live and drain paths, with native tests as the drift-prevention
   mechanism — v1 left this as inline duplicated logic.
8. **UI storage access goes through a `MyMesh` facade**, not direct
   `DataStore` reference from `UITask` — v1 didn't specify this boundary.
9. Added: duplicate-hashtag-channel detection, hashtag input validation
   (trim/empty/leading-`#` normalization, truncate-before-hash), and an
   explicit note that channel deletion/reordering is out of scope for
   this pass.

## Changes from v2 (for reference)

Responds to "Critique of v2" below — every point in it was independently
re-verified against source (line numbers checked directly) before being
folded in, same discipline as the v1 critique pass.

1. **Part C redesigned from RAM-only boot-time `needs_drain` to a
   persistent `PENDING_SYNC` flag**, cleared only after confirmed
   delivery (`_serial->writeFrame()` actually called), checked directly
   inside `CMD_SYNC_NEXT_MESSAGE` rather than a separate `loop()` staging
   step. Fixes the "resends already-synced history every reboot" bug
   (critique high-priority #1), the RAM-staging loss window (#2), and the
   silent-overflow-drops-backlog gap (#3) — the last one falls out
   automatically since a drained record is written directly to serial
   within one handler call, never re-entering the evictable
   `offline_queue`.
2. **`Frame` (`MyMesh.h:234-239`) gains a `record_id` field** so a
   live-path pop can be traced back to the persisted record it should
   clear — new touchpoint on an existing struct, called out explicitly
   since it's a real (if small) change to shared infra.
3. **`source_id` for channels changed from raw `channel.secret` to
   `sha256(channel.secret)`** (design correction #3) — avoids repeating
   actual channel key material across up to 20 records per channel; same
   identity/collision properties for our purposes.
4. **Record read/write must be field-by-field**, not a raw struct
   `memcpy` (design correction #4) — matches the existing
   `loadContacts`/`saveContacts` convention, avoids compiler-padding
   dependence in the file format.
5. **`TXT_TYPE_CLI_DATA` clarified**: stored and pending-sync-tracked
   uniformly with other message types (needed for correct
   reboot-survival of all protocol traffic, not just chat), but filtered
   out specifically by `MessageHistoryScreen` at render time (design
   correction #5) — mirrors the existing live-path display suppression
   instead of inventing a second storage path.
6. **Channel-slot non-compaction made an explicit invariant** in Part A
   (design correction #6), since Part B's channel identity linkage now
   depends on slot population being stable across save/load — true today,
   must stay true if a future deletion feature is added.
7. Testing and implementation-order sections updated to match the v3
   Part C mechanics (no more `needs_drain`; tests target
   `getOldestPending`/`clearPendingSync` and the sync-handler's two
   branches instead).

## Critique of v2

v2 is a clear improvement over v1: it separates durable display history
from delete-on-sync storage, fixes the unstable source keys, accounts for
signed-message extra bytes, and identifies the existing channel-save
path. The remaining risks are concentrated in Part C's delivery-state
model and in a few implementation details that should be nailed down
before coding.

### High-priority issues

1. **Boot-time `needs_drain` would resend already-synced history after
   every reboot.**

   Part C says to build `needs_drain` at boot by reading every persisted
   history record. That makes "durable history" indistinguishable from
   "undelivered backlog." If a message was received, pulled by the phone,
   kept in durable history, and then the device reboots, v2 will enqueue
   it again because it still exists in the history file. The phone can
   receive duplicates after every reboot, even though v2 fixed
   same-session duplication.

   This conflicts with Goal #3: only backlog accumulated while standalone
   should flow to the phone. Durable history alone is not evidence that a
   message still needs BLE delivery.

   Recommendation: keep persistent delivery state after all. A
   `PENDING_SYNC` bit, separate pending-sync file, or per-record delivery
   cursor is needed. It should survive reboot and be cleared only after
   the message has actually been served through `CMD_SYNC_NEXT_MESSAGE`,
   not merely because the record exists in history.

2. **Clearing drain state at enqueue time can still lose messages on
   reboot.**

   v2 says the drain path should pop a `needs_drain` entry, reconstruct a
   frame, and `addToOfflineQueue(frame, len)`, leaving the durable record
   untouched. But if the device reboots after moving a pending record into
   RAM `offline_queue` and before the phone pulls it, the RAM frame is
   lost. Because the RAM `needs_drain` entry was already popped, there is
   no persistent marker to reconstruct it again.

   Correct delivery semantics require clearing pending state only after
   `CMD_SYNC_NEXT_MESSAGE` returns that specific frame to the phone
   (`MyMesh.cpp:1354-1357`), or at least after the frame has reached the
   serial write path. Existing `Frame` entries carry only bytes/length, so
   the implementation either needs queue metadata (`record_id`/file_pos
   attached to drained frames) or should drain from persistent pending
   storage on demand when the app asks for the next message.

3. **`offline_queue` overflow can silently drop drained persistent
   backlog unless pending state survives the drop.**

   `addToOfflineQueue()` evicts the oldest channel message when the queue
   is full, and if no channel message exists it logs but does not append
   the new frame (`MyMesh.cpp:219-240`). For live RAM-only messages, that
   is the current behavior. For persisted backlog, clearing pending state
   before knowing whether the frame will actually be delivered turns this
   into a durability bug.

   Recommendation: make `addToOfflineQueue()` report success/failure, or
   avoid moving persistent backlog into `offline_queue` unless there is a
   reserved slot. If a drained pending frame is later evicted before the
   phone reads it, the pending marker must remain or be restored.

4. **The pending-sync policy must define what "standalone" means.**

   Current receive paths always call `addToOfflineQueue()`, regardless of
   connection state, and only send a push tickle when connected. If a
   phone is disconnected but the device does not reboot, RAM
   `offline_queue` already handles later sync. If the device reboots,
   only messages not yet pulled by the phone should remain pending.

   That means pending state is not simply "`!_serial->isConnected()` at
   receive time." A message received while connected can still be pending
   if the phone has not yet pulled it before reboot. Conversely, a message
   received while disconnected can stop being pending later in the same
   boot once pulled. The source of truth should be the pull path, not the
   connection state at receipt.

### Design corrections

1. **Use durable history plus durable pending-delivery metadata.**

   A robust shape is:

   - append every received displayable/syncable message to history;
   - create a persistent pending entry referencing `record_id`/file_pos`;
   - attach that pending reference to any `offline_queue` frame built from
     the record;
   - clear the pending entry only after `CMD_SYNC_NEXT_MESSAGE` writes
     that frame to the serial interface;
   - on boot, rebuild RAM state only from pending entries, not from all
     history records.

   This preserves durable on-device history without replaying old synced
   history after reboot.

2. **Consider draining pending records directly in `CMD_SYNC_NEXT_MESSAGE`.**

   The plan currently adds a loop step that moves pending records into
   `offline_queue`. A simpler, more reliable contract may be:

   - first serve existing live `offline_queue`, preserving current
     behavior and ordering for this boot;
   - when `offline_queue` is empty, read the oldest persistent pending
     record, build the frame, write it immediately, then clear pending;
   - return `RESP_CODE_NO_MORE_MESSAGES` only when both queues are empty.

   This avoids a second RAM queue/list, avoids enqueue-time loss windows,
   and aligns pending-state clearing with the actual BLE pull command.
   The tradeoff is that the command handler does a small filesystem read,
   so the implementation should keep records fixed-size and bounded.

3. **Do not store the channel secret repeatedly in every message record
   unless that security tradeoff is intentional.**

   Using full `channel.secret` as the stable channel key is technically
   correct, but it means the message-history file repeats private channel
   keys across records. Channels are already stored in `/channels2`, so
   this may be acceptable for this device, but it should be explicit.

   Alternative: store a 32-byte SHA-256 digest of `channel.secret` as the
   history key. Keep the current channel name snapshot for display, and
   derive the current slot for BLE reconstruction by comparing the digest
   against configured channels' secrets at runtime.

4. **Specify serialization explicitly; do not rely on raw C++ struct
   layout.**

   The record is described as ~245 bytes, but an ordinary C++ struct may
   gain padding depending on field order, packing, and target compiler.
   If the file format matters, read/write fields explicitly like
   `saveChannels()` does, or use a `static_assert(sizeof(...))` with a
   packed struct and versioned migration plan.

5. **Clarify which message classes belong in history.**

   The plan includes `TXT_TYPE_CLI_DATA` in the record. The current UI
   deliberately suppresses CLI data in `_ui->newMsg()` by displaying only
   `TXT_TYPE_PLAIN` and `TXT_TYPE_SIGNED_PLAIN` (`MyMesh.cpp:464-468`).
   Decide whether CLI data should be persisted for phone sync only,
   hidden from on-device history, or shown in a separate/debug view. The
   storage API can support it, but `MessageHistoryScreen` should not
   accidentally expose protocol/control-looking payloads as chat history.

6. **Channel add should persist holes deliberately.**

   The first-empty-slot approach works with today's `saveChannels()`
   because all 40 slots are written. If future channel deletion creates
   holes, that is fine, but only if load/save keep slot identity intact.
   The plan should explicitly avoid compacting channels during save/load;
   otherwise channel indices exposed to BLE clients can shift.

### Suggested revised Part C

Replace the RAM-only boot `needs_drain` design with persistent pending
delivery metadata:

1. On receive, build the live frame as today and add it to
   `offline_queue`.
2. Append the durable history record and create/update a persistent
   pending entry for that `record_id`.
3. When `CMD_SYNC_NEXT_MESSAGE` serves a live frame that has associated
   pending metadata, clear that pending entry after `_serial->writeFrame`.
4. If `offline_queue` is empty, serve the oldest persistent pending entry
   directly from flash, then clear it after writing.
5. On reboot, do not infer pending work from history. Load pending entries
   only.

This is slightly more bookkeeping than v2, but it matches the actual
delivery invariant: history is retained for browsing; pending sync is
cleared by successful pull, survives reboot, and is never reconstructed
from already-synced history.

## Changes from v3-critique (for reference)

A third critique round reviewed the v3 text above against
`channels-and-message-history-critique.md` (2026-07-11, kept as a
standalone file this round rather than embedded here, per the reviewer's
own note in that file). All points independently re-verified against
source before folding in:

1. **Fixed an impossible ordering bug**: v3's Part C step 1 said
   "`addToOfflineQueue()`, then `appendMessage()`, then pass `record_id`
   into the already-pushed `Frame`" — not achievable, since
   `addToOfflineQueue()` only ever copied `len`/`buf` and `Frame` had no
   slot for metadata. Corrected order: `appendMessage()` **first** (to
   get `record_id`), **then** `addToOfflineQueue(frame, len, record_id)`
   with an extended signature. `getFromOfflineQueue()` similarly extended
   to return the `record_id` it popped.
2. **Added explicit `appendMessage()`-failure fallback**: live delivery
   must never depend on flash succeeding — `record_id = 0` and proceed
   exactly as if persistence didn't exist for that message.
3. **Renamed the delivery-confirmation semantic** from "confirmed
   delivered" to "handed to serial transport" — accurate given
   `CMD_SYNC_NEXT_MESSAGE` has no app-level acknowledgement; the plan was
   overstating the guarantee, not describing a functional gap.
4. **Made the pending-record eviction tradeoff explicit and reduced its
   likelihood**: `appendMessage()`'s eviction now prefers a non-pending
   record over a pending one whenever both exist in the scan, only
   falling through to evicting a pending record as a last resort — was
   previously unstated (any oldest record, pending or not, could be
   evicted with no preference).
5. **`getOldestPending()` orders by `record_id`, not timestamp** —
   timestamps can be zero/repeated/clock-adjusted, exactly the reasoning
   that motivated adding `record_id` in the first place; v3's text hadn't
   consistently applied that reasoning to this specific lookup.
6. **`record_id` counter now explicitly persists across reboot** by
   resuming from the max `record_id` found in a boot-time file scan,
   rather than left unspecified (which risked starting back at 1 and
   colliding with a still-live id from before the restart).
7. **Defined missing-channel behavior**: a pending channel record whose
   `sha256(channel.secret)` no longer matches any configured channel
   (e.g. deleted/replaced) is skipped, not stuck retrying forever and not
   incorrectly cleared as if delivered.
8. **Frame builders take `app_target_ver`/V3-layout as an explicit
   call-time parameter**, not persisted per-record — matches how the live
   path already re-evaluates this on every send, and covers the (existing
   but previously unaccounted-for) legacy-vs-V3 frame branching.
9. **Record size stated exactly (245 bytes)**, not "~245", once the
   field-by-field math was actually run.
10. Added: `text_len` bounded against `MAX_TEXT_LEN=160` explicitly noted
    near serialization; test list expanded to cover append-failure,
    eviction-preference, and missing-channel cases; top-of-document note
    added clarifying that the preserved "Changes from vN"/"Critique of
    vN" sections below are historical, not live guidance (their content
    was already superseded by this and the prior round).

## Changes from this critique round (third round, for reference)

A third critique pass reviewed the v3 body above (kept as a standalone
file per the reviewer's own preference, same as the second round). All
points independently re-verified against the plan's current text before
folding in:

1. **Fixed a real Part B/Part D inconsistency**: Part B's record format
   used `sha256(channel.secret)` as the channel `source_id`, but Part D
   told the UI to construct lookup keys with the raw `channel.secret` —
   these would never match, so channel history browsing would silently
   return nothing. Part D corrected to use the digest, and a facade
   helper (`makeChannelMsgLogKey`/`makeContactMsgLogKey`) added to the
   plan specifically so this class of drift can't recur in actual code —
   the digest-vs-raw decision now lives in one place, not at every call
   site.
2. **`getOldestPending()` replaced with `getOldestPendingAfter(after_id,
   out)`**: the single-record signature was described in prose as able to
   "skip to the next pending record" for an unresolvable channel, but the
   API as written had no way to actually do that. The revised signature
   makes skip-and-continue mechanical, and `CMD_SYNC_NEXT_MESSAGE`'s
   handler logic (Part C step 3) rewritten around it as an explicit loop.
3. **Defined `clearPendingSync()`'s failure policy**: previously
   unspecified what happens if the flash write to clear the flag fails
   after the frame was already written to serial. Resolved by extending
   the design's own already-chosen tradeoff (write-then-clear = accept
   possible duplicates over possible loss) consistently: failure to clear
   leaves the flag set, logged, accepting a possible resend rather than
   silently losing tracking.
4. **Stated the live-queue-first starvation tradeoff explicitly**:
   `offline_queue` is always drained before flash-pending is even
   checked, which could in principle delay reboot-recovered backlog
   indefinitely under continuous live traffic. Accepted as-is for this
   pass (given `OFFLINE_QUEUE_SIZE=256`), but written down as a deliberate
   choice with a named future refinement path, not left as an unstated
   assumption.
5. **Two distinct terms introduced for channel identity** ("channel
   runtime identity" = raw secret; "message-store source key" = digest)
   to stop the raw-vs-digest concepts from being casually conflated in
   prose the way they'd drifted apart between Part B and Part D.
6. **Corrected a stale note in Part A**: an earlier draft warned that
   future channel-slot compaction would break Part B's history linkage —
   no longer true once Part B moved to digest-based keys (which are
   slot-index-independent); corrected to note slot stability may still
   matter for other reasons (BLE client expectations), just not this one.
7. **Added explicit `record_id` wrap-at-`UINT32_MAX` behavior**
   (astronomically unlikely given the store only ever holds ~100 records
   at once, but stated rather than left implicit).
8. **Storage sizing now accounts for LittleFS block/metadata overhead**,
   not just raw `slot_count × 245` bytes — matches how `adv_blobs`'s real
   footprint already exceeds its raw record math.
9. Test list expanded: `getOldestPendingAfter()` skip-iteration,
   `clearPendingSync()` failure leaves the flag set, and the
   starvation-acceptance behavior as an explicit tested case rather than
   an implicit one.

## Changes from this critique round (fourth round, for reference)

A fourth critique pass reviewed the v3.2 body above. All points
independently re-verified against source before folding in:

1. **`record_id` widened to `uint64_t`, wrap policy replaced entirely.**
   The previous round's "wrap = reset, resume from 0" policy was unsafe:
   it risked transiently violating the "`record_id = 0` is a sentinel"
   invariant, and — the sharper issue — `getOldestPendingAfter()`'s
   numeric-order delivery guarantee would briefly break exactly at the
   wrap boundary, when fresh low ids and still-present pre-wrap high ids
   could coexist in the ring. Rather than build a compaction/re-id
   migration routine for a state that should never occur, the counter is
   simply 64-bit — wrapping becomes physically unreachable over the
   device's lifetime instead of something to handle. Record size 245 →
   249 bytes, reflected everywhere it's cited in the active plan body
   (historical sections left as-is, describing what was true then).
2. **Channel data datagrams explicitly scoped out.** `onChannelDataRecv()`
   (`RESP_CODE_CHANNEL_DATA_RECV`) is a third `addToOfflineQueue()` call
   site this plan had never accounted for — structurally different
   payload (binary `data_type`+blob, not `txt_type`+text) that doesn't fit
   the current record format. Rather than redesign the record shape mid
   flight to accommodate a dev-namespace feature the original ask never
   mentioned, it's now an explicit, tested non-goal: channel data stays
   exactly as RAM-only as it is today.
3. **Torn-write protection added to `appendMessage()`**, distinguishing
   the fresh-empty-slot case (write `version` last is sufficient) from the
   overwrite/eviction case (must invalidate the slot *first*, then write,
   then finalize — writing `version` last alone would leave a window
   where a torn write shows a valid-looking version over a mix of old and
   new field bytes, which is worse than the empty-slot case's clean
   "reads as absent").
4. **`clearPendingSync()` re-validates before mutating** (defense in
   depth) rather than trusting `record_id` uniqueness alone — cheap given
   the scan that locates the slot already has the comparison available,
   and removes a dependency on an invariant (never-reused ids) that,
   while now much stronger with 64-bit ids, doesn't need to be trusted
   blindly.
5. **`getMessages()` explicitly documented to return pending and
   non-pending records alike** — was implied but never stated; now
   explicit that delivery status and browse-visibility are unrelated
   concerns, so an unsynced local message still shows up in on-device
   history immediately.

## Changes from this critique round (fifth round, for reference)

A fifth critique pass reviewed the v3.3 body above. All points
independently re-verified against source before folding in — notably,
checked the actual `Adafruit_LittleFS::File` header directly to confirm
`flush()`/`close()` return `void` on this platform, which shaped several
of these fixes:

1. **Torn-write protocol strengthened with durability checkpoints, a
   checksum field, and an honest platform-limitation statement.** The
   previous round's "write version last" ordering was necessary but not
   sufficient — a `File` implementation may buffer writes until
   `flush()`/`close()`, and this platform's wrapper returns `void` from
   both, so no sync-failure detection is actually possible in software.
   Rather than pretend otherwise, the plan now states that ceiling
   explicitly, checks `write()`'s return length at three defined phases
   (the strongest signal actually available), and adds a `checksum` byte
   (250th byte) as a second independent validity signal alongside
   `version`. Hardware testing must include power-cycling between each
   phase — added as a **required**, not optional, test.
2. **Eviction/retention now explicitly ordered by `record_id` everywhere,
   not `(pos + timestamp)`.** The plan had already reasoned that
   timestamps are unreliable for `getOldestPendingAfter()`'s delivery
   ordering, but hadn't consistently applied that same reasoning to
   `appendMessage()`'s eviction decisions, which still tracked "oldest"
   by timestamp. Fixed, with a new regression test using zero/duplicate/
   backward-moving timestamps to lock it in.
3. **"Message history" scope decided explicitly: received messages
   only.** Persistence was only ever wired into the two receive
   callbacks; the two outgoing-send command handlers
   (`CMD_SEND_TXT_MSG`/`CMD_SEND_CHANNEL_TXT_MSG`) were never mentioned,
   silently making this a one-directional log rather than a conversation
   history without saying so. Rather than expand scope to cover outgoing
   sends too (doubling the wiring surface into command-handler code, not
   just receive-callback code), this plan explicitly scopes to
   received-only and says so in Goals, Part B, and the UI labeling
   ("Received messages," not "Conversation"/"Chat") — matching the
   original ask (standalone browsing of incoming traffic) without
   silently overreaching or silently underreaching.
4. **`Frame`'s RAM cost fixed by using a parallel array instead of an
   embedded field.** Adding `uint64_t record_id` directly to the
   currently-all-`uint8_t` `Frame` struct would trigger alignment padding
   that inflates the real cost well beyond the raw 8 bytes suggested,
   across all 256 `OFFLINE_QUEUE_SIZE` entries on this variant. A
   parallel `uint64_t offline_queue_record_ids[256]` array is exactly
   2048 bytes with no padding waste, and leaves the existing `Frame`
   struct — and any code that already assumes its layout — untouched.
5. **"Exactly once" delivery language corrected** to accurately describe
   best-effort delivery biased toward possible duplicates over possible
   loss — the plan's own design (write-before-clear, no app-level ack)
   already implied this, but the summary prose overstated the guarantee.
6. **File-level format header added** (magic/version/record_size/
   slot_count), so a future record-format change that alters the byte
   stride triggers a clean full-file reinitialization instead of
   misparsing records at the wrong stride — the per-record `version` byte
   alone only ever protected against individual bad records, not a
   stride change.
7. **Serialization round-trip tests added to Part E** — previously the
   test list covered scan/eviction logic but never actually exercised the
   field-by-field encode/decode path, exact size, or the new
   checksum/version rejection paths.
8. Stale "200-slot ceiling" reference corrected to point at the current
   ~100-slot working figure; `clearPendingSync()`'s success meaning given
   the same honest platform-limitation caveat as the torn-write protocol.

## Changes from this critique round (sixth round, for reference)

A sixth critique pass reviewed the v3.4 body above and found one genuinely
severe bug plus several real correctness/consistency gaps. All points
independently re-verified against the plan's current text before folding
in:

1. **Fixed a severe bug: the checksum covered `flags`, so every delivered
   record would fail validation the moment `clearPendingSync()` ran.**
   `clearPendingSync()` mutates only `flags` (the `PENDING_SYNC` bit) and
   was never going to recompute a checksum that covered it — meaning
   every successfully delivered-and-cleared record would silently fail
   checksum validation from that point on, removing it from both
   `getMessages()` (breaking durable browsing) and the boot `record_id`
   scan (corrupting id continuity). This would have quietly broken the
   entire durability story the moment it was exercised. Fixed by
   redefining the field (`crc32`, renamed from `checksum`) to cover only
   immutable content, explicitly excluding `version`, itself, and
   `flags` — `clearPendingSync()` is now correctly just a plain one-byte
   write with no checksum story of its own. Added a direct regression
   test: encode-pending, clear via the real path, confirm still valid and
   visible after a simulated reopen.
2. **Upgraded the 1-byte XOR to CRC32.** XOR was a weak discriminator
   (~1-in-256 accidental-acceptance odds, and blind to even-numbered
   matching bit-flip pairs) for a field whose entire job is catching
   partial writes. CRC32 costs 3 more bytes/record — negligible against a
   ~253-byte record in a ~100-slot file. Record size 250 → 253 bytes,
   updated everywhere it's cited in the active body.
3. **Fixed a real interop bug: truncating an overlong hashtag before
   hashing joins the hash of a different name than the user typed.**
   Making the locally stored name and hash input consistent with each
   other doesn't fix the fact that another MeshCore client hashing the
   user's actual (un-truncated) entry computes a different secret
   entirely. Changed to reject overlong names with a validation error
   instead of silently truncating. Also made repeated-leading-`#`
   normalization an explicit single rule (strip all, re-add exactly one)
   rather than an ambiguous "strip one" that could misinterpret a
   deliberate `##name`.
4. **Corrected the hardware torn-write test's expected-result matrix** —
   the previous draft said "confirm absent in every case" including after
   phase 3 completes, which is simply wrong: phase 3 completing
   successfully is the normal success path (record present and valid),
   not a failure case to detect. Replaced with the correct three-way
   matrix (absent after phase 1 or interrupted phase 2; present-and-valid
   after completed phase 3).
5. **`getMessages()` now explicitly required to share the same
   decode-and-validate routine** as the two delivery-path scans — an
   unstated gap that would have let a corrupted record still render in
   the UI even though it was correctly excluded from delivery.
6. **File-header policy completed**: `slot_count` mismatch added
   alongside magic/version/record_size as a trigger for reinitialization
   (a `slot_count`-only change was previously and inconsistently left
   out); and a transient I/O failure (couldn't read the header at all) is
   now explicitly distinguished from a confirmed-incompatible header —
   only the latter triggers destructive reinitialization.
7. **Added explicit reserved-byte/unused-tail zeroing** before computing
   `crc32`, so stale fragments from a previously-evicted record's
   `extra`/`origin`/`text` tail can't linger on flash or make test
   fixtures non-deterministic.
8. **Added the parallel-queue-metadata overflow test** — confirms
   `offline_queue_record_ids[]` stays in lockstep with `offline_queue[]`
   through the existing channel-frame eviction path specifically, not
   just the simple append/pop cases.
9. Removed a stale promise (`appendMessage()` returning `file_pos`, which
   nothing downstream actually uses) and made `getMessages()`'s ordering
   explicit (`record_id`/receive-order, not timestamp — same reasoning
   already applied to `getOldestPendingAfter()`, now applied
   consistently). Specified little-endian as the stated (not merely
   assumed) byte order for all multi-byte fields, since field-by-field
   serialization avoids struct padding but doesn't by itself define
   endianness.

## Changes from this critique round (seventh round, for reference)

A seventh critique pass found two genuinely serious issues (a real
interop-breaking bug, and a factual error about which filesystem this
data actually lives on) plus several real design gaps. All independently
re-verified against source before folding in — notably, checked
`Widgets.h:291-306` directly for the charset claim and
`platformio.ini`/`main.cpp` directly for the `EXTRAFS` claim:

1. **Fixed a real interop bug: hashtag entry would have hashed private
   display-encoding bytes, not UTF-8.** `TextFieldWidget::charset()`
   includes single-byte Polish-glyph codepoints (`0x80-0x91`) that the
   source's own comment says explicitly are "NOT UTF-8." Reusing this
   widget unmodified for hashtag entry meant a user selecting a Polish
   glyph would have this device hash and store bytes no other MeshCore
   client would ever produce or recognize — defeating the entire point
   of hashtag channels being a documented, interoperable mechanism. Fixed
   by adding a charset-mode parameter to `TextFieldWidget`
   (`ASCII_ONLY` vs. the existing default), with `AddHashtagChannelScreen`
   using the new restricted mode.
2. **Corrected a factual error about the storage location.** The plan
   claimed `EXTRAFS`/`QSPIFLASH` were undefined for this variant and that
   `DataStore` therefore used only `InternalFS`. Actually, `EXTRAFS=1` is
   set via this variant's `extends = nrf52_base` chain, and
   `main.cpp:21-24` constructs a second `CustomLFS` region (`ExtraFS`,
   `0xD4000`/`0x19000` = exactly 100 KiB) that `_getContactsChannelsFS()`
   already returns in preference to `InternalFS` — contacts, channels,
   and `adv_blobs` already live there today, and the new message-history
   file will too. The *conclusion* (no external SPI/QSPI chip) was right;
   the *reasoning* (single internal-flash region, abundant headroom) was
   wrong, and mattered concretely: 100 KiB total, shared with up to ~53
   KiB of contacts at the `MAX_CONTACTS` ceiling, makes a ~25 KiB history
   file a real quarter of the partition, not a small addition to
   abundant free space.
3. **Added explicit store-state gating** (`UNINITIALIZED`/`READY`/
   `UNAVAILABLE`) so a transient header-read failure can't let
   `appendMessage()` assign a `record_id` before the boot-time max-id
   scan has actually completed — closing a race the "don't reinitialize
   on transient I/O failure" policy had opened without saying so.
4. **Removed a genuinely stale, contradictory test paragraph.** Part B's
   detailed torn-write section already had the correct three-way
   expected-result matrix from the *previous* critique round, but Part
   E's separate "Hardware-only" test paragraph still had the old, wrong
   version ("confirm absent in every case" including after phase 3) —
   an editing oversight where a new corrected explanation was added
   without removing the old contradictory one. Now points at the single
   correct matrix.
5. **Pinned the CRC32 implementation and parameters explicitly** — no
   CRC32 dependency currently exists for this target or `env:native`
   (`bakercp/CRC32` is only used by unrelated e290/e213 display variants);
   specified the standard CRC-32/ISO-HDLC parameters, the
   `"123456789" → 0xCBF43926` check fixture, and a small shared
   local implementation rather than adding a new external dependency to
   two more build environments.
6. **Fixed a real RAM-sizing gap in Part D.** A bulk `getMessages(key,
   out[20])` would materialize several KiB on the stack inside a UI
   callback, on top of the queue/contact/preview RAM already budgeted
   elsewhere. Redesigned around single-record `getMessage()`/
   `getMessageCount()` accessors, mirroring `ContactListScreen`'s
   existing one-record-per-visible-row pattern exactly, rather than
   inventing a new shape.
7. **Defined the channels-full branch** (previously unspecified) and
   added flag-masking (`KNOWN_FLAGS`) so a corrupted `flags` byte's
   unknown bits can't be misread as additional valid state, with the
   residual bit-0-corruption risk stated as consistent with, not beyond,
   the existing best-effort delivery guarantee.
8. Renamed Part C's heading (still said "confirmed delivery" after the
   body had already been corrected to "handed to serial transport" rounds
   ago); clarified the user-typed-`#` normalization branch is currently
   unreachable from on-device typing (defensive-only); made file-creation
   ordering explicit (preallocate slots before writing the header;
   validate total file size, not just header fields, at startup).

## Changes from this critique round (eighth round, for reference)

An eighth critique pass found two logic bugs in the CLI-message handling
and a significant storage-capacity miscalculation, plus real design gaps
in retry mechanics and file-creation atomicity. All independently
re-verified against source before folding in — notably,
`DataStore.cpp:4-8` for the `MAX_BLOBRECS` value and a from-scratch
recalculation of `BlobRec`'s actual size:

1. **Fixed a real UI bug: filtering CLI records after indexing breaks
   scroll bounds and counts.** `getMessageCount()`/`getMessage()` (the
   previous round's API) included all message types; `MessageHistoryScreen`
   filtered `TXT_TYPE_CLI_DATA` out only when rendering. Hidden records
   still consumed indices, so pages could contain blank rows, the
   reported count could exceed what's actually displayable, and a source
   with only CLI data could show an empty screen with a nonzero scroll
   range. Fixed by moving the filter into the API itself
   (`getVisibleMessagePage()`) — CLI records
   are outside this API's universe entirely, never present to filter out
   later.
2. **Fixed a real logic bug: CLI traffic could evict the entire visible
   last-20 history.** The per-source retention cap counted all
   `txt_type`s uniformly, so a contact with frequent CLI/control data
   could push out every displayed message even though CLI records are
   never shown — contradicting the feature's own "last 20 received
   messages" promise. Fixed by scoping the cap to visible types only and
   making delivered CLI records the first eviction candidate at every
   tier (Part B's revised eviction-preference order).
3. **Corrected a significant storage-capacity miscalculation.**
   `MAX_BLOBRECS` is 100 when `EXTRAFS` is defined (`DataStore.cpp:4-8`),
   not 20 as an earlier round assumed (the 20 fallback only applies
   *without* `EXTRAFS`/`QSPIFLASH`, and this variant does define
   `EXTRAFS`). Recalculating `adv_blobs`'s real footprint at ~18 KiB
   (not ~4.3 KiB) means contacts + channels + `adv_blobs` alone reach
   ~99.2 KiB of a 100 KiB `ExtraFS` partition at their compiled maxima —
   meaning the proposed 100-slot history file isn't a "conservative
   starting point," it's essentially incompatible with the other stores'
   own configured ceilings. Replaced the sizing methodology: a
   preallocated-once file must be sized against a deliberate future-
   growth headroom policy, not today's free space (which will shrink as
   contacts/adverts accumulate after history is already preallocated) —
   likely landing materially below 100 slots.
4. **Made the `UNAVAILABLE → READY` retry mechanical.** The previous
   round's state model said retry "may" happen on a future append but
   didn't define what triggers it. Added `ensureMessageStoreReady()` as
   the single entry point every public operation calls, with an explicit
   backoff interval — replacing a described-but-unimplementable behavior
   with one concrete function.
5. **Made fresh-file creation byte-exact.** "Preallocate slots first, then
   write the header" was ambiguous once the header's own 9-byte
   footprint at file offset 0 was accounted for. Defined the exact
   6-step sequence (zero placeholder header → zero-filled slots → flush
   → real header at offset 0 → flush/close), and added power-loss tests
   specifically during file *creation*, distinct from the existing
   record-*overwrite* torn-write tests — different code paths, different
   failure windows.
6. **Flagged the synchronous receive-path storage cost for benchmarking**
   — every received message now runs a full-file scan plus three
   write/flush phases inside the receive callback, before reaching the
   RAM queue, on internal flash. This hadn't been measured or estimated
   for worst-case latency/flash endurance; documented as a required
   benchmark with an explicit fallback direction (RAM slot-index cache,
   or bounded deferred writes with their reboot-loss window stated) if
   the synchronous cost proves too high.
7. Wording/consistency fixes: "both boot-scans" → "all record readers"
   (there are now three, not two); Part A's charset item clarified to
   distinguish "no new characters" from "needs a restricted charset
   mode" (both were true but read as contradictory); removed the old
   raw `getMessage()`/`getMessageCount()` names now that the visible-only
   page API replaces them everywhere.

## Changes from this critique round (ninth round, for reference)

A ninth critique pass found two genuine logic bugs in the eviction design
— including a real self-contradiction between the design and its own
stated test guarantee — plus a serious buffer-safety issue and an
overpromising Goals statement. All independently re-verified against the
plan's own prior text and against source before folding in:

1. **Fixed Bug 1: the per-source visible cap had two disagreeing trigger
   conditions, and its own eviction tier couldn't satisfy the constraint
   it was supposed to enforce.** The cap's outer trigger said "20
   non-pending visible records" while its own tier list's trigger said
   "20 non-pending-or-pending visible records" — different conditions
   that could let a 21st visible record through (e.g. 19 cleared + 1
   pending = the outer condition's "20 non-pending" was never met).
   Separately, the first eviction tier (evict this key's cleared CLI
   record) could never actually relieve visible-cap pressure, since
   evicting a CLI record doesn't reduce visible count — writing a new
   visible record into that freed slot took visible count from 20 to 21,
   not back to 20.
2. **Fixed Bug 2: the eviction tiers implemented "protect all pending
   records first," directly contradicting Part E's own stated test
   claim that visible history is immune to CLI eviction pressure.** Both
   guarantees can't hold in one bounded shared store simultaneously — a
   choice had to be made. Resolved by explicitly choosing **history-first**
   (CLI records, pending or cleared, always rank below all visible
   records for retention) and restructuring the single shared tier list
   into two separate mechanisms: per-source visible-cap enforcement
   (never satisfiable by evicting CLI) and global slot-pressure eviction
   (strict CLI-then-visible order). Part E's tests now assert what this
   design actually guarantees, not a stronger claim it doesn't.
3. **Fixed a real buffer over-read risk**: `text_len == 160` is
   explicitly permitted by the record format (no NUL-terminator byte left
   over), but `translateUTF8ToBlocks()` scans for a NUL and reads one
   byte of lookahead beyond it — passing `record.text` directly would
   read past the field's end. Fixed by requiring a bounded scratch-buffer
   copy (exact `text_len` bytes + explicit NUL) before any call to the
   transcoder, applied to `origin` as well since it has no guaranteed
   terminator either.
4. **Corrected Goals to stop overpromising given the corrected (much
   smaller) global slot count.** "Last 20 per contact/channel" and
   "backlog survives reboot" both read as unconditional guarantees; with
   a 20-30-slot *global* cap (this round's storage-sizing correction),
   neither can actually hold once more than a couple of sources are
   simultaneously active, and reboot-survival is now bounded by the small
   flash store, not the 256-entry RAM queue. Reworded both goals to state
   what's actually deliverable (per-source cap subject to a shared global
   cap; backlog recovery bounded by the flash store's size).
5. **Design corrections**: message-history initialization must run after
   the existing `migrateToSecondaryFS()` call (confirmed the actual
   `DataStore::begin()` ordering), not before, so upgrading a device with
   existing data doesn't have history compete for space before migration
   completes; the flash-latency benchmark is now an explicit gate with a
   stated decision rule, not just a documented risk; `getVisibleMessageCount()`/
   `getVisibleMessagePage()` merged into one call returning both count and
   page from a single scan/snapshot (avoiding both a race and a redundant
   second scan), with explicit `start`-clamping guidance; changing the
   compiled slot count was made an explicit, named destructive-migration
   consequence rather than an implicit one.
6. Lower-priority fixes: corrected a stale "`adv_blobs` = 20 slots" claim
   still lingering in "Current state" (should have been updated to 100
   alongside the rest of that correction); fixed a KiB unit-conversion
   error (96.9 KiB, not 99.2 — same conclusion, corrected number);
   clarified that `adv_blobs` is fully preallocated up front and doesn't
   grow the way contacts do, so headroom policy should target contact
   growth specifically; fixed a stale "CLI filtered at the UI layer"
   sentence left over from before this round's CLI-filtering fix moved
   that logic into the storage API.

## Changes from this critique round (tenth round, for reference)

A tenth critique pass found two instances of genuinely stale/
self-contradicting text left over from the previous round's redesign,
plus real gaps in the existing-code migration safety, semantic
validation, API contract, and implementation sequencing. All
independently re-verified against source and against the plan's own
current text before folding in:

1. **Removed two stale, self-contradicting leftovers from the round 9
   eviction redesign.** Part C item 5 still summarized the eviction
   policy as the superseded "prefer non-pending first, pending only
   evicted once everything is pending" — no longer true once history-first
   global eviction was adopted (a pending CLI record is *intentionally*
   evicted before a cleared visible one). Part E still had a test
   asserting the old rule directly next to the newer, correct
   history-first test — the two could not both pass against the same
   implementation. Both corrected/removed; this is exactly the kind of
   drift the "historical sections are not live guidance" warning at the
   top of this document exists to guard against, and it happened in the
   *active* body this time, not an old section.
2. **The existing `migrateToSecondaryFS()`/`checkAdvBlobFile()` routine
   has real, pre-existing safety gaps this plan can't paper over by
   scheduling around them.** Direct inspection found `checkAdvBlobFile()`
   (which runs *before* migration) already creates an empty `/adv_blobs`
   on `ExtraFS`, which makes the migration's own
   `!_fsExtra->exists("/adv_blobs")` gate always false — old advert data
   never migrates, today, independent of anything in this plan. Separately,
   contact/channel migration ignores `write()`'s return value and deletes
   the source file regardless of whether the copy actually succeeded.
   This plan now states plainly that scheduling history-init after
   migration prevents the *new* feature from making things worse, but
   does not itself establish a safe upgrade guarantee — that would
   require fixing pre-existing bugs out of scope for this feature.
3. **Added semantic bounds validation beyond CRC/version** — a
   CRC-valid record can still contain an out-of-range `text_len`,
   invalid `type`/`txt_type`, or wrong `extra_len`, which would defeat
   the bounded-scratch-copy fix Part D added specifically to prevent a
   buffer over-read. All record readers now reject semantically invalid
   values after CRC passes, with fixtures using a *valid* recomputed CRC
   over invalid field values to prove the two checks are independent.
4. **Defined `getVisibleMessagePage()`'s return contract precisely** —
   it returned `int` while also returning two values by reference, with
   the `int`'s meaning never specified. Changed to `bool` (success/
   failure) with explicit behavior for negative `start`, non-positive
   `max_out`, an unavailable store, and `start` past the current count
   (returns success with `filled=0`, the signal the caller needs to
   re-clamp and refetch within the same render pass, not wait for the
   next one).
5. **Made the flash-latency benchmark an actual numbered implementation
   step**, not just a described-but-never-placed gate — inserted between
   the `DataStore` prototype and receive-path wiring, with a stated
   decision rule for what happens if it fails.
6. **Defined runtime (post-`READY`) failure handling** — the state model
   only covered startup failures; added the operation-local-vs-
   store-invalidating distinction so a single bad write doesn't
   needlessly tear down an otherwise-healthy store, while a genuinely
   inaccessible file correctly drops back to `UNAVAILABLE` and forces a
   full re-validation before resuming.
7. Added an `ENOSPC`-during-creation test (the more probable real failure
   on this near-full partition, distinct from the existing power-loss
   tests); corrected a KiB-total misattribution (the ≈96.9 KiB figure
   included the proposed history file, not just the three existing
   stores, which are ≈72.2 KiB alone); corrected Goal 3's "most recent
   slice" language to reflect policy-based, not pure-recency, eviction;
   fixed a leftover "confirmed delivered" comment to match Part C's
   already-corrected "handed to serial transport" terminology.

## Changes from this critique round (eleventh round, for reference)

An eleventh critique pass found a genuinely unaddressed architectural gap
(shared-infrastructure feature gating) and a serious existing-code
finding (`saveChannels()` can silently lose all channel data on a failed
rewrite), plus real error-handling gaps in the pending-sync scan and the
channel list UI. All independently re-verified against source before
folding in:

1. **Decided feature gating: `ENABLE_MESSAGE_HISTORY` build flag, scoped
   to this variant only.** Every prior round added fields/methods/
   receive-path behavior to `MyMesh.*`/`DataStore.*` unconditionally —
   but those files are shared by every companion-radio variant (ESP32,
   RP2040, STM32, other nRF52 boards), while this plan's design (ExtraFS
   sizing, `File` API assumptions) is specific to this one board. Fixed
   by gating all of it behind a build flag defined only in this variant's
   `platformio.ini`, added as its own first implementation step (since
   everything else depends on it existing), with a build-matrix check
   (this variant with the flag on, at least one other variant with it
   off) added to the final step.
2. **Fixed a serious existing-code finding: `saveChannels()` can silently
   destroy all previously-saved channels.** It returns `void`, and its
   `openWrite()` helper deletes the old `/channels2` file *before*
   opening the new one — so a failed rewrite (realistic, given this
   plan's own near-capacity `ExtraFS` finding) doesn't just fail to add
   one channel, it can leave every previously-saved channel missing or
   partial with zero error signal. This existing gap becomes a direct
   feature requirement once an on-device add flow depends on it. Now
   requires `saveChannels()` to report failure, `AddHashtagChannelScreen`
   to check it and roll back the in-RAM channel state rather than show a
   false success.
3. **Made `getOldestPendingAfter()` tri-state** (`FOUND`/`NONE`/`ERROR`,
   not `bool`) — a storage failure was previously indistinguishable from
   "genuinely nothing pending," which would have told a polling phone app
   the backlog was fully drained when it was merely unavailable, with no
   guaranteed later push once the store recovered.
4. **Picked a definitive migration release rule**, replacing "two options,
   neither chosen" from the previous round: rather than hardening the
   existing (separately buggy) migration routine, this plan now defines
   a concrete, firmware-enforced precondition — check for leftover
   legacy primary-FS files right after `migrateToSecondaryFS()` runs, and
   skip enabling message history entirely (stay `UNAVAILABLE`) if
   migration hasn't provably completed, rather than a documentation-only
   assumption firmware can't actually check.
5. **Fixed `ChannelListScreen`'s visual-row-to-slot mapping** — channel
   deletion already exists via the *existing* BLE protocol
   (`CMD_SET_CHANNEL` with an empty name/secret), so slot holes are a
   real scenario even though this plan's own on-device UI never creates
   one; ENTER now maps the selected visual row to its actual physical
   slot index instead of assuming they're the same.
6. **Added the I/O-error-vs-invalid-record distinction** across all three
   record readers (a read/seek/open failure at a known in-bounds slot is
   an operation error, not "this record doesn't exist") and **resolved a
   real contradiction in the unknown-flags policy** (one description said
   mask-and-accept, another said reject — now consistently reject, safer
   for a versioned format).
7. **Specified `record_id` consumption on failed appends** (consumed
   unconditionally, even on failure — simpler and avoids any risk of two
   logical writes sharing an id) — previously unspecified entirely.
8. Lower-priority: fixed a third lingering occurrence of the
   96.9-vs-72.2-KiB misattribution (in the implementation-order step this
   time, having already been fixed elsewhere); loosened the facade's
   "mirrors the API 1:1" wording so the UI/storage boundary isn't
   over-coupled; fixed a cross-reference pointing "below" at content that
   was actually above; added an explicit note not to treat the "21
   tests" count as a live invariant.

## Changes from this critique round (twelfth round, for reference)

A twelfth critique pass found that the previous round's two headline
fixes — the migration release rule and the channel-persistence fix —
were each still incomplete in a way that defeated their own purpose, plus
a genuine blocker in the test plan itself. All independently re-verified
against source before folding in:

1. **The migration release rule from round 11 didn't actually work**:
   checking for "no leftover legacy files" assumed source-absence proved
   success, but the existing copy loop deletes the source unconditionally
   regardless of whether the copy succeeded — so the check could pass
   while the only good copy was already gone. Fixed with a minimal,
   targeted hardening of the copy loop itself (verify byte counts before
   removing any source) plus a durable `/migration_complete` marker
   written only by that verified path — stronger and more direct than
   inferring success from absence, and now includes a two-boot test
   requirement (a migration gate that only checks the boot where the
   failure happened isn't sufficient).
2. **The channel-persistence fix from round 11 was still "ideal," not
   mandatory** — this round's own change summary had overstated it as
   fixed. Detecting a failed save after the old file is already deleted
   cannot restore it; durability has to come from never deleting the old
   file first. Replaced with an exact, mandatory temp-file-write-verify-
   then-`rename()` sequence (`Adafruit_LittleFS::rename()` confirmed
   available), and — a second gap in the same finding — the existing
   `CMD_SET_CHANNEL` BLE handler was still never updated to check the new
   return value, so the already-shipping phone-app path would have kept
   reporting false success even after `saveChannels()`'s signature
   changed.
3. **Found the test plan's foundational gap**: `[env:native]` only
   compiles `Utils.cpp` and has no `ENABLE_MESSAGE_HISTORY` define, so
   the extensive Part E test list — built up over many rounds — had
   nowhere it could actually run as specified. Added an explicit
   host-test architecture (extract testable logic into
   Arduino/`File`-independent production units, add a dedicated
   `env:native_history` environment) as a prerequisite before the test
   list means anything, and reflected both environments by name
   throughout the implementation order.
4. Design corrections: `saveChannels()`'s hardening decided as a shared,
   portable-scope fix (not gated behind the feature flag, since the
   data-loss risk isn't specific to this board) with an explicit
   platform-branch scope (nRF52/STM32 only, matching the existing
   pattern in `DataStore.cpp`); the flash-endurance benchmark given an
   actual pass/fail criterion instead of "estimate it"; peak
   transactional workspace (temp channel file + old file coexisting,
   history-file reinit) added to the sizing gate alongside steady-state
   totals.

## Changes from this critique round (thirteenth round, for reference)

A thirteenth critique pass found that the round-12 migration hardening
was itself broken in three independent ways — this is the second
consecutive round where the migration fix didn't actually fix it, which
is why this round's response is a full rewrite of that section rather
than another patch. All independently re-verified against source
(reading `migrateToSecondaryFS()` end-to-end this time, not just the
branches touched previously):

1. **A second, unconditional cleanup block silently undid the entire
   verify-before-remove fix.** `migrateToSecondaryFS()` has a trailing
   block, after the three copy branches, that deletes the primary
   `adv_blobs`/`contacts3`/`channels2` files unconditionally — so even a
   correctly-hardened per-branch removal was overridden moments later.
   Missed in round 12 because that round's source reading stopped at the
   three copy branches without reading the rest of the function.
2. **The `adv_blobs` copy loop was hardcoded to 20 records**, not
   `MAX_BLOBRECS` (100) — moving migration earlier (needed to fix the
   ordering bug) meant a "verified" migration would still permanently
   truncate the store, since `checkAdvBlobFile()` skips preallocating
   the remaining 80 slots once it sees the destination already exists.
3. **The verification method contradicted a platform limitation this
   plan had already established elsewhere.** `Adafruit_LittleFS::File::
   close()` discards its result, exactly like `flush()` — already
   documented as a real limitation for the message-history torn-write
   protocol — but the migration section had claimed matching `write()`
   return lengths was sufficient and close/reopen verification
   unnecessary, inconsistent with how the same document treats the
   identical platform ceiling everywhere else.

Fixed with a complete rewrite: the copy mechanics (remove the
unconditional cleanup, fix the record count), a close-reopen-verify
step (framed honestly as "the strongest signal available on this
platform," matching the torn-write protocol's own framing), and —
addressing the previously-undefined bootstrap/invalidation/retry
behavior — a five-state marker state machine (marker present;
already-migrated-under-old-firmware bootstrap, an explicit accepted
compromise since there's no source left to re-verify against;
fresh device; normal migration; source-plus-destination retry, which is
what actually gives a failed migration a path to converge on a later
boot) plus marker invalidation if a legacy file reappears.

Also this round: `saveChannels()`'s temp-file verification changed to
close-reopen-recheck for the same platform-ceiling reason; `CMD_SET_CHANNEL`
(the existing BLE handler, which also handles channel *deletion*) now
gets the same in-RAM rollback-on-failure behavior previously required
only for the new on-device UI, via one shared snapshot/restore helper
rather than two independent copies; added reboot/power-loss-specific
tests for channel replacement (stale `.tmp` cleanup, power loss during
`rename()`, verifying post-reboot file contents directly rather than
inferring survival from a single `rename()` call's return value); and
clarified the `ENABLE_MESSAGE_HISTORY` scope statement to explicitly
name the one intentional exception (`env:native_history`) rather than
leaving "defined only in the two firmware environments" as a claim that
technically contradicted Part E's own native-history environment.

## Changes from this critique round (fourteenth round, for reference)

A fourteenth critique pass found that round 13's rewrite of the migration
section — itself a from-scratch redesign written specifically to fix
round-12's bugs — was broken in four more ways at once. This is the third
consecutive round with major migration-section bugs, which is why this
round's fix isn't another five-state patch but a structurally different,
simpler design that happens to make most of the previous state
enumeration unnecessary. All independently re-verified by close reading
of the plan's own text (these were internal contradictions, not source
mismatches):

1. **The five states were whole-device, but migration is genuinely
   per-store.** Contacts, channels, and adv_blobs can each independently
   be in a different situation — the five-state model had no way to
   describe realistic mixed installations, and "destination present and
   populated" couldn't distinguish a legitimately empty contacts store
   from an incomplete one.
2. **State 5 deleted a possibly-good destination before confirming its
   replacement worked**, and the "primary source is more trustworthy"
   assumption behind it directly contradicted this same section's own
   downgrade-scenario reasoning a few paragraphs earlier.
3. **The generic verification rule directly contradicted the adv_blobs
   zero-padding requirement** — "destination size must equal source size"
   can never be true for a store that's deliberately padded to a larger
   fixed size than its source, an internal contradiction between two
   parts of the same rewrite.
4. **The native test architecture (added round 12) didn't cover this
   code at all.** Part E's host-test extraction was scoped to
   message-history *record* logic (plain buffers, no file I/O) — the
   migration/`saveChannels()` fault-injection tests needed a completely
   different kind of test double: a fake filesystem adapter that can
   inject open/write/close/rename failures, which didn't exist anywhere
   in the plan.

**Fix**: replaced the five-state enum with per-store independent
resolution: trust a structurally-valid existing destination outright
(no comparison against a possibly-stale source needed, which is what
made the source-of-truth question disappear rather than need answering);
otherwise migrate via copy-to-temp → mandatory *content* verification →
atomic `rename()` → remove source only after the replacement is
confirmed — meaning an existing destination is never deleted before its
replacement exists. This incidentally collapsed the "retry" and
"already-migrated-under-old-firmware" special cases into the same single
rule, rather than needing separate handling. Added the missing filesystem
adapter as an explicit, early implementation step (before the migration/
`saveChannels()` hardening that depends on it, not discovered as a gap
partway through). Also fixed: the channel-rename power-loss test's
invariant (a correct atomic rename can legitimately land on either the
old or new version — asserting it must always be the old one would fail
a correct implementation); the migration hardening's feature-scope
decision made explicit (shared/portable, matching `saveChannels()`); and
the remaining `ENABLE_MESSAGE_HISTORY` wording forward-reference.

## Changes from this critique round (fifteenth round, for reference)

Round fourteen's per-store redesign fixed the previous three rounds'
structural bugs (global-vs-per-store state, destructive retries,
size-verification contradictions, missing fault-injection layer), but a
fifteenth pass found that "trust a structurally-valid destination
outright" — the very simplification that made round fourteen's design
work — has one real gap for `adv_blobs` specifically, plus three smaller
gaps left open elsewhere. All independently re-verified against source
before fixing, not taken on the critique's word alone:

1. **`adv_blobs`'s destination-first trust rule reproduces a real,
   already-existing bug, not a hypothetical one.** Confirmed directly:
   `DataStore.cpp:56,58` still calls `checkAdvBlobFile()` before
   `migrateToSecondaryFS()`, and `checkAdvBlobFile()`
   (`DataStore.cpp:401-412`) unconditionally creates a fully-preallocated,
   all-zero `adv_blobs` destination the first time one doesn't exist.
   That file is structurally valid by every check round fourteen defined
   (right size, right record count), so "structurally valid ⇒ trust it,
   done" would accept the empty file and never look at real advert data
   still sitting in the primary-filesystem source on any upgrading
   device — silently reproducing the exact migration failure this whole
   section exists to fix.
2. **"No destination, no source" and "invalid destination, no source"
   were conflated into one undefined case.** Round fourteen's branch 2
   only fires when a source exists; a destination that exists but fails
   structural validation, with no source to recover from, had no defined
   outcome — not fail, not reinitialize, not degrade — at all.
3. **Structural validation (size/record-count) was treated as stronger
   than it is.** A whole-number-of-records file can still exceed
   `MAX_CONTACTS`/`MAX_GROUP_CHANNELS` and overrun the compiled arrays on
   load; separately, a real independent bug in the same read path
   (`getBlobByKey()`, `DataStore.cpp:523-535` and a near-duplicate at
   `:588`) trusts a persisted `len` byte directly in a `memcpy()` with no
   bound against `MAX_ADVERT_PKT_LEN`, against fixed-size caller stack
   buffers (`BaseChatMesh.cpp:528,542`) — confirmed by reading both call
   sites, not assumed from the critique text.
4. **Migration/reconciliation/salvage temp-file coexistence was absent
   from "Storage sizing" entirely**, on a partition this document's own
   arithmetic already shows is close to its ceiling — the worst case
   (an invalid ~53.2 KiB contacts destination coexisting with its salvage
   temp copy, or `adv_blobs`'s existing-plus-source-plus-merged-temp
   coexistence) is a realistic `ENOSPC` trigger the design hadn't
   accounted for or defined a response to.

**Fix**: gave `adv_blobs` a dedicated reconciliation path — when its
destination is structurally valid **and** a primary source also exists,
merge by 7-byte key (newer `BlobRec::timestamp` wins on overlap, keys
present on only one side are kept) into a verified temp file before
replacing the destination, rather than trusting the destination outright;
this is the one place per-store resolution isn't a single uniform rule,
because it's the one place a real pre-existing bug make it unsafe to be.
Added the missing invalid-destination-with-no-source branch, resolved
per store (`adv_blobs`: rename aside for diagnosis and reinitialize
through the verified temp-write path; contacts/channels: salvage
complete, in-range records up to the first corruption point into a
verified temp file, possibly empty) — always ending in a valid state that
counts as "done," never leaving a known-invalid file live as the
destination. Added `MAX_CONTACTS`/`MAX_GROUP_CHANNELS` count bounds to
structural validation, and a documented acknowledgment that these formats
carry no checksum so structural validity is not proof of historical
correctness. Fixed `getBlobByKey()`'s missing length bound as its own
small, independent fix alongside this hardening pass. Gave migration temp
files their own names (`/adv_blobs.mig.tmp`, `/contacts3.mig.tmp`,
`/channels2.mig.tmp`), distinct from `saveChannels()`'s `/channels2.tmp`,
with matching boot-time cleanup — a leftover migration temp and a
leftover channel-save temp are different failure modes and shouldn't
share a name. Made `/migration_complete` itself a verified, versioned
write (temp-write → content-verify → rename, magic + format-version
payload) rather than a bare existence check, matching how every other
artifact in this design is written. Added migration/reconciliation/
salvage temp-file peak space to the "Storage sizing" headroom contract,
plus an explicit `ENOSPC`-during-migration response (leave source and any
existing destination untouched, leave the store unresolved, retry later
— which the per-store design already guaranteed structurally, just not
stated as an explicit contract before). Fixed the two remaining design
corrections: audited every `saveChannels()` call site (not just the two
already in scope) and found the CLI `rebuild` handler
(`MyMesh.cpp:2035-2045`) also needs to check the new return value; and
tightened "representative build check" to require actually building and
testing the hardened branch on another real nRF52/STM32 `ExtraFS`/QSPI
variant, not only confirming the *unhardened* ESP32/RP2040 branches still
compile. Also removed a stale, contradictory leftover paragraph in the
`saveChannels()` section that still said temp-file verification was
"size (content digest stronger still)" — weaker, optional-sounding
wording left over from before content verification was made mandatory
elsewhere in the same section, found during this round's direct rereading
of the surrounding text rather than named by the critique itself.

## Changes from this critique round (sixteenth round, for reference)

Round fifteen fixed the `adv_blobs` migration-ordering bug, the
undefined invalid-destination-no-source case, weak structural validation,
and several smaller gaps. A sixteenth pass found that two of round
fifteen's own fixes were internally unsound in ways that only appear once
you push on the numbers or reread the actual code they cite, plus two
smaller correctness gaps. All independently re-verified against source
before fixing:

1. **The marker fast path, exactly as round fifteen defined it, can
   suppress the reconciliation round fifteen just added.** Round
   fifteen's marker section explicitly called a stale marker "never a
   correctness risk, only a performance one" — but this plan's own
   downgrade/re-upgrade scenario means a primary legacy file (most
   importantly `/adv_blobs`) can reappear *after* the marker was written;
   trusting the marker blindly would skip exactly the reconciliation
   round fifteen introduced to handle that data. Confirmed this wasn't
   hypothetical: it directly contradicts round fifteen's own stated
   reasoning for why reconciliation exists in the first place.
2. **The `adv_blobs` merge round fifteen specified is mathematically
   impossible as stated.** "All one-sided keys are retained" and "the
   result is exactly 100 records" can't both hold when destination and
   source can together hold up to 200 unique keys — round fifteen
   introduced the reconciliation logic but never gave it a bound. Also
   surfaced by the same review: round fifteen's own justification that "a
   used record's timestamp is never zero" is false — `getCurrentTime()`
   returns `0` before the RTC is ever synced (`ArduinoHelpers.h:12`),
   confirmed by reading the implementation, not assumed — so the
   dedup/tie-break logic needed an explicit rule for equal and zero
   timestamps, not an assumption that ties can't happen.
3. **Round fifteen's own sizing arithmetic shows its capacity fix doesn't
   fully work**: reducing the message-history slot count to zero, which
   is what round fifteen's headroom guidance pointed toward for an
   unfit peak, doesn't rescue a transaction that's oversized on its own —
   an invalid ~53.2 KiB contacts destination plus its own full-size
   `ExtraFS` salvage-temp copy alone can exceed the 100 KiB partition,
   with zero contribution from history. Separately, round fifteen's
   `adv_blobs` "nearly triple footprint" framing double-counted the
   primary-filesystem source against the `ExtraFS` budget — `_fs` and
   `_fsExtra` are different filesystem instances over different flash
   regions (`DataStore.h:17-18`), so the source was never actually
   competing for `ExtraFS` space in the first place.
4. **The `getBlobByKey()` fix from round fifteen assumed the wrong code
   shape for one of the two implementations it claimed to fix.** Rereading
   `DataStore.cpp:588-601` (the `#else`, non-`NRF52`/`STM32` branch) found
   it has no `BlobRec`, no persisted length byte, and no `memcpy()` at
   all — it's a file-per-blob store calling `f.read(dest_buf, 255)`
   directly. "Clamp `len > MAX_ADVERT_PKT_LEN` before the `memcpy()`"
   cannot be applied to code with neither a `len` field nor a `memcpy()`.
   Also found while re-deriving the correct fix: `exportContact()`'s only
   caller (`MyMesh.cpp:1341`) already passes a 176-byte buffer
   (`&out_frame[1]`, `MAX_FRAME_SIZE=176`, `BaseSerialInterface.h:5`), 79
   bytes short of the hardcoded 255 — a real, pre-existing overflow on
   this branch, confirmed by reading the actual call site.

**Fix**: split the marker into an always-run cheap precondition check
(any primary legacy file reappeared, or any destination stopped
validating structurally) that gates a skippable expensive
migrate/reconcile/salvage step — a stale marker is now caught before it's
trusted, not after. Gave the `adv_blobs` merge a real shared validator
(reused by reconciliation, both `getBlobByKey()` bodies, and tests, per
this round's own design correction #1), an explicit destination-wins tie
-break for equal/zero timestamps, and a bounded-output rule (keep only
the newest `MAX_BLOBRECS` unique valid records after dedup). Redesigned
migration/reconciliation/salvage construction around a `_fs`-side
scratch-and-verify-first sequence for every store, so an existing
`ExtraFS` destination and its replacement never coexist there — this
single change fixes both the contacts-salvage capacity impossibility and
the `adv_blobs` sizing miscount at once, and also fixes design correction
#3's `adv_blobs`-reinit transactionality complaint (build+verify the
replacement before touching the invalid original, not after). Split
`getBlobByKey()`'s fix into two platform-specific, independently-tested
fixes matching what each branch actually contains, and fixed the
`exportContact()` buffer-capacity bug this rereading surfaced by moving
to a caller-supplied capacity parameter rather than assuming every caller
already supplies 255 bytes (already false today, independent of this
plan). Also applied design correction #2 (semantic validation for
salvaged contact/channel records, not structural size alone) and design
correction #4 (remove failed temp files immediately on ordinary failure,
not only at next boot) throughout the affected sections.

## Changes from this critique round (seventeenth round, for reference)

Round sixteen's fix for the migration/reconciliation/salvage capacity and
concurrency problems — stage a full-size scratch file on primary FS
(`_fs`) before touching `ExtraFS` — turned out to rest on two unverified
assumptions about the actual target hardware, both wrong. A seventeenth
pass caught this, plus two smaller correctness gaps in the same area, all
confirmed by reading the actual platform source before accepting the
critique's claims:

1. **`_fs` (`InternalFS`) is 28 KiB total, not an "independent budget"
   large enough for a contacts-scale scratch file.** Confirmed directly:
   `InternalFileSystem.cpp:34`, `#define LFS_FLASH_TOTAL_SIZE
   (7*FLASH_NRF52_PAGE_SIZE)`; `flash_nrf5x.h:30`,
   `#define FLASH_NRF52_PAGE_SIZE 4096` → 28,672 bytes. Round sixteen's
   design required staging scratch files up to ≈53.2 KiB (contacts) —
   nearly double the entire partition — and, for `adv_blobs`
   reconciliation specifically, an ≈18 KiB scratch *beside* the already-
   present ≈18 KiB source on the same 28 KiB filesystem. Round sixteen
   correctly established that `_fs` and `_fsExtra` are separate filesystem
   instances (so a source never competes with `ExtraFS` space), but never
   went the one step further to check how large `_fs` itself actually is
   before assuming it had room to spare.
2. **`Adafruit_LittleFS` allows only one open file per filesystem
   instance at a time** — confirmed directly, `Adafruit_LittleFS.h:48`,
   the doc comment on `open()`. Round sixteen's `adv_blobs` reconciliation
   design required reading the `_fs` source while writing an `_fs`-side
   scratch file simultaneously — impossible on real hardware regardless
   of capacity, though a permissive test fake without this constraint
   enforced could have made the corresponding test pass anyway while the
   production code could never actually run.
3. **A "verified `_fs`-side scratch, `ExtraFS` original already removed"
   state, relied on by round sixteen as resumable across a reboot, was
   never actually recognizable as such** — file existence, size, or even
   record-level structural validity cannot distinguish a fully-verified
   scratch from a partial file left by a power loss that happened to end
   on a record boundary.
4. **The `adv_blobs.corrupt`/`contacts3.corrupt` diagnostic copies
   introduced across rounds fifteen-sixteen were never cleaned up or
   budgeted** — round sixteen's own "one file at a time" capacity
   invariant was actually two files (corrupt copy + canonical) during and
   after every invalid-destination reinit, on a partition already
   accounted down to single-digit KiB of margin.

**Fix**: rebuilt `adv_blobs` reconciliation around a fixed-size, bounded
in-RAM table (exactly `MAX_BLOBRECS` records, ≈18 KiB — a concrete,
approvable static/stack allocation, and the "streaming/bounded-memory
selection algorithm" design correction #2 asked for two rounds ago)
instead of any `_fs`-side file: the destination is read into the table
first and closed, the source is then streamed against it one record at a
time and closed, and only then is an `ExtraFS`-side temp opened — no two
files are ever open on the same instance at once, no `_fs` space is ever
touched, and the whole operation completes within one boot, eliminating
the unrecognizable-scratch problem for this store entirely rather than
solving it. For contacts/channels salvage — the one case that still
genuinely needs to delete an existing `ExtraFS` file before its
replacement can be installed, since neither filesystem can hold both at
once at `MAX_CONTACTS` scale — added a runtime capacity precondition
against `_fs`'s actually-measured free space (declining salvage
entirely, falling back to verified-empty reinit, when it doesn't fit) and
a CRC32'd transaction manifest (store type, phase, expected byte count,
digest) committed before the deletion, so a subsequent boot can actually
tell a verified scratch from a partial one instead of guessing. Made the
`.corrupt` diagnostic renames transient and same-boot-only for both
`adv_blobs` and contacts/channels — deleted immediately once the
replacement installs, never retained or budgeted as persistent storage —
and added their cleanup to the existing boot-time temp-file sweep. Also
fixed the two remaining design corrections: `getBlobByKey()` now rejects
an oversized read outright in both platform-specific implementations
instead of silently truncating it to `dest_buf_size` (a truncated packet
is indistinguishable from a genuinely short one to the caller); and the
marker precondition check now explicitly treats a transient I/O error
as neither "legacy file found" nor "destination invalid," leaving
everything untouched and deferring to the existing backoff policy rather
than risking a destructive response to an unconfirmed read failure.

## Changes from this critique round (eighteenth round, for reference)

Round seventeen's rebuild of `adv_blobs` reconciliation (bounded in-RAM
merge) and contacts/channels salvage (capacity-gated, manifest-backed)
fixed the previous round's hardware-impossible designs. An eighteenth
pass found four more issues in the same area — one asymmetry the
redesign never addressed, two contradictions between different parts of
the same redesign, and one allocation detail left too open — plus two
smaller resource/ordering gaps. All confirmed by rereading the plan's own
current text and the cited source before fixing, not taken on faith:

1. **Branch 2 (ordinary migration with a structurally-invalid existing
   destination, source present) never got the capacity treatment branch 3
   (salvage, no source) received.** It still writes a full `.mig.tmp`
   beside the existing invalid destination and only replaces it after
   verification — for contacts near `MAX_CONTACTS`, that coexistence can
   exceed the 100 KiB `ExtraFS` partition on its own, the identical
   arithmetic that already forced branch 3 to add a precondition check,
   just never carried over to this sibling branch.
2. **The transient `.corrupt` rename-aside sequence (`adv_blobs` no
   -source reinit, and the contacts/channels no-capacity fallback that
   copies the same pattern) has two power-loss windows that "same-boot
   -only" phrasing doesn't actually close.** Between renaming the invalid
   original aside and renaming the verified temp onto the canonical name,
   or between that second rename and deleting `.corrupt`, a power loss
   leaves a state generic "stray temp files are safe to delete" cleanup
   can't correctly resolve — it doesn't say whether to promote the temp,
   restore `.corrupt`, or do something else.
3. **Advert reconciliation's own detailed sequence still removed the
   source before the atomic `rename()`**, directly contradicting this
   plan's own implementation-order summary of the same step, which says
   source is retained until final verification — a genuine self
   -contradiction between two parts of the same round's work, and one
   with no capacity or one-open-file justification once actually checked
   (the source is on a different filesystem instance, and every file is
   already closed by that point in the sequence).
4. **The ≈18 KiB in-RAM reconciliation table was specified as "static or
   stack" without choosing** — materially different on this target (a
   stack allocation of that size on top of an already-in-use call path is
   a real overflow risk a later measurement can't retroactively prevent).

**Fix**: added the same runtime capacity precondition to branch 2 that
salvage already has, with a simpler resolution once it's needed — the
primary source is already the durable fallback here, so the invalid
destination (never trustworthy to begin with) is deleted outright rather
than needing a quarantine step, and a retry from an untouched source is
always safe. Added an explicit three-state (canonical/`.mig.tmp`/
`.corrupt`) boot-time recovery table, checked before generic temp
cleanup, covering both power-loss windows in the rename-aside sequence,
shared by both paths that use it. Reordered `adv_blobs` reconciliation's
final steps so the `rename()` commits before the source is removed,
resolving the contradiction in the source's favor — no source-only
merged record can now be lost to an interruption anywhere in this
sequence. Chose static storage for the in-RAM table explicitly, with the
consuming call path's stack budget identified as an implementation
prerequisite rather than a follow-up measurement, and explicitly declined
a heap alternative rather than take on an undefined allocation-failure
path for a fixed-size, always-the-same-size table. Also fixed two smaller
gaps: moved the shared CRC32 utility's introduction from step 8 to step 3
(it's needed by step 5's manifest, which runs first, and must not be
gated behind `ENABLE_MESSAGE_HISTORY` since migration hardening isn't
either); added manifest/temp-write overhead and LittleFS block-rounding
margin to the salvage capacity check, instead of comparing raw free bytes
against only the invalid file's serialized size; added an explicit
canonical-validity check *before* consulting the manifest during
boot-time salvage recovery, so a power loss after a successful transfer
but before scratch/manifest cleanup is recognized as "already done"
rather than incorrectly replayed; and corrected a stale forward-reference
("`env:native_history` is set up in step 7 below") left over from an
earlier renumbering, found during this round's own rereading rather than
named by the critique.

## Changes from this critique round (nineteenth round, for reference)

The previous round fixed the hardware-impossibility bugs in migration/
reconciliation/salvage (capacity, one-open-file, unrecognizable scratch).
A nineteenth pass found four issues in how the surrounding pieces of the
*same* redesign interact — none inside any single branch's own logic, all
at the seams between branches, the marker, and the RAM/build-matrix
consequences of choices made across several rounds — plus four smaller
gaps. Confirmed by rereading the plan's own current text and the cited
source, not taken on the critique's word alone:

1. **The marker precondition and the contacts/channels destination-wins
   policy cannot both converge, and this is a reachable state, not a
   hypothetical.** The marker precondition (added two rounds back)
   invalidates the fast path on *any* boot where a primary legacy file
   exists; branch 1's own wording (unchanged since much earlier) called a
   leftover source next to an already-valid destination "harmless" and
   said it "doesn't need to be deleted eagerly." A device that reaches
   exactly that state — normal after a downgrade/re-upgrade, or after
   power loss between a successful destination `rename()` and source
   cleanup on the ordinary migration path — re-runs full per-store
   resolution on *every boot forever*, since nothing in the previous
   design was ever going to remove the source that keeps triggering the
   precondition check.
2. **A static ≈18 KiB table, chosen last round specifically to avoid a
   stack-overflow risk, was never checked against the RAM budgets of the
   other builds it now permanently occupies.** Migration hardening is
   shared and not gated by `ENABLE_MESSAGE_HISTORY`, so the static
   allocation lands in BSS on every `NRF52_PLATFORM`/`STM32_PLATFORM`
   `ExtraFS`/QSPI variant that compiles this branch — this variant's 256
   KiB nRF52840 budget clearly absorbs it, but the plan's existing
   "representative build" check only confirms the code *links*, which
   says nothing about whether 18 KiB of permanent static RAM is
   affordable on every other such variant.
3. **Branch 2's capacity formula, added last round to fix a different
   bug, was itself dimensionally wrong.** It compared
   `existing_destination_size + expected_temp_size` against `ExtraFS`'s
   free space — but free space already excludes the destination's
   occupied blocks, so adding its size to the requirement double-counts
   it, making the check needlessly strict and driving transactions into
   the destructive delete-first path even when plain coexistence would
   have fit.
4. **Branch 2's "delete the invalid destination, the source is the
   durable fallback" reasoning, also added last round, never validated
   the source before trusting it that much.** A stale, truncated, or
   partially-written primary source would let this step discard the
   destination's salvageable records for something equally
   untrustworthy, or fail after the destination is already gone.

**Fix**: contacts/channels branch 1 now removes a confirmed-redundant
primary source in the same boot its destination is validated, matching
the cleanup discipline `adv_blobs` reconciliation already had — this is
what actually lets the marker converge, since the precondition check's
own "any primary legacy file invalidates the fast path" rule needed a
policy that eventually stops leaving one lying around, not a smarter
precondition check. Made every source-removal step's `remove()` failure
observable rather than silently assumed successful, distinguishing
"valid, cleanup pending" from "done" so a failed removal doesn't block
message-history availability but does keep retrying. Reframed the static
table's shared-scope rollout as a per-variant RAM-budget gate rather than
an automatic inheritance of "portable scope," extending the existing
representative-build check to also collect RAM maps, not just confirm
linking succeeds — and added an explicit reentrancy invariant (owned by
`DataStore::begin()`'s single-threaded boot path) alongside it. Replaced
branch 2's capacity formula with one correctly-dimensioned
`hasCapacityFor()` helper, reused by every capacity gate in this design
(`saveChannels()`, branch 2, `adv_blobs` reconciliation, salvage) instead
of each site inventing its own arithmetic. Required source validation
(the same structural-plus-semantic validator already used elsewhere)
before branch 2 deletes an invalid destination in the source's favor,
with an explicit fail-closed-and-retain-both outcome when the source
doesn't validate either — a real, stated data-loss-avoidance tradeoff
rather than an unstated assumption. Also fixed four smaller gaps: fully
specified the channel-record semantic validator (`name[32]` `NUL`
-termination, with an empty name explicitly valid as an empty-slot
marker) instead of deferring it to implementation; and corrected the
top-level "Feature gating" section's promise, which claimed every
non-`ENABLE_MESSAGE_HISTORY` variant is completely unaffected while this
plan's own shared-hardening decisions (elsewhere in the same document)
already say otherwise for `saveChannels()`, migration, CRC32, and
`getBlobByKey()` — the two categories are now stated separately instead
of contradicting each other.

## Changes from this critique round (twentieth round, for reference)

The previous round fixed the marker-convergence, source-validation,
capacity-formula, and channel-validator gaps between branches. A
twentieth pass found that one of those very fixes — the semantic
validator — was still wired into only two of the four places it needed
to be, plus two implementation-detail gaps in supporting primitives this
plan had specified only loosely. Confirmed by tracing actual read paths
and rereading the cited source, not taken on the critique's word alone:

1. **The semantic validator existed but was never applied on the trusted
   fast path — the one place it mattered most.** Branch 1 (this design's
   "if the destination looks right, trust it and stop" rule) and the
   marker precondition's per-boot recheck both still only repeated the
   O(1) size/count structural check from before the validator existed;
   only salvage and branch 2's source check actually called it. Tracing
   the real consequence: `DataStore::loadContacts()`
   (`DataStore.cpp:281-307`) loads a persisted `out_path_len` with no
   bound check, and `BaseChatMesh::sendAckTo()` (`BaseChatMesh.cpp:41-54`)
   passes that value straight to `sendDirect()` against a fixed 64-byte
   buffer — a real out-of-bounds read on an existing code path, not
   theoretical corruption, and one this design's own "trusted" branch was
   leaving completely undefended. The previous round's own
   "semantically-invalid-but-structurally-valid salvage rejection"
   fixture was consequently unreachable, since branch 1 declared such a
   file valid before it ever got near salvage.
2. **The capacity helper specified last round (`getStorageUsedKb()`
   /`getStorageTotalKb()`-style) inherits a real bug in the function it
   was modeled on.** Confirmed directly: `_getLfsUsedBlockCount()`
   (`DataStore.cpp:92-100`) returns `0` when `lfs_traverse()` fails, and
   the caller reports that as zero blocks *used* — an indeterminate
   filesystem silently reads as maximally free, the opposite of what a
   destructive migration/salvage gate needs. Separately, those two
   methods are hardcoded to `_getContactsChannelsFS()` (`ExtraFS`) and
   cannot measure `_fs` at all, contradicting the previous round's own
   "query against `_fs`" phrasing for the salvage capacity check.
3. **The 18 KiB static table's "per-variant gate," as specified last
   round, gated nothing enforceable.** It asked for RAM maps of whichever
   variants happened to get *tested*, with no numeric threshold and no
   consequence for the dozens of variants (35 confirmed extending
   `nrf52_base`, which unconditionally sets `EXTRAFS=1`) that don't get
   tested before this shared source change reaches them anyway.

**Fix**: unified branch 1 and the marker precondition's structural check
with the semantic scan into one destination validator per store type —
this makes the marker precondition's per-boot check a real read-only
scan instead of O(1), an accepted cost given it's still categorically
cheaper than migrate/reconcile/salvage and is the only way to actually
close the `sendDirect()` gap. Replaced the capacity helper with a
tri-state `checkCapacity()` (`FITS`/`NO_SPACE`/`IO_ERROR`) computed
directly from each filesystem's own `lfs_config` rather than the lossy,
`ExtraFS`-only public KiB API, with every caller required to fail closed
on `IO_ERROR`. Replaced the unenforceable "per-variant gate" with an
actual allow-list flag (`ENABLE_ADVERT_RECONCILIATION`, starting with
only this variant) — the static table simply isn't compiled for any
other variant until it's individually reviewed and added, an explicit,
enforced scope reduction rather than a hopeful gate. Also formalized the
"valid, cleanup pending" result from two rounds back into an explicit
`StoreResolution{destination_usable, cleanup_pending, error}` contract
(design correction #1), and corrected an internal contradiction found
while doing so — an earlier draft claimed a failed source removal could
be retried "without re-running the full structural validation," which
directly contradicted this same design's own rule that the marker
precondition always revalidates every boot regardless.

## Changes from this critique round (twenty-first round, for reference)

Twenty rounds have now progressively hardened `DataStore`'s migration,
reconciliation, and salvage paths. A twenty-first pass stepped back to
the *other* two write paths this plan's own "shared, portable-scope
hardening" pattern had never been applied to — the sync-delivery
transport handoff, and `saveContacts()` — and found the exact same class
of bug already fixed twice elsewhere in this document, still present in
both. Confirmed by tracing real call paths and rereading the actual
source, not assumed from the critique text:

1. **`clearPendingSync()`/`popOfflineQueue()` were called after
   `writeFrame()`, not after confirming `writeFrame()` succeeded.**
   `BaseSerialInterface::writeFrame()` returns `size_t`
   (`BaseSerialInterface.h:19`), and `SerialBLEInterface::writeFrame()`
   concretely returns `0` on a disconnected link or a full send queue
   (`SerialBLEInterface.cpp:276-295`) — neither rare nor hypothetical.
   This design already carefully engineered `clearPendingSync()`'s own
   failure policy (accept possible duplicate delivery, never possible
   loss) but never checked the transport call that has to succeed
   *before* that policy even becomes relevant — clearing the flag on a
   frame that was never actually queued to the transport is outright,
   unrecoverable loss, not the weaker duplicate-delivery risk this design
   already knowingly accepts.
2. **`saveContacts()` has `saveChannels()`'s exact pre-fix bug**:
   `openWrite()` deletes the canonical file before writing
   (`DataStore.cpp:34-37`), the write loop ignores `write()`'s return
   value except to abandon the file partway on failure, the method
   returns `void`, and `MyMesh::loop()` clears `dirty_contacts_expiry`
   unconditionally regardless of outcome (`MyMesh.cpp:2226-2229`). This
   predates this plan and isn't new, but this plan's own capacity
   pressure on `ExtraFS` (preallocating a message-history file, tightening
   an already-established near-capacity partition) makes hitting it more
   likely, not less — leaving it unaddressed while hardening
   `saveChannels()` right next to it treated the two as unrelated when
   they're the same bug in sibling code.
3. **The migration-hardening rewrite, careful about three stores, missed
   two files in the same function it was rewriting.** `/_main.id` and
   `/new_prefs` migrate in the opposite direction inside
   `migrateToSecondaryFS()` (`DataStore.cpp:472-503`) with the identical
   delete-first/unverified-copy/unconditional-source-removal pattern
   already fixed for the other three stores, plus a second unconditional
   removal in the same trailing cleanup block this plan's redesign
   already strips of that role for everything else. Identity is at least
   as valuable as any store this plan already protects.

**Fix**: required `_serial->writeFrame(frame, frame_len) == frame_len`
before any `clearPendingSync()`/queue-pop, on all three delivery paths;
split the RAM-queue's pop-first API into `peekOfflineQueue()`/
`popOfflineQueue()` so a failed write never discards a frame with no
flash-backed fallback; and documented the sync handler's two independent
outcomes (found vs. transport-accepted) as an explicit result contract.
Gave `saveContacts()` the identical temp-write/verify/atomic-rename
hardening `saveChannels()` already has, gated by `checkCapacity()`, with
an explicit stated product behavior (preserve the old table, reject/defer
the update) for the case a rewrite genuinely can't fit rather than ever
falling back to silent canonical deletion. Extended the same
source-to-temp-verify-atomic-rename-then-checked-source-removal pattern
to `/_main.id`/`/new_prefs`. Also pinned two previously-vague numbers to
concrete values: `checkCapacity()`'s safety margin is now exactly one
block (not "at least one," which didn't actually tell a boundary test
what to construct against), and `ENABLE_ADVERT_RECONCILIATION`'s
RAM-acceptance threshold is now 32 KiB of measured free headroom on real
hardware, with native/host builds explicitly excluded from counting as
evidence toward it.

## Changes from this critique round (twenty-second round, for reference)

The previous round closed three real, confirmed pre-existing bugs — the
sync handler's missing transport-acceptance check, `saveContacts()`'s
destructive rewrite, and the omitted `/_main.id`/`/new_prefs` migration
branches. A twenty-second pass found that two of those three fixes
introduced their own new problems while closing the original gap, and
the third (`writeFrame()`) wasn't yet a trustworthy contract on the
platform it needed to be checked on. Confirmed by rereading the fixes'
own mechanical text against their own test lists, and against the
platform source directly — the same discipline that caught the previous
round's bugs in the first place, now turned on that round's own output:

1. **The `/_main.id`/`/new_prefs` fix contradicted itself.** Its
   mechanical steps specified unconditional source-wins (any `ExtraFS`
   source atomically overwrites an existing primary destination); its own
   test list specified destination-wins for the same case
   ("source-present/destination-already-valid... trusted, source
   removed"). With source and destination both valid but different, only
   one of these can be correct, and the fix never said which. Separately,
   "verify by content" only ever proved the copy matched the source
   exactly — never that the source was a legitimate identity/preferences
   file to begin with, the identical source-validation gap already closed
   for contacts/channels rounds ago, now reopened on more critical data.
2. **The `saveContacts()` retry fix could not make progress and could
   become a hot loop.** "Leave `dirty_contacts_expiry` set and retry"
   sounds correct but isn't, once `MyMesh::loop()`'s actual condition is
   reread: `millisHasNowPassed()` stays true forever past its deadline
   unless the value is reassigned to something new, so an unresolved
   failure would call `saveContacts()` — and its `checkCapacity()` probe
   — on every single `loop()` iteration, and `hasPendingWork()` would stay
   true for as long as that unresolved state persisted, a real cost on a
   project whose stated top priority is low power. The fix also claimed
   retrying "after history eviction runs" would help; this design's own
   message-history file is preallocated once and ring-evicted in place,
   so eviction frees zero `ExtraFS` blocks — that claim was simply wrong.
3. **`writeFrame() == frame_len` isn't yet a valid transport-acceptance
   contract for USB.** `SerialBLEInterface::writeFrame()` has the
   required all-or-zero behavior, but `ArduinoSerialInterface::
   writeFrame()` discards its 3-byte framing-header write's return value
   and reports success based on the payload write alone — it can return
   the full length while the header was short or missing. Separately, the
   previous round's "send a retryable error response" instruction for a
   rejected `writeFrame()` doesn't hold up against BLE queue saturation:
   attempting a second `writeFrame()` for the error response, through the
   same full queue, is likely to fail identically.

**Fix**: replaced the `/_main.id`/`/new_prefs` policy with one explicit
rule per source/destination-validity combination, matching contacts/
channels' already-established destination-wins policy for the
both-valid case rather than introducing a second, different rule, backed
by real validators — `LocalIdentity::readFrom()`'s existing exact-length
check plus a new `isSelfConsistent()` wrapper around the already-existing
`validatePrivateKey()` cryptographic check, and an exact-length-plus
-full-read check for `/new_prefs` (which had neither, confirmed by
reading `loadPrefsInt()` directly) — with an explicit fail-closed,
retain-both outcome, and no silent identity regeneration, when neither
copy validates. Replaced `saveContacts()`'s boolean result with a
tri-state `SAVED`/`IO_ERROR`/`NO_SPACE` contract, fixed the retry to
always re-arm a fresh future deadline instead of leaving a stale elapsed
one, split a `NO_SPACE`-specific flag out of `hasPendingWork()`'s busy
signal so a persistent, unresolvable capacity failure doesn't block idle
behavior, and removed the false "eviction frees space" claim in favor of
stating plainly that only contact deletion or a long bounded backoff can
make a failed rewrite fit again. Hardened `ArduinoSerialInterface::
writeFrame()` at the source to check both writes with a bounded retry,
and split the sync handler's failure response into two distinct cases:
silence for a `writeFrame()`-rejected data frame (transport presumed
saturated), an explicit error response only for the separate,
transport-healthy storage-scan `ERROR` case.

## Changes from this critique round (twenty-third round, for reference)

The previous round closed the source-of-truth contradiction, contact
-retry hot loop, and transport-response conflation. A twenty-third pass
found that the *replacement* validators and recovery mechanisms
introduced to close those gaps didn't actually do what their names
claimed, in three separate places — the pattern of this loop finding new
bugs in its own immediately-prior fixes, continuing. Confirmed by
rereading the fix's own code sketches against the actual source, and by
directly computing values the previous round only gestured at:

1. **`isSelfConsistent()` didn't check self-consistency.**
   `validatePrivateKey()` validates that a private key is well-formed on
   its own terms (via an internal ECDH round-trip against a hardcoded
   test keypair) but never touches the file's separately-stored public
   key at all — a file pairing a valid private key with an unrelated
   public key passed the wrapper anyway. Separately, `readFrom()` checks
   that 96 bytes are *readable*, never that the file *is* 96 bytes — the
   "exact length" claim wasn't backed by an actual size check anywhere.
2. **The "fail closed" migration policy was undone two lines into
   startup.** `MyMesh::begin()` treats any `loadMainIdentity()` failure —
   genuinely absent or confirmed corrupt, no distinction possible from a
   `bool` — as grounds to silently generate and save a new identity.
   Migration retaining both files "unresolved" changes nothing once this
   runs moments later. The same round also surfaced `IdentityStore::
   save()`'s own pre-existing bug: delete-canonical-first, then return
   `true` regardless of whether the write itself succeeded — the same
   class of bug already fixed for `saveChannels()`/`saveContacts()`, but
   on the live identity-save path used by both fresh generation and
   `CMD_IMPORT_PRIVATE_KEY`.
3. **An exact-current-length check for `/new_prefs` rejects real,
   legitimate older files.** This file's own write function documents,
   in its own inline offset comments, a field-by-field growth history at
   the same path — an exact-length check would misclassify a valid older
   -firmware file as corrupt, exactly backwards for a *reverse
   -compatibility* migration whose entire purpose is handling files from
   before this feature existed. (This round's own verification pass
   found a related, smaller finding while confirming the current length:
   a straightforward field-by-field size sum doesn't land on the same
   cumulative offset as the source's own inline comments — surfaced,
   not resolved, since settling it needs a real compile-time check, not
   more paper arithmetic.)
4. **The USB `PARTIAL_FATAL` case was named as a risk and then handled
   identically to a case it isn't.** The previous round's bounded-retry
   fix explicitly acknowledged that a timeout can leave partial frame
   bytes on the wire, but the sync handler's mechanical rule treated any
   short/zero `writeFrame()` return the same way — safe to requeue and
   retry — which only holds for BLE's genuine all-or-zero rejection. A
   stale sentence elsewhere in the same section still said "respond with
   a retryable error" even after the rest of the document had already
   moved to "send nothing."

**Fix**: rewrote `isSelfConsistent()` to derive the public key from the
loaded private key and `memcmp()` it against the file's stored public
key (in addition to, not instead of, the existing private-key-well
-formedness check), and added an explicit file-size check ahead of
`readFrom()`. Replaced `loadMainIdentity()`'s `bool` with an
`IdentityLoadResult{ABSENT, VALID, INVALID, IO_ERROR}` propagated through
`MyMesh::begin()`, which now regenerates only for confirmed `ABSENT` and
enters an explicit rescue/error state — never a silent identity change —
for `INVALID`/`IO_ERROR`. Hardened `IdentityStore::save()` with the same
temp-write/verify/atomic-rename discipline used everywhere else in this
design. Replaced the single-length `/new_prefs` check with a
compatibility table of every historically-valid length, decoded by one
shared decoder used by both the migration validator and the ordinary
`loadPrefsInt()` boot path, defaulting absent tail fields and
self-upgrading the file to the current length after a successful load —
with the exact legacy lengths deliberately left to a real implementation
-time compile-time check rather than asserted from arithmetic this round
found reason to distrust. Split USB write outcomes into
`REJECTED_WITH_ZERO_BYTES` and `PARTIAL_FATAL`, and gave the receiver's
state machine a small idle-timeout reset so a sender-side wait after
`PARTIAL_FATAL` can reliably resync before the next frame — closing the
gap between what the fix claimed and what its own required test could
actually prove. Also pinned `CONTACTS_NO_SPACE_RETRY_DELAY` to a concrete
300000 ms rather than "an example, confirmed at implementation time,"
and stated explicitly where `dirty_contacts_no_space` is cleared.

## Changes from this critique round (twenty-fourth round, for reference)

The previous round closed the keypair-validation, identity-load
-classification, and clean-rejection/partial-write conceptual gaps. A
twenty-fourth pass found that all three fixes were specified at the
*unit* level without being wired into the *system* they needed to change
— a boot flow, a shared decoder, and a receiving endpoint, respectively
— leaving each fix logically correct in isolation but incomplete in
context. Confirmed by rereading the actual boot sequence, the actual
byte-direction of each transport method, and the actual `savePrefs()`
call sites, not assumed from the previous round's own text:

1. **The identity rescue state had no control-flow answer, and getting
   it wrong breaks the fix in either direction.** `main.cpp`'s setup
   order runs identity loading (inside `the_mesh.begin()`) *before* the
   serial/BLE interface comes up. Blocking inside `begin()` on an invalid
   identity would make the recovery command itself unreachable; simply
   returning and continuing would let the main loop run with an
   unconfirmed identity unless every transmit/advert path were
   individually gated. "Enters a rescue state" named a requirement
   without choosing either behavior.
2. **The `/new_prefs` compatibility table was still empty**, and the
   active-body wording in one place hadn't caught up to the compatibility
   -table design two rounds after it was decided — an implementer reading
   only the implementation-order section would still see "exact-length
   check." Separately: `DataStore::savePrefs()`, the *ordinary* save
   path, has the identical delete-first/unverified-write/no-result bug
   already fixed for every sibling save path in this design — meaning the
   self-upgrade rewrite this design's own decoder relies on isn't safe
   yet, and any ordinary preference change afterward could recreate a
   file the new decoder correctly rejects.
3. **The USB resync fix reset a parser that was never desynchronized.**
   `writeFrame()` sends device-to-host bytes; the receiver of a
   `PARTIAL_FATAL` write is the companion app, code outside this
   repository entirely. Resetting `checkRecvFrame()` — the device's own
   *inbound*, host-to-device parser — does nothing for the actual
   receiving endpoint. Separately, `WriteOutcome` as `writeFrame()`'s new
   return type would force a signature change across every transport
   implementation in every companion-radio variant, none of which this
   plan has audited.

**Fix**: gave `MyMesh::begin()` a mechanical `MyMeshBeginResult`, with
`main.cpp` bringing up the serial/BLE interface unconditionally so
`CMD_IMPORT_PRIVATE_KEY` stays reachable either way, a single dispatch
-level command allow-list during recovery, the mesh tick itself skipped
while recovering, and a reboot (not a hot-swap) as the only transition
back to normal operation — also wiring up `enterCLIRescue()`, an
existing, already-implemented rescue mechanism confirmed to have no
caller anywhere in the codebase until now. Committed to a concrete,
bounded git-archaeology procedure for the `/new_prefs` legacy-length
table (confirmed over 30 real historical field-addition commits exist)
rather than asserting specific byte counts this document couldn't fully
stand behind, and extended the hardening pass to `savePrefs()` itself
plus every one of its call sites. Replaced the `checkRecvFrame()` reset
with the one recovery signal firmware can produce without depending on
unverifiable assumptions about the companion app's own code — a genuine
USB disconnect/reconnect via the existing `disable()`/`enable()`
primitives — and added `writeFrameChecked()` as a new virtual with a
safe default mapping, leaving `writeFrame()`'s existing signature and
every untouched transport/variant unchanged.

## Changes from this critique round (twenty-fifth round, for reference)

The previous round wired three fixes into their surrounding systems —
a boot flow, a receiving endpoint, a shared decoder. A twenty-fifth pass
found that each wiring attempt used a mechanism that doesn't actually do
what it was assumed to do, confirmed by rereading the exact code each fix
depended on rather than trusting the previous round's own description of
it:

1. **Recovery mode's two parsers aren't both-running — they're
   mutually exclusive, and the CLI one carries a destructive command
   that writes the very unconfirmed identity recovery mode exists to
   protect.** `MyMesh::loop()` is `if (_cli_rescue) {...} else {...}`,
   not both; calling `enterCLIRescue()` alongside `checkSerialInterface()`
   makes the latter stop running entirely, taking `CMD_IMPORT_PRIVATE_KEY`
   down with it. `checkCLIRescueCmd()`'s existing `rebuild` command calls
   `saveMainIdentity(self_id)` with the exact unconfirmed `self_id`
   recovery mode exists because of.
2. **`disable()`/`enable()` never touched the USB connection at all.**
   Both methods are pure firmware-internal state (`_isEnabled`, the
   device's own inbound parser state) — no `_serial` interaction, no
   peripheral reset, nothing the host or companion app could ever
   observe. The `PARTIAL_FATAL` recovery this was supposed to provide
   still didn't reach any real endpoint, compounding rather than fixing
   the previous round's already-identified "wrong parser" bug.
3. **The `/new_prefs` compatibility table was still unmaterialized, and
   the "137 bytes" current-length figure both this document and the
   critique itself had been repeating was simply wrong** — traced this
   round to a genuine stale-comment bug in `DataStore.cpp` itself
   (`gps_interval`, a 4-byte `uint32_t`, has its *following* field's
   offset comment incremented by only 1, not 4 — every comment past that
   point is off by 3). The correct current length, derived directly from
   field types and write order rather than the comments, is 140 bytes.

**Fix**: chose one recovery parser per physical build environment, based
on which one this variant's own two build environments actually use for
the companion protocol (`_ble`: BLE plus a new, narrow recovery-only CLI
command set — not the unrestricted existing one; `_usb`: companion
protocol exclusively, no CLI rescue during recovery, since both would
share one physical stream) and added the previously-unspecified
`ABSENT`-generation-save-failure transition. Replaced the non-functional
`disable()`/`enable()` "reconnect" with the one recovery mechanism that
doesn't depend on unverifiable assumptions about the companion app's
own code: never abandon a partially-started USB frame at all, backed
only by the hardware watchdog as an absolute last resort — this
structurally eliminates `PARTIAL_FATAL` as a reachable outcome for the
real USB transport rather than trying to recover from it after the fact.
Also tightened `BaseSerialInterface::writeFrameChecked()`'s default
mapping to treat anything but an exact-length return as `PARTIAL_FATAL`,
not an optimistic `REJECTED_WITH_ZERO_BYTES`. Corrected the `/new_prefs`
current length to 140 bytes and materialized five real compatibility
-table entries derived directly from the corrected field layout, with the
remaining older boundaries left to the already-committed git-archaeology
procedure rather than asserted without equal confidence. Required
`savePrefs()` callers to snapshot-persist-then-apply-side-effects and
roll back on failure — both, not either, correcting a round-old fix that
left "report the error" and "keep the RAM mutation live" as accepted
alternatives to each other.

## Changes from this critique round (twenty-sixth round, for reference)

The previous round corrected three mechanisms that turned out, on
inspection, to rest on assumptions about this codebase's actual
behavior. A twenty-sixth pass found the same pattern one level deeper:
each corrected mechanism itself depended on a premise — pure append-only
preference growth, an already-configured hardware watchdog, an adequate
CLI buffer — that direct verification disproved. Confirmed by `git show`
on the exact historical commits, a repository-wide search for watchdog
configuration, and computing the recovery command's actual required
buffer size:

1. **The preference format is not append-only, and the previous round's
   table decoded a real historical file incorrectly as a result.**
   `git show 00566741` confirms `autoadd_max_hops` was inserted *before*
   the pre-existing `rx_boosted_gain` field in the write order, not
   appended after it — a genuine reordering this exact file's history
   contains, not a hypothetical one. A prefix-based decoder reading a
   real 92-byte legacy file would silently misread its `rx_boosted_gain`
   byte as `autoadd_max_hops`, corrupting the RX gain setting on load —
   a semantic data-corruption bug on real files, not a missing table row.
2. **The USB "watchdog as backstop" design assumed infrastructure that
   doesn't exist.** A repository-wide search for watchdog-related code
   finds an app-level BLE-advertising check and a reset-*cause* reporter,
   neither a configured, armed, fed hardware watchdog. As specified, a
   genuinely stuck USB write would hang the main loop indefinitely, with
   nothing ever forcing the promised recovery reboot.
3. **The recovery CLI's `import` command cannot fit in the buffer it was
   specified to reuse.** `"import " + 128 hex chars + terminator` needs
   at least 137 bytes; `cli_command` is declared `char[80]`
   (`MyMesh.h:222`). Every import attempt would have been silently
   truncated before validation, making the just-designed BLE recovery
   avenue mechanically unusable.

**Fix**: replaced the length-only preference compatibility table with
per-layout field maps derived directly from the commits that changed the
write order (verified via `git show`, not commit titles or lengths
alone), with the 92-and-93-byte entries now correctly decoding
`rx_boosted_gain` and `autoadd_max_hops` at their true, historically
-accurate offsets. Replaced the unconfigured-watchdog dependency with a
layered mechanism built from primitives confirmed to actually exist in
this codebase: a preflight `Stream::availableForWrite()` capacity check
before writing any byte (converting the large majority of real
backpressure into a clean, atomic rejection before commitment), a short
bounded retry for the narrow remaining race, and a direct, unconditional
software reset — not a watchdog — as the final fallback, needing no
prior configuration or ongoing feed logic anywhere else in the firmware.
Gave the recovery CLI's `import` command its own appropriately-sized
buffer with exact-length/hex validation, atomic overflow rejection
(discard the whole line, never truncate-and-parse a partial key), post
-use wiping, one shared validate/persist/report helper for both the
binary and CLI import paths, and a pinned persist-then-flush-confirmed
-then-reboot response ordering so a successful import's acknowledgment
can't be discarded by an immediate reset.

## Changes from this critique round (twenty-seventh round, for reference)

The previous round replaced a nonexistent watchdog dependency with a
preflight-check-plus-reset mechanism and fixed the recovery CLI's
buffer. A twenty-seventh pass found the single largest remaining gap in
this whole design: `SerialBLEInterface`'s `writeFrame()` — the primitive
every "transport accepted" decision in this design has been built
on since round twenty-one — only proves a frame was copied into a RAM
queue, not that it was ever transmitted. Confirmed by rereading
`SerialBLEInterface.cpp:276-331` end to end, not assumed from the
function's return-value contract alone:

1. **`writeFrame()`'s `len` return means "enqueued," and the actual
   transmission attempt — with its own, already-present silent-loss
   path — happens later, in a different function call this design never
   checked.** `checkRecvFrame()`'s queue-drain logic, run on a
   *subsequent* call, is where `bleuart.write()` actually executes; a
   positive-but-short result there is logged as "corrupted" and the
   frame is **dropped without retry**, already true of this shipping
   code before this plan touched anything. Every round since twenty-one
   treated `ACCEPTED` (from the enqueue step) as the point to clear
   `PENDING_SYNC` and pop the RAM queue — meaning a frame that later hit
   this exact drop path had already had its only durable trace erased,
   reproducing the precise loss this feature exists to prevent, from
   inside this feature's own transport layer.
2. **The recovery-response flush check measured the wrong thing.**
   `isWriteBusy()` is a queue-depth congestion hint (true only past 2/3
   full), not a per-frame completion signal — a single queued response
   leaves it `false` immediately regardless of whether anything has
   transmitted. A blocking wait for it inside the command handler also
   risked deadlock, since the queue only drains as a side effect of
   calling the very function the wait would be blocking.
3. **Part E and the numbered implementation step still described the
   superseded watchdog/open-ended-retry design and called BLE's checked
   -write override "trivial,"** both stale relative to the corrected
   Part C contract — an implementer following either section literally
   would have rebuilt the mechanism this round's own main body already
   replaced.

**Fix**: split BLE's write contract into two events — `writeFrameChecked()`
now reports `QUEUED` (not `ACCEPTED`) on successful enqueue, and a new
`pollSendCompletion()` reports the actual outcome (`SENT_FULL`,
`DROPPED_DISCONNECTED`, or the previously-silent `DROPPED_PARTIAL`, now
labeled rather than discarded unlabeled) once `checkRecvFrame()`'s
existing drain logic resolves it. The sync handler defers every
clear/pop until that real completion, on all three delivery paths, and
a confirmed `DROPPED_PARTIAL` forces a BLE disconnect before any further
frame — a genuine, peer-visible resync signal BLE's connection-oriented
semantics actually support, unlike USB's discredited no-op equivalent.
Applied the identical completion-token mechanism to the identity
-recovery acknowledgment, replacing the `isWriteBusy()`/fixed-delay
check with a non-blocking poll-and-reboot-on-completion, with an
explicit, tested, log-visible degraded path if completion never arrives.
Rewrote Part E's test list and implementation step 13 to match the
actual current Part C contract end to end, and added the zero-total
-byte-vs-positive-partial distinction for USB's post-preflight write
result, plus a same-length-revision check to the preference-format
archaeology procedure.

## Changes from this critique round (twenty-eighth round, for reference)

The previous round correctly diagnosed that BLE enqueue and transport
completion needed to be modeled as separate events. A twenty-eighth pass
found that the concrete API introduced to do that couldn't actually be
implemented, and that even a working version of it would still lose data
under realistic concurrent activity — three separate, compounding gaps
in what was otherwise the right idea:

1. **The completion API had no way to correlate an enqueue with its
   later completion.** `writeFrameChecked(const uint8_t*, size_t)` had
   nowhere to receive or return a token, so `SerialBLEInterface` couldn't
   populate the correlation array the prose described it maintaining, and
   the design fell back to keying completions off message-history
   `record_id`s — which are `0` for every RAM-only live message, making
   concurrent live sends indistinguishable from each other. The
   documented `WriteOutcome` enum also didn't contain `QUEUED`, the value
   the BLE override was specified to return — this would not compile.
2. **An unpopped `offline_queue` head had no protection while its BLE
   completion was pending.** A second `CMD_SYNC_NEXT_MESSAGE` before
   completion would re-peek the same still-present head and enqueue it
   twice; `addToOfflineQueue()`'s own existing eviction logic could shift
   or delete the in-flight entry out from under its own pending
   completion. Neither case was guarded against.
3. **A single "most recently resolved" completion slot cannot represent
   a bulk disconnect.** `SerialBLEInterface`'s queue holds up to
   `FRAME_QUEUE_SIZE` (12) frames, and its existing disconnect path
   clears all of them in one operation; a one-result-at-a-time design
   can report at most one of up to twelve dropped completions, leaving
   the rest — potentially including whatever the in-flight holder or the
   recovery-acknowledgment timeout was actually waiting on — stuck with
   no completion ever arriving.

**Fix**: gave `writeFrameChecked()` a real `SendResult{WriteOutcome,
SendToken}` return type with `QUEUED` added to the enum, moved
correlation entirely onto transport-generated tokens (not persistence
ids, which have a different lifetime — `MyMesh` now owns its own small
token-to-action table, keeping the transport layer free of any
message-history knowledge). Added a dedicated `_inflight_sync` holder
that moves a RAM-queue frame out of `offline_queue` at the moment its
enqueue is confirmed, not at the moment completion resolves, making
sync delivery genuinely single-flight and immune to both duplicate
re-peeking and eviction-during-flight. Replaced the single completion
slot with a bounded FIFO sized to `FRAME_QUEUE_SIZE`, with disconnect
now pushing one completion per dropped token instead of a bare queue
-length reset, so a bulk drop can no longer silently lose all but one
outcome. Also replaced Part E's remaining stale USB test paragraph
(still naming `writeFrame()` and describing a "subsequent frame after
failure" case the current reset-and-never-return contract cannot
produce) with the three exact cases the actual design produces, and
added an explicit resolution rule for the preference-table
same-length-ambiguity case design correction already flagged but hadn't
yet specified what to do about.

## Changes from this critique round (twenty-ninth round, for reference)

The previous round made the BLE completion design mechanically
expressible — a real token, a real FIFO, a real single-flight holder. A
twenty-ninth pass found that each of those three mechanisms had a
lifecycle detail wrong under realistic concurrent activity, plus one
place where the design was reused across two transports that don't
actually share the same guarantees. Confirmed against this design's own
already-established rules and against the exact shipping functions
involved, not assumed correct because the shape looked right:

1. **The completion FIFO, sized to `FRAME_QUEUE_SIZE`, was not actually
   overflow-proof.** `shiftSendQueueLeft()` frees a `send_queue` slot the
   moment a send resolves, independent of whether `MyMesh` has polled
   that completion yet — so a resolved-but-unpolled completion can sit
   in the FIFO while its freed slot is refilled by a new enqueue,
   letting `send_queue_len + completion_fifo_len` exceed 12, the exact
   count the FIFO was sized to.
2. **The in-flight holder's drop recovery assumed guarantees this design
   doesn't actually make.** For a flash-backed record, discarding the
   holder and assuming the record survives ignores this design's own
   eviction policy, which explicitly allows evicting a still-pending
   visible record as its last resort. For a RAM-only frame, "restore to
   `offline_queue`" assumed a free slot that incoming traffic during the
   send might have already consumed.
3. **The recovery CLI's acknowledgment was described as sharing the BLE
   completion-token mechanism, but it runs entirely outside
   `SerialBLEInterface`** — over the same raw `Serial` object
   `checkCLIRescueCmd()` already writes to directly, with no token, no
   send queue, and no completion FIFO to report against.

**Fix**: made completion-FIFO admission reserve its own capacity —
`send_queue_len + completion_fifo_len >= FRAME_QUEUE_SIZE` now gates new
enqueues, not `send_queue_len` alone, closing the counting gap
structurally rather than by assumption. Replaced the holder's
record-id-dependent discard-and-hope logic with a three-state
`FREE`/`PENDING`/`NEEDS_RETRY` model that always retries directly from
the holder's own captured frame bytes on any drop, for every producer
(RAM-queue and flash-scan alike) — never re-deriving from `offline_queue`
or flash, which this round's own eviction-policy review showed cannot be
assumed to still hold the record. Split the identity-recovery
acknowledgment into two genuinely different-strength paths: the binary
route keeps the token/`SENT_FULL` mechanism; the CLI route uses a
checked write plus `Serial.flush()` explicitly labeled best-effort, since
`flush()` on this platform's TinyUSB CDC stack only initiates a local
FIFO flush and proves nothing about host receipt. Also pinned the exact
wire response for an unresolved second sync pull to silence (never
`RESP_CODE_NO_MORE_MESSAGES`, which would falsely claim the backlog is
drained), replacing the previous round's ambiguous "as if nothing new is
available" phrasing that could have been read either way.

## Changes from this critique round (thirtieth round, for reference)

The previous round closed the asynchronous holder, completion-capacity,
CLI response, and second-pull gaps from round twenty-eight. A thirtieth
pass found that the completion-capacity fix itself was incomplete
against a second, pre-existing enqueue path, that this document
contradicted its own stated `/new_prefs` failure policy, that ordinary
boot had no way to observe a preference-load failure at all, and that
three previously-flagged timing constants were still unpinned prose
rather than concrete values. Confirmed against the actual source (call
-site counts, exact function signatures, the exact boot sequence) and
against this document's own earlier, more specific policy statements,
not re-derived from restating the design in the abstract:

1. **The combined BLE capacity invariant covered `writeFrameChecked()`
   but not the pre-existing `writeFrame()` virtual**, confirmed as the
   dominant enqueue path (54 call sites in `MyMesh.cpp`, none migrated to
   the checked API). `writeFrame()` still ran its own original
   `send_queue_len >= FRAME_QUEUE_SIZE` check, generated no token, and
   could silently bypass the combined-capacity rule the previous round
   declared structurally impossible to violate.
2. **The `/new_prefs` same-length-ambiguity fallback contradicted this
   document's own `/new_prefs` migration policy.** The compatibility
   section sent an unresolved ambiguity through the contacts/channels
   -style verified-empty-reinit path; the migration section, established
   several rounds earlier, requires `/new_prefs` to fail closed and never
   reinitialize when both copies are invalid — two different rules for
   the same file, never reconciled.
3. **Ordinary boot had no result contract for preference loading at
   all.** `DataStore::loadPrefs()`/`loadPrefsInt()` return `void`;
   `MyMesh::begin()` (confirmed at `MyMesh.cpp:905-934`) sets defaults,
   calls `loadPrefs()` without capturing anything, then unconditionally
   sanitizes whatever ended up in `_prefs`. A decoder that can detect
   `INVALID`/`AMBIGUOUS` input was pointless without a caller able to act
   on that distinction — critique's "behaviorally a preference reset even
   if the invalid file remains on disk," confirmed accurate by rereading
   the boot sequence directly.
4. **Three transport/reboot timing constants were still unpinned** — the
   USB positive-partial retry bound, the binary identity-recovery
   acknowledgment timeout, and the CLI acknowledgment settling delay had
   all been described only as "short" or "confirmed/pinned at
   implementation time" across several rounds, leaving worst-case
   blocking/reboot latency and test boundaries undefined.

**Fix**: introduced one shared internal `SerialBLEInterface::tryEnqueue()`
primitive that both `writeFrameChecked()` and the unchanged `writeFrame()`
(same signature, all 54 call sites untouched) delegate to; `writeFrame()`
now passes token `0` for a legacy/untracked entry, which still counts
toward `send_queue_len` for combined-admission purposes but never
consumes completion-FIFO capacity. Redirected the `/new_prefs`
same-length-ambiguity and unrecognized-length fallbacks to this design's
own fail-closed `/new_prefs` policy (preserve the file untouched, no
reinitialization) instead of the contacts/channels-style reinit path.
Added an explicit `PrefsLoadResult{ABSENT,VALID,INVALID,AMBIGUOUS,
IO_ERROR}` boot contract shared by the migration-time validator and
ordinary `loadPrefsInt()`/`loadPrefs()`, wired into `MyMesh::begin()`:
`ABSENT`/`VALID` proceed as before; `INVALID`/`AMBIGUOUS`/`IO_ERROR` run
this boot on in-RAM defaults, set a new `_prefs_load_degraded` flag
surfaced through `CMD_DEVICE_QUERY`, and block ordinary `savePrefs()`
call sites until either an explicit operator-confirmed reset or a later
successful load clears the flag. Pinned all three timing constants to
concrete initial values — `USB_PARTIAL_WRITE_RETRY_TIMEOUT_MS = 250`,
`IDENTITY_RECOVERY_ACK_TIMEOUT_MS = 5000`, `CLI_RECOVERY_ACK_SETTLE_MS =
200` — each measured via the existing wrap-safe `futureMillis()`/
`millisHasNowPassed()` pair, and added `timeout - 1`/`timeout`/
`succeeds-just-before-expiry` boundary fixtures for each. Noted that the
preference-compatibility table's remaining archaeology (critique
high-priority #4) is no longer blocked on an undefined failure policy,
now that an ambiguous or unrecognized length has a defined
`PrefsLoadResult` outcome — only the remaining `git show` boundary walk
itself is still open.

## Changes from this critique round (thirty-first round, for reference)

The previous round closed the remaining BLE admission gap, reconciled
the `/new_prefs` failure policy, added a `PrefsLoadResult` boot
contract, and pinned the three transport timers. A thirty-first pass
found that the degraded-preference state that policy introduces had no
way out, no effect on the on-device UI code that actually mutates
preferences, and had drifted out of sync with the numbered
implementation steps. Confirmed against the actual UI source (three
call sites read directly, not assumed from their names) and against the
existing command-id/response-frame layout, not re-derived from
restating the design:

1. **The only operation allowed to clear `_prefs_load_degraded` was
   undesigned.** The previous round specified that ordinary saves stay
   blocked until "an operator-confirmed reset," but never defined a
   command id, payload, authorization rule, scope, or response sequence
   for that reset — leaving `INVALID`/`AMBIGUOUS` preferences a
   permanent write-lock in practice.
2. **The degraded save lock had no contract for the UI code that
   actually calls it.** `RenameNodeScreen::doSave()`,
   `UITask::toggleGPS()`, and `UITask::toggleBuzzer()` (confirmed by
   reading each directly) all mutate RAM/hardware state and call the
   void `MyMesh::savePrefs()` with no result to check — blocking only
   the datastore write under the previous round's design would leave
   these changes live while reporting success, the exact live
   -but-unpersisted state this document's own rollback rule already
   rejects elsewhere.
3. **The numbered implementation step for identity/preference recovery
   still specified a superseded shared response-ordering requirement** —
   "persist-then-flush-confirmed-then-reboot ordering on both paths" —
   left over from before round twenty-nine/thirty split the binary BLE
   and raw-Serial CLI acknowledgment paths into genuinely
   different-strength contracts in the active body.
4. **The preference compatibility table's remaining gap needed
   restating in sharper terms**: a safe fallback for an unresolved
   length is not the same as a correct one, and a real historical device
   whose layout simply hasn't been walked yet would land in degraded
   mode unnecessarily.

**Fix**: defined `CMD_RESET_PREFS = 66`, scoped to `/new_prefs` only
(never a full `formatFileSystem()`), gated by two independent checks —
the same magic-bytes payload confirmation `CMD_FACTORY_RESET` already
uses, and acceptance only while `_prefs_load_degraded` is set — writing
fresh defaults through the same hardened `savePrefs()` path, clearing
the flag and rebooting only on confirmed persistence, with a
`CMD_DEVICE_QUERY` response byte (appended after the existing
`path_hash_mode` field, following that handler's own established
unconditional-append compatibility convention) exposing the flag to the
app, plus an equivalent on-device physical reset path sharing the same
underlying helper. Changed `MyMesh::savePrefs()` to return a typed
`PrefsSaveResult{SAVED,DEGRADED_LOCKED,IO_ERROR,NO_SPACE}`, made the
three confirmed `ui-handheld` call sites snapshot-stage-persist-then
-apply-or-rollback mechanically (restore the old value and skip the
success acknowledgment on any non-`SAVED` result), and explicitly scoped
the other three UI variants (`ui-orig`/`ui-tiny`/`ui-new`, confirmed via
`grep` to share the same call) as an acknowledged, pre-existing,
out-of-scope condition rather than a regression, since this document's
stated scope has always been `ui-handheld` only. Corrected the numbered
implementation step to share only validate-and-persist between the
binary and CLI recovery paths, named their two acknowledgment
strategies separately by their already-pinned constants, and folded the
v3.29/v3.30 preference-boot-state work into that same step explicitly.
Restated the compatibility-table gap to require every undisambiguated
boundary be recorded with its specific reason, not left as a silent gap
covered only by the safe-but-degraded fallback.

## Changes from this critique round (thirty-second round, for reference)

The previous round defined the preference-reset command, the query flag,
the typed save result, and the `ui-handheld` UI rollback. A
thirty-second pass found that the reset flow's own two building blocks
contradicted each other internally, and that the previous round's
"other UI variants are out of scope" call was a behavioral misjudgment,
not a harmless simplification. Confirmed against the exact functions
involved — `MyMesh::savePrefs()`'s own gate, `writeOKFrame()`'s real
signature, and all eight `savePrefs()` call sites across four UI
variants — not re-derived from the previous round's own description of
itself:

1. **The confirmed reset could never actually run.** `CMD_RESET_PREFS`
   is only accepted while `_prefs_load_degraded` is set, and the
   previous round specified its write go through the same public
   `MyMesh::savePrefs()` this document also specifies returns
   `DEGRADED_LOCKED` with zero datastore calls whenever that exact flag
   is set — the reset's only entry condition made its own persistence
   step a guaranteed no-op.
2. **`writeOKFrame()` cannot produce the completion token the reset's
   reboot sequencing assumed.** It returns `void` and calls the legacy,
   token-`0` `writeFrame()` path this document's own `tryEnqueue()` fix
   establishes as never placed on the completion FIFO — polling
   `pollSendCompletion()` against it would always time out, even on an
   immediate successful send.
3. **Treating the other three UI variants as out of scope compared only
   compilation, not behavior.** `_prefs_load_degraded` is a new failure
   mode this same design introduces to shared, portable-scope code
   (confirmed not gated by `ENABLE_MESSAGE_HISTORY`, per the Feature
   Gating section); `ui-orig`/`ui-tiny`/`ui-new`'s five remaining
   `savePrefs()` call sites, unchanged, would present successful GPS/
   buzzer toggles that silently revert on reboot — a real regression
   introduced by this design, not a pre-existing condition it could
   legitimately leave alone.
4. **The physical on-device reset trigger had no concrete UI
   specification** — no screen, no confirmation abstraction (confirmed
   none exists in `ui-handheld` today), no menu placement, and no
   degraded-state getter for `UITask` to check.
5. **`CMD_RESET_PREFS` and the new device-query byte were undocumented**
   — `docs/companion_protocol.md` already has a concrete, extendable
   `PACKET_DEVICE_INFO` byte table and a consistent per-command format,
   neither of which had been updated.

**Fix**: split preference persistence into three explicit layers —
`DataStore::savePrefs()` (unchanged, already unaware of degraded state),
the public `MyMesh::savePrefs()` (unchanged gate, for ordinary callers),
and a new `MyMesh::resetPrefsToDefaultsConfirmed()` that calls the
datastore primitive directly, bypassing the public gate entirely rather
than satisfying or disabling it. Added `writeOKFrameChecked()` and used
it for the reset's companion acknowledgment, scheduling the reboot from
`QUEUED`'s completion/timeout poll or immediately after a synchronous
`ACCEPTED`, while the physical trigger reboots directly after confirmed
persistence with no response frame at all. Extended the rollback fix to
all eight shared `savePrefs()` call sites across `ui-orig`/`ui-tiny`/
`ui-new`/`ui-handheld` (the richer reset command/screen/query-byte work
stays `ui-handheld`-only, since only the rollback discipline — not the
full recovery UX — needs to reach the other three variants). Specified
`MyMesh::arePrefsDegraded()` and a `ResetPreferencesScreen` built on the
same `FormScreen`/ctor-initializer-list pattern already used by
`RenameNodeScreen`, with a static, always-present `root_items[]` entry
gated by that getter rather than a dynamically resized menu. Documented
`CMD_RESET_PREFS` as a new numbered command and the degraded flag as
`PACKET_DEVICE_INFO` byte 82 in `docs/companion_protocol.md`, in the
same implementation step that introduces them in firmware.

## Changes from this critique round (thirty-third round, for reference)

The previous round fixed the reset gate contradiction, the
`writeOKFrame()` token gap, the shared-UI rollback scope, the physical
screen, and the protocol documentation. A thirty-third pass found that
one of those fixes was mislabeled against a version number that had
already shipped, that "build a fresh `NodePrefs`" was never actually
defined, that the fixed acknowledgement window itself reopened the exact
write race the whole feature exists to close, and that the physical
screen's own success path never actually reached the reboot it claimed
to schedule. Confirmed against `MyMesh.h`'s real `FIRMWARE_VER_CODE`
value, the constructor/`begin()`'s actual multi-stage default assembly,
and `MyMesh::loop()`'s own dispatch behavior during a pending
acknowledgement — not re-derived from the previous round's description
of its own fixes:

1. **The new device-info byte was labeled "firmware v13+," but
   `FIRMWARE_VER_CODE` is already 13 today** (confirmed at
   `MyMesh.h:8`) — real, already-shipped v13 firmware ends at byte 81,
   so a client has no version-based way to tell an old 82-byte v13
   packet from a new 83-byte one under that label.
2. **`resetPrefsToDefaultsConfirmed()`'s "build a fresh `NodePrefs`"
   was never actually specified.** The real defaults are assembled in
   three separate places — the `MyMesh` constructor, `begin()`'s
   identity-dependent node-name/scope derivation, and `sensors.node_lat`
   /`node_lon`, which aren't even `NodePrefs` members — and a literal
   implementation of the previous rounds' wording could persist
   uninitialized bytes or stale coordinates.
3. **Clearing `_prefs_load_degraded` and adopting the reset defaults
   into live `_prefs` before the acknowledgement/reboot completed
   reopened ordinary preference writes during that exact window** — up
   to 5000 ms of normal command dispatch continues by design while
   polling for the OK response's completion, and with the degraded flag
   already clear, an ordinary save could overwrite the just-reset file
   before the reboot that was supposed to protect it ever fires.
4. **The physical screen's `doConfirm()` never actually rebooted.** The
   previous round's prose asserted the persistence helper "already
   schedules a reboot on success," but `resetPrefsToDefaultsConfirmed()`
   only ever persisted — nothing in the actual call chain triggered
   `board.reboot()`, so a literal implementation would leave the
   operator stranded on the confirmation screen after a successful
   reset.

**Fix**: bumped `FIRMWARE_VER_CODE` to 14 (audited all three
`app_target_ver` branches, none affected) and relabeled byte 82 as
v14+. Extracted `MyMesh::initializeDefaultPrefs()` as the single
default-assembly function used by both `begin()` and the reset helper,
covering every field the constructor and `begin()` previously set
separately plus the coordinate reset value. Replaced the reset's
immediate flag-clear/live-adopt behavior with a terminal
`_prefs_reset_reboot_pending` state, gated at the same central
command-dispatch point already used for identity recovery, leaving
`_prefs_load_degraded` to clear naturally on the next boot's successful
load rather than being cleared by the reset itself. Split
post-persistence acknowledgement into `finishConfirmedResetCompanion()`
(checked response, poll, reboot) and `finishConfirmedResetPhysical()`
(`board.reboot()` directly), pinned `ResetPreferencesScreen::doConfirm()`'s
exact call sequence between them, and added the corresponding fixtures
for each of these four fixes.

## Changes from this critique round (thirty-fourth round, for reference)

The previous round fixed the byte-82 version label, gave the reset
helper a real default-assembly source of truth, closed the reboot-window
write race with a terminal state, and pinned the physical screen's
reboot call. A thirty-fourth pass found that the previous round's own
"single source of truth" refactor introduced a new gap in the one boot
state most exposed to it, that the new byte-82 parser contract itself
permitted an out-of-bounds read, and that two separate paragraphs in the
active body now stated different lifetimes for the same flag. Confirmed
against `main.cpp`'s actual `setup()` sequence, the byte-82 pseudocode's
own wording, and a direct comparison of the preference-load-policy
section against the terminal-state section — not re-derived from the
previous round's description of its own completeness:

1. **Removing the constructor's default-assembly block left `_prefs`
   without any baseline in identity-recovery mode** — confirmed
   `main.cpp:160,239` reads `node_name` for BLE advertising and passes
   the whole `NodePrefs*` to `ui_task.begin()` unconditionally, but
   `initializeDefaultPrefs()` as specified was only ever reached after a
   confirmed-valid identity, which recovery mode by definition doesn't
   have when `begin()` returns early.
2. **The byte-82 client parser contract allowed `fw_ver >= 14` as an
   alternative to a length check**, but firmware version describes
   intent, not what was actually received — a truncated 82-byte
   delivery reporting `fw_ver == 14` would read one byte past the
   packet under a version-only branch. The same paragraph also named its
   short-frame fixture inconsistently with the consolidated test list's
   naming for what should have been the same case.
3. **The preference-load policy still said `_prefs_load_degraded` clears
   "the moment" the operator confirms a reset**, directly contradicting
   the terminal-state design a thousand-plus lines later in the same
   document, which deliberately leaves that flag set until the next
   boot's successful load.
4. **The compatibility-table prerequisite's actual scope had never been
   stated plainly** — it blocks the preference decoder/migration
   specifically, not message-history, channel UI, or the reset/rollback
   work already specified.

**Fix**: split `initializeDefaultPrefs()` into
`initializeBaselineDefaultPrefs()` (identity-independent, restored to
the constructor so recovery mode always has a defined, if generic,
baseline) and `applyIdentityDependentPrefDefaults()` (the identity
-personalized overlay, applied by `begin()` only once identity load
succeeds) — reset composes both in sequence on its scratch object,
preserving the byte-for-byte equivalence to a genuine fresh boot.
Required `frame_len >= 83` unconditionally before reading byte 82,
with `fw_ver >= 14` as an additional semantic check rather than a
substitute, and split the previously conflated fixture into three
consistently-named cases (genuine 82-byte v13, truncated 82-byte v14,
valid 83-byte v14). Rewrote the preference-load policy's flag-lifecycle
sentence to match the terminal-state design exactly, stated both flags'
initial `false` values explicitly, and added a short note scoping the
compatibility-table prerequisite to the decoder/migration work alone.

## Changes from this critique round (thirty-fifth round, for reference)

The previous round fixed the recovery-mode baseline-preferences gap,
length-gated byte 82, unified the reset flag lifecycle, and scoped the
compatibility-table prerequisite. A thirty-fifth pass found that the
previous round's own recovery-mode fix introduced a second hazard while
closing the first, that a scoping claim about which code was
`ui-handheld`-only didn't match where that code actually lives, and that
the protocol documentation's pseudocode silently dropped a conjunction
the same round had just argued for elsewhere. Confirmed against where
`sensors` and `the_mesh` are actually defined (two separate translation
units) and against which file `CMD_RESET_PREFS`'s handler actually
compiles into — not re-derived from the previous round's own summary of
itself:

1. **The constructor-safe baseline helper reached across a global
   -initialization-order hazard.** It wrote through
   `sensors.node_lat`/`node_lon` by reference from constructor-time
   code, but `sensors` (`variants/wio-tracker-l1-promicro/target.cpp`)
   and `the_mesh` (`examples/companion_radio/main.cpp`) are globals in
   two different translation units — C++ only orders dynamic
   initialization within one translation unit, so the constructor could
   run before `sensors` exists, or have its write silently overwritten
   by `sensors`'s own later construction.
2. **A scoping claim didn't match where the code it described actually
   compiles.** The plan called `CMD_RESET_PREFS`, the device-query
   degraded byte, and their state machine `ui-handheld`-only, but all of
   it lives in shared `MyMesh.cpp` dispatch with no proposed guard that
   would exclude it from any other companion-radio variant — meaning
   every variant already gets the write-lock hazard the moment
   `_prefs_load_degraded` ships, but the plan's own words implied only
   `ui-handheld` would get the means to discover or clear it.
3. **The protocol documentation's pseudocode implemented a different
   contract than the one the same round had just argued for.** Round
   thirty-four's own fix text required `frame_len >= 83 && fw_ver >= 14`
   and then wrote pseudocode checking length alone, silently dropping
   the version half two paragraphs later in the same document.

**Fix**: removed `lat`/`lon` from `initializeBaselineDefaultPrefs()`
entirely — it now touches only `MyMesh`-owned storage and stays safe to
call from the constructor regardless of link/initialization order —
and moved coordinate zeroing to the start of `MyMesh::begin()`, after
all global construction has completed; the composed
`initializeDefaultPrefs()` wrapper used by reset keeps taking `lat`/
`lon` since it only ever runs at runtime against local scratch values,
never at global-construction time. Reclassified `CMD_RESET_PREFS`, the
byte-82 exposure, and their state machine as shared, portable-scope
code alongside the rest of the preference hardening — only
`ResetPreferencesScreen` remains `ui-handheld`-specific — and added a
protocol recovery test against a non-handheld target. Made the
`docs/companion_protocol.md` pseudocode implement the full
`frame_len >= 83 && fw_ver >= 14` conjunction and added an 83-byte v13
fixture to give the version half of that check observable meaning.

## Changes from this critique round (thirty-sixth round, for reference)

The previous round fixed the global-initialization hazard, corrected a
UI-scope claim, and aligned the protocol pseudocode with its own stated
contract. A thirty-sixth pass found that the corrected UI-scope claim
had overshot into a platform-scope claim contradicted by this document's
own Feature Gating section, and that identity recovery could report
never-checked preferences as confirmed-healthy over the wire. Confirmed
against `DataStore.cpp`'s own repeated platform-branch condition and
against the actual `begin()`/`loadPrefs()` sequencing — not re-derived
from the previous round's own summary of its fix:

1. **"Not UI-scoped" had drifted into "every companion-radio platform,"
   contradicting the Feature Gating section's own NRF52/STM32-only
   scope for shared filesystem hardening.** Landing
   `PrefsSaveResult`-returning signatures in shared headers with no
   platform guard would force ESP32/RP2040 to compile against result
   types their unchanged storage backend never produces meaningfully.
2. **Identity recovery could report byte 82 as `0` ("known healthy")
   for preferences that were never opened.** `_prefs_load_degraded`
   starts `false`, and a `begin()` that returns
   `IDENTITY_RECOVERY_REQUIRED` does so before `loadPrefs()` ever runs —
   yet `CMD_DEVICE_QUERY` is one of the two commands recovery mode still
   answers, so a companion app polling status mid-recovery would read a
   false-healthy signal.

**Fix**: wrapped the entire preference-hardening/recovery contract —
`DataStore` signatures, `MyMesh`'s flags/save/reset methods,
`CMD_RESET_PREFS`'s registration, and the byte-82 append — in the same
`#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)` condition
`DataStore.cpp` already uses throughout, rather than a new capability
macro, and moved `FIRMWARE_VER_CODE` itself behind the identical guard
so `fw_ver >= 14` stays an unconditional promise that byte 82 exists,
regardless of whether the reason a build lacks it is firmware-rollout
timing or platform scope. Made `CMD_DEVICE_QUERY` omit byte 82 entirely
while `_identity_recovery_mode` is set, reusing the existing
length-gated-absence contract to signal "not yet checked" rather than
inventing a third wire value — the same mechanism already correctly
used everywhere else a byte might legitimately be missing.
