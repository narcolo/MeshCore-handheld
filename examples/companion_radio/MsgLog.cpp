#include "MsgLog.h"

// Standard CRC-32/ISO-HDLC (zlib/PKZIP) implementation -- small, table-free
// bit-by-bit version rather than a 256-entry lookup table, since this runs
// once per message receive (not a hot loop) and the record is short (247
// bytes covered). Table-free also means nothing to get wrong copying a
// well-known-but-easy-to-mistranscribe 256-entry table by hand.
uint32_t msgLogCrc32(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      uint32_t mask = -(crc & 1UL);
      crc = (crc >> 1) ^ (0xEDB88320UL & mask);
    }
  }
  return crc ^ 0xFFFFFFFFUL;
}

static void putU32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v);
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}
static uint32_t getU32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void putU64(uint8_t* p, uint64_t v) {
  for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static uint64_t getU64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v |= (uint64_t)p[i] << (8 * i);
  return v;
}

// Offsets within the 253-byte record -- see MsgLog.h's layout comment.
#define OFF_VERSION    0
#define OFF_CRC32      1
#define OFF_FLAGS      5
#define OFF_TYPE       6
#define OFF_RESERVED0  7
#define OFF_RECORD_ID  8
#define OFF_SOURCE_ID  16
#define OFF_TIMESTAMP  48
#define OFF_PATH_LEN   52
#define OFF_TXT_TYPE   53
#define OFF_SNR        54
#define OFF_EXTRA_LEN  55
#define OFF_EXTRA      56
#define OFF_ORIGIN     60
#define OFF_TEXT_LEN   92
#define OFF_TEXT       93
// CRC32 covers [OFF_TYPE, MSG_LOG_RECORD_SIZE) -- everything except
// version, crc32 itself, and flags.
#define CRC_COVERED_OFFSET OFF_TYPE
#define CRC_COVERED_LEN    (MSG_LOG_RECORD_SIZE - OFF_TYPE)

void encodeMsgLogRecord(uint8_t buf[MSG_LOG_RECORD_SIZE], uint8_t version, const MsgLogRecord& rec) {
  memset(buf, 0, MSG_LOG_RECORD_SIZE);

  buf[OFF_FLAGS] = rec.flags;
  buf[OFF_TYPE] = rec.key.type;
  buf[OFF_RESERVED0] = 0;
  putU64(&buf[OFF_RECORD_ID], rec.record_id);
  memcpy(&buf[OFF_SOURCE_ID], rec.key.id, sizeof(rec.key.id));
  putU32(&buf[OFF_TIMESTAMP], rec.timestamp);
  buf[OFF_PATH_LEN] = rec.path_len;
  buf[OFF_TXT_TYPE] = rec.txt_type;
  buf[OFF_SNR] = (uint8_t)rec.snr;
  buf[OFF_EXTRA_LEN] = rec.extra_len;
  memcpy(&buf[OFF_EXTRA], rec.extra, MSG_LOG_EXTRA_LEN);
  memcpy(&buf[OFF_ORIGIN], rec.origin, MSG_LOG_ORIGIN_LEN);
  buf[OFF_TEXT_LEN] = rec.text_len;
  memcpy(&buf[OFF_TEXT], rec.text, MSG_LOG_TEXT_LEN);

  uint32_t crc = msgLogCrc32(&buf[CRC_COVERED_OFFSET], CRC_COVERED_LEN);
  putU32(&buf[OFF_CRC32], crc);

  // version written last so callers doing the real 3-phase torn-write can
  // still get a byte-correct buffer from this function for phase 2 (which
  // writes everything except the version byte) -- phase 1/3 write
  // buf[OFF_VERSION] directly, not through this function.
  buf[OFF_VERSION] = version;
}

bool decodeMsgLogRecord(const uint8_t buf[MSG_LOG_RECORD_SIZE], MsgLogRecord& rec) {
  if (buf[OFF_VERSION] == 0) return false;  // never-committed or invalidated slot

  uint32_t stored_crc = getU32(&buf[OFF_CRC32]);
  uint32_t actual_crc = msgLogCrc32(&buf[CRC_COVERED_OFFSET], CRC_COVERED_LEN);
  if (stored_crc != actual_crc) return false;

  uint8_t flags = buf[OFF_FLAGS];
  if ((flags & ~(uint8_t)MSG_LOG_KNOWN_FLAGS) != 0) return false;  // unknown bit set -> reject, don't mask

  uint8_t type = buf[OFF_TYPE];
  if (type != MSG_LOG_TYPE_CHANNEL && type != MSG_LOG_TYPE_CONTACT) return false;

  uint8_t txt_type = buf[OFF_TXT_TYPE];
  if (txt_type != TXT_TYPE_PLAIN && txt_type != TXT_TYPE_CLI_DATA && txt_type != TXT_TYPE_SIGNED_PLAIN) return false;

  uint8_t text_len = buf[OFF_TEXT_LEN];
  if (text_len > MSG_LOG_TEXT_LEN) return false;

  uint8_t extra_len = buf[OFF_EXTRA_LEN];
  if (txt_type == TXT_TYPE_SIGNED_PLAIN) {
    if (extra_len != 4) return false;
  } else {
    if (extra_len != 0) return false;
  }

  rec.record_id = getU64(&buf[OFF_RECORD_ID]);
  rec.key.type = type;
  memcpy(rec.key.id, &buf[OFF_SOURCE_ID], sizeof(rec.key.id));
  rec.timestamp = getU32(&buf[OFF_TIMESTAMP]);
  rec.path_len = buf[OFF_PATH_LEN];
  rec.txt_type = txt_type;
  rec.snr = (int8_t)buf[OFF_SNR];
  rec.extra_len = extra_len;
  memcpy(rec.extra, &buf[OFF_EXTRA], MSG_LOG_EXTRA_LEN);
  memcpy(rec.origin, &buf[OFF_ORIGIN], MSG_LOG_ORIGIN_LEN);
  rec.origin_len = (uint8_t)strnlen(rec.origin, MSG_LOG_ORIGIN_LEN);
  rec.text_len = text_len;
  memcpy(rec.text, &buf[OFF_TEXT], MSG_LOG_TEXT_LEN);
  rec.flags = flags;
  return true;
}
