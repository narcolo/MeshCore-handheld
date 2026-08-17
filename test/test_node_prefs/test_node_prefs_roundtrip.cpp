#include <gtest/gtest.h>
#include <cstdio>
#include "helpers/ConfigSerializer.h"
#include "../../examples/companion_radio/NodePrefs.h"

// Regression test for a real bug: NodePrefs::keyboard_style_t9 always
// reverted to its compiled default after a device reboot, even though the
// "Keyboard" row in ToolsScreen called the_mesh.savePrefs() on every
// toggle. Root cause: the key was originally "kb_t9", and
// ConfigSerializer.cpp's is_key_char() only allows A-Z/a-z/_ -- no
// digits. A digit anywhere in a key silently aborts loadSerial()'s parse
// from that point on, so the whole "comp" sub-object's remaining fields
// (kb_grid itself, tel_base, tel_loc, tel_env) never loaded; the struct
// just kept its already-in-memory value (the compiled default on a fresh
// boot). Renamed to "kb_grid" -- see NodePrefs.h's comment there.
//
// A generic, snprintf-backed mock Print/Stream is used here (unlike
// test_config_serializer.cpp's MockPrintStream, which only formats a
// handful of hardcoded test constants) so this exercises the exact same
// ConfigSerializer.cpp code path against realistic, varied field values,
// the way test_config_serializer.cpp's small synthetic TestStruct cannot.

class BufferStream : public Stream {
  char _buf[4096];
  size_t _len = 0;
  size_t _pos = 0;
public:
  using Print::write;   // unhide write(const uint8_t*, size_t) etc, hidden by the override below

  size_t write(uint8_t b) override {
    if (_len < sizeof(_buf)) { _buf[_len++] = (char)b; return 1; }
    return 0;
  }
  size_t print(unsigned char v, int r) override { char t[32]; snprintf(t, sizeof(t), r==16?"%x":"%u", (unsigned)v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(int v, int r) override { char t[32]; snprintf(t, sizeof(t), r==16?"%x":"%d", v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(unsigned int v, int r) override { char t[32]; snprintf(t, sizeof(t), r==16?"%x":"%u", v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(long v, int r) override { char t[32]; snprintf(t, sizeof(t), r==16?"%lx":"%ld", v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(unsigned long v, int r) override { char t[32]; snprintf(t, sizeof(t), r==16?"%lx":"%lu", v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(long long v, int r) override { char t[32]; snprintf(t, sizeof(t), "%lld", v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(unsigned long long v, int r) override { char t[32]; snprintf(t, sizeof(t), "%llu", v); return write((const uint8_t*)t, strlen(t)); }
  size_t print(double v, int p) override { char t[64]; snprintf(t, sizeof(t), "%.*f", p, v); return write((const uint8_t*)t, strlen(t)); }

  int available() override { return (int)(_len - _pos); }
  int read() override { return _pos < _len ? (unsigned char)_buf[_pos++] : -1; }
  int peek() override { return _pos < _len ? (unsigned char)_buf[_pos] : -1; }

  const char* c_str() { _buf[_len < sizeof(_buf) ? _len : sizeof(_buf)-1] = 0; return _buf; }
  void rewind() { _pos = 0; }
};

static void fillRealistic(NodePrefs& p) {
  strcpy(p.node_name, "Alex's Wio Tracker");
  p.node_lat = -33.868820;
  p.node_lon = 151.209290;
  p.freq = 868.5f;
  p.sf = 11;
  p.cr = 5;
  p.multi_acks = 1;
  p.manual_add_contacts = 0;
  p.bw = 250.0f;
  p.tx_power_dbm = 20;
  p.telemetry_mode_base = 2;
  p.telemetry_mode_loc = 1;
  p.telemetry_mode_env = 0;
  p.rx_delay_base = 0.5f;
  p.ble_pin = 123456;
  p.advert_loc_policy = 1;
  p.buzzer_quiet = 0;
  p.vibe_quiet = 1;
  p.gps_enabled = 1;
  p.gps_interval = 60;
  p.autoadd_config = 3;
  p.rx_boosted_gain = 1;
  p.path_hash_mode = 1;
  p.autoadd_max_hops = 4;
  strcpy(p.default_scope_name, "MyChannel");
  for (int i = 0; i < 16; i++) p.default_scope_key[i] = (uint8_t)(i * 17);
  p.tz_offset_minutes = 600;
  p.keyboard_style_t9 = true;
  p.setRepeatEn(false);
}

TEST(NodePrefsRoundtrip, FullRealisticStructPreservesKeyboardStyle) {
  NodePrefs a;
  fillRealistic(a);

  BufferStream out;
  bool saveOk = a.saveSerial(out);
  ASSERT_TRUE(saveOk);
  out.rewind();

  NodePrefs b;   // fresh, compiled defaults (keyboard_style_t9 == true right now)
  b.keyboard_style_t9 = false;   // force it to the OPPOSITE of the default before loading,
                                  // so a successful load is unambiguous either way
  bool loadOk = b.loadSerial(out);
  ASSERT_TRUE(loadOk);

  EXPECT_STREQ(a.node_name, b.node_name);
  EXPECT_DOUBLE_EQ(a.node_lat, b.node_lat);
  EXPECT_DOUBLE_EQ(a.node_lon, b.node_lon);
  EXPECT_FLOAT_EQ(a.freq, b.freq);
  EXPECT_EQ(a.tz_offset_minutes, b.tz_offset_minutes);
  EXPECT_TRUE(b.keyboard_style_t9);   // <-- the actual bug report
}

TEST(NodePrefsRoundtrip, KeyboardStyleFalseAlsoRoundtrips) {
  NodePrefs a;
  fillRealistic(a);
  a.keyboard_style_t9 = false;

  BufferStream out;
  ASSERT_TRUE(a.saveSerial(out));
  out.rewind();

  NodePrefs b;
  b.keyboard_style_t9 = true;   // opposite of what we're loading, again unambiguous
  ASSERT_TRUE(b.loadSerial(out));
  EXPECT_FALSE(b.keyboard_style_t9);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
