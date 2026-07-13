#include <gtest/gtest.h>
#include <cstring>
#include "MsgLog.h"

TEST(MsgLogCrc32, PinnedFixture) {
  // Standard CRC-32/ISO-HDLC check value.
  EXPECT_EQ(0xCBF43926UL, msgLogCrc32((const uint8_t*)"123456789", 9));
}

static MsgLogRecord makeChannelRecord() {
  MsgLogRecord rec;
  memset(&rec, 0, sizeof(rec));
  rec.record_id = 42;
  rec.key.type = MSG_LOG_TYPE_CHANNEL;
  for (int i = 0; i < 32; i++) rec.key.id[i] = (uint8_t)(i + 1);
  rec.timestamp = 1720000000;
  rec.path_len = 3;
  rec.txt_type = TXT_TYPE_PLAIN;
  rec.snr = -12;
  rec.extra_len = 0;
  strncpy(rec.origin, "#test", sizeof(rec.origin) - 1);
  rec.origin_len = (uint8_t)strlen(rec.origin);
  const char* text = "hello channel";
  strncpy(rec.text, text, sizeof(rec.text) - 1);
  rec.text_len = (uint8_t)strlen(text);
  rec.flags = MSG_LOG_FLAG_PENDING_SYNC;
  return rec;
}

static MsgLogRecord makeContactRecord() {
  MsgLogRecord rec;
  memset(&rec, 0, sizeof(rec));
  rec.record_id = 7;
  rec.key.type = MSG_LOG_TYPE_CONTACT;
  for (int i = 0; i < 32; i++) rec.key.id[i] = (uint8_t)(0xA0 + i);
  rec.timestamp = 1720000123;
  rec.path_len = 0xFF;  // direct
  rec.txt_type = TXT_TYPE_SIGNED_PLAIN;
  rec.snr = 8;
  rec.extra_len = 4;
  rec.extra[0] = 0xDE; rec.extra[1] = 0xAD; rec.extra[2] = 0xBE; rec.extra[3] = 0xEF;
  strncpy(rec.origin, "Alice", sizeof(rec.origin) - 1);
  rec.origin_len = (uint8_t)strlen(rec.origin);
  const char* text = "signed hello";
  strncpy(rec.text, text, sizeof(rec.text) - 1);
  rec.text_len = (uint8_t)strlen(text);
  rec.flags = 0;
  return rec;
}

TEST(MsgLogEncodeDecode, ChannelRecordRoundTrips) {
  MsgLogRecord rec = makeChannelRecord();
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, /*version=*/1, rec);

  MsgLogRecord decoded;
  ASSERT_TRUE(decodeMsgLogRecord(buf, decoded));
  EXPECT_EQ(rec.record_id, decoded.record_id);
  EXPECT_TRUE(msgLogKeyEquals(rec.key, decoded.key));
  EXPECT_EQ(rec.timestamp, decoded.timestamp);
  EXPECT_EQ(rec.path_len, decoded.path_len);
  EXPECT_EQ(rec.txt_type, decoded.txt_type);
  EXPECT_EQ(rec.snr, decoded.snr);
  EXPECT_EQ(rec.extra_len, decoded.extra_len);
  EXPECT_EQ(rec.text_len, decoded.text_len);
  EXPECT_EQ(0, memcmp(rec.origin, decoded.origin, MSG_LOG_ORIGIN_LEN));
  EXPECT_EQ(0, memcmp(rec.text, decoded.text, MSG_LOG_TEXT_LEN));
  EXPECT_EQ(rec.flags, decoded.flags);
}

TEST(MsgLogEncodeDecode, ContactSignedRecordRoundTrips) {
  MsgLogRecord rec = makeContactRecord();
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, /*version=*/1, rec);

  MsgLogRecord decoded;
  ASSERT_TRUE(decodeMsgLogRecord(buf, decoded));
  EXPECT_EQ(rec.extra_len, decoded.extra_len);
  EXPECT_EQ(0, memcmp(rec.extra, decoded.extra, MSG_LOG_EXTRA_LEN));
}

TEST(MsgLogEncodeDecode, VersionZeroMeansEmptySlot) {
  MsgLogRecord rec = makeChannelRecord();
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, /*version=*/0, rec);

  MsgLogRecord decoded;
  EXPECT_FALSE(decodeMsgLogRecord(buf, decoded));
}

TEST(MsgLogEncodeDecode, CorruptedCrcRejected) {
  MsgLogRecord rec = makeChannelRecord();
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, 1, rec);
  buf[100] ^= 0xFF;  // flip a byte inside the CRC-covered range (origin field)

  MsgLogRecord decoded;
  EXPECT_FALSE(decodeMsgLogRecord(buf, decoded));
}

TEST(MsgLogEncodeDecode, FlagsAreNotCrcCovered) {
  // clearPendingSync()-style mutation: change only the flags byte after
  // the record was already committed, and confirm decode still succeeds
  // (this is the whole point of excluding flags from the CRC).
  MsgLogRecord rec = makeChannelRecord();
  rec.flags = MSG_LOG_FLAG_PENDING_SYNC;
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, 1, rec);

  buf[5] = 0;  // offset of 'flags' -- clear PENDING_SYNC without touching anything else

  MsgLogRecord decoded;
  ASSERT_TRUE(decodeMsgLogRecord(buf, decoded));
  EXPECT_EQ(0, decoded.flags);
}

TEST(MsgLogEncodeDecode, UnknownFlagBitRejected) {
  MsgLogRecord rec = makeChannelRecord();
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, 1, rec);
  buf[5] |= 0x80;  // set a bit outside MSG_LOG_KNOWN_FLAGS -- corrupts flags AFTER crc was computed over immutable fields, so crc still matches; only the flags-validity check should reject it

  MsgLogRecord decoded;
  EXPECT_FALSE(decodeMsgLogRecord(buf, decoded));
}

TEST(MsgLogEncodeDecode, InvalidTypeRejected) {
  MsgLogRecord rec = makeChannelRecord();
  rec.key.type = 2;  // neither MSG_LOG_TYPE_CHANNEL(0) nor MSG_LOG_TYPE_CONTACT(1)
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, 1, rec);

  MsgLogRecord decoded;
  EXPECT_FALSE(decodeMsgLogRecord(buf, decoded));
}

TEST(MsgLogEncodeDecode, MismatchedExtraLenForSignedPlainRejected) {
  MsgLogRecord rec = makeContactRecord();
  rec.extra_len = 0;  // TXT_TYPE_SIGNED_PLAIN requires exactly 4
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, 1, rec);

  MsgLogRecord decoded;
  EXPECT_FALSE(decodeMsgLogRecord(buf, decoded));
}

// int main() lives in test_feature_flag.cpp -- PlatformIO's native test
// runner links every .cpp in this directory into one binary, so only one
// file in test/test_history/ may define it.
