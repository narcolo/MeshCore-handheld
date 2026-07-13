#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <helpers/TxtDataHelpers.h>  // TXT_TYPE_PLAIN/TXT_TYPE_CLI_DATA/TXT_TYPE_SIGNED_PLAIN -- lightweight, no platform deps

// Durable per-source message history: record format, CRC32, and
// encode/decode logic. Deliberately has NO Adafruit_LittleFS/File
// dependency -- this is the part of Part B
// (plans/channels-and-message-history.md) that can be exercised on the
// host under env:native_history without a filesystem adapter. The actual
// file I/O (3-phase torn-write, ring eviction, header validation) lives
// in DataStore.h/.cpp, which uses these functions rather than duplicating
// the wire format.
//
// This persists RECEIVED messages only (contact direct + channel) -- not
// a two-way sent/received conversation log.

#define MSG_LOG_MAGIC        0x4C47534DUL  // "MSGL"
#define MSG_LOG_FILE_VERSION 1
#define MSG_LOG_HEADER_SIZE  9             // magic(4) + file_format_version(1) + record_size(2) + slot_count(2)
#define MSG_LOG_RECORD_SIZE  253
#define MSG_LOG_ORIGIN_LEN   32
#define MSG_LOG_TEXT_LEN     160
#define MSG_LOG_EXTRA_LEN    4

#define MSG_LOG_TYPE_CHANNEL 0
#define MSG_LOG_TYPE_CONTACT 1

#define MSG_LOG_FLAG_PENDING_SYNC 0x01
// Set for a message this device itself composed and sent, as opposed to
// one it received from the mesh -- lets a UI distinguish "You: ..." from
// the sender/channel's own name when rendering a unified sent+received
// conversation view. Not part of the original plan (which scoped this
// store to received messages only); added when on-device compose/send
// was introduced. Safe to add here specifically because `flags` is
// deliberately excluded from the CRC32 (see encode/decode below) -- no
// existing on-disk record's checksum is affected by this new bit.
#define MSG_LOG_FLAG_OUTGOING     0x02
#define MSG_LOG_KNOWN_FLAGS       (MSG_LOG_FLAG_PENDING_SYNC | MSG_LOG_FLAG_OUTGOING)

// Slot count for the whole message-history file (all sources combined) --
// an explicit product decision, not yet confirmed against real on-hardware
// free-space measurement. plans/channels-and-message-history.md's
// "Storage sizing" section leaves the exact number open and recommends
// "20-30 slots (~5-7.6 KiB)" over the previously-floated 100, which the
// doc itself shows is "essentially incompatible" with contacts/channels/
// adv_blobs all reaching their own compiled maxima in the same 100 KiB
// ExtraFS partition. 24 is picked near the middle of that suggested
// range as a starting point -- TODO: confirm against
// DataStore::getStorageUsedKb()/getStorageTotalKb() on real hardware with
// the other three stores near-full, and adjust before shipping.
#define MSG_LOG_SLOT_COUNT   24

// Per-source (one MsgLogKey) cap on *visible* (non-CLI) messages --
// independent of, and smaller than, MSG_LOG_SLOT_COUNT (which bounds the
// entire file, all sources combined, not just one contact/channel).
#define MSG_LOG_PER_SOURCE_CAP 20

struct MsgLogKey {
  uint8_t type;         // MSG_LOG_TYPE_CHANNEL or MSG_LOG_TYPE_CONTACT
  uint8_t id[32];       // contact: raw pub_key (not secret); channel: sha256(channel.secret)
};

inline bool msgLogKeyEquals(const MsgLogKey& a, const MsgLogKey& b) {
  return a.type == b.type && memcmp(a.id, b.id, sizeof(a.id)) == 0;
}

// Runtime representation of one record. NOT the on-disk byte layout
// (struct padding is compiler/target-dependent) -- see encode/decode
// below for the actual wire format.
struct MsgLogRecord {
  uint64_t record_id;                 // monotonic, 1-based; 0 = "no record"/invalid
  MsgLogKey key;
  uint32_t timestamp;
  uint8_t path_len;
  uint8_t txt_type;                   // TXT_TYPE_PLAIN / TXT_TYPE_SIGNED_PLAIN / TXT_TYPE_CLI_DATA
  int8_t snr;
  uint8_t extra_len;                  // 0, or 4 for TXT_TYPE_SIGNED_PLAIN's sender_prefix
  uint8_t extra[MSG_LOG_EXTRA_LEN];
  char origin[MSG_LOG_ORIGIN_LEN];    // NOT guaranteed null-terminated -- see origin_len below
  uint8_t origin_len;
  uint8_t text_len;
  char text[MSG_LOG_TEXT_LEN];        // NOT guaranteed null-terminated beyond text_len
  uint8_t flags;                      // bit0 = PENDING_SYNC, bit1 = OUTGOING; NOT covered by CRC32
};

// Standard CRC-32/ISO-HDLC (zlib/PKZIP parameters): poly 0xEDB88320
// (reflected), init 0xFFFFFFFF, final XOR 0xFFFFFFFF. Pinned fixture,
// checked by a native test: msgLogCrc32((const uint8_t*)"123456789", 9)
// == 0xCBF43926.
uint32_t msgLogCrc32(const uint8_t* data, size_t len);

// Encodes 'rec' into exactly MSG_LOG_RECORD_SIZE bytes, field-by-field, in
// the on-disk order below. 'version' is passed explicitly (rather than
// being part of MsgLogRecord) because DataStore::appendMessage()'s
// 3-phase torn-write protocol writes the version byte separately from
// everything else (0 first to invalidate, the real value last to commit)
// -- this function just needs to produce the correct byte for whichever
// phase is asking.
//
// On-disk layout (253 bytes total, offsets in parens):
//   version(0,1) crc32(1,4) flags(5,1) type(6,1) reserved0(7,1)
//   record_id(8,8) source_id(16,32) timestamp(48,4) path_len(52,1)
//   txt_type(53,1) snr(54,1) extra_len(55,1) extra(56,4) origin(60,32)
//   text_len(92,1) text(93,160)
// crc32 covers offsets [6,253) only -- type through text, i.e. every
// field except version, crc32 itself, and flags. flags is deliberately
// excluded so clearPendingSync() (which mutates only flags) never needs
// to recompute or re-verify the checksum.
void encodeMsgLogRecord(uint8_t buf[MSG_LOG_RECORD_SIZE], uint8_t version, const MsgLogRecord& rec);

// Decodes and validates a record from 'buf'. Returns true only if: the
// version byte is nonzero (0 means never-committed or invalidated slot --
// checked first, short-circuiting everything else), the embedded crc32
// matches, 'type' is 0 or 1, 'txt_type' is one of the three known TXT_TYPE_*
// values, 'text_len' <= MSG_LOG_TEXT_LEN, 'extra_len' is exactly 4 when
// txt_type is TXT_TYPE_SIGNED_PLAIN or exactly 0 otherwise, and no unknown
// flag bits are set. Any failure is treated identically to "slot empty" --
// callers must not distinguish "corrupt" from "never written".
bool decodeMsgLogRecord(const uint8_t buf[MSG_LOG_RECORD_SIZE], MsgLogRecord& rec);
