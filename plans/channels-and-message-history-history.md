# Changelog/critique history: Hashtag Channels + Persistent Message History

Round-by-round audit trail for `channels-and-message-history.md` (the
active design document), split out on 2026-07-13 once the active
document reached v3.35/thirty-six critique rounds. **This entire file
describes superseded designs, not current guidance** — every section
below reflects the plan as it stood at some earlier round, before the
next round's critique corrected it. If anything here conflicts with the
active document, the active document wins, always. Nothing in the active
document should ever need to reference this file; it exists purely as a
historical record of how the design evolved.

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
