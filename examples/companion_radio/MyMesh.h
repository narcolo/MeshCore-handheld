#pragma once

#include <Arduino.h>
#include <Mesh.h>
#include "AbstractUITask.h"

/*------------ Frame Protocol --------------*/
#define FIRMWARE_VER_CODE 13

#ifndef FIRMWARE_BUILD_DATE
#define FIRMWARE_BUILD_DATE "9 Aug 2026"
#endif

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "v1.17.0"
#endif

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
#include <InternalFileSystem.h>
#elif defined(RP2040_PLATFORM)
#include <LittleFS.h>
#elif defined(ESP32)
#include <SPIFFS.h>
#endif

#include "DataStore.h"
#include "NodePrefs.h"

#include <RTClib.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/BaseSerialInterface.h>
#include <helpers/IdentityStore.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <target.h>

/* ---------------------------------- CONFIGURATION ------------------------------------- */

#ifndef LORA_FREQ
#define LORA_FREQ 915.0
#endif
#ifndef LORA_BW
#define LORA_BW 250
#endif
#ifndef LORA_SF
#define LORA_SF 10
#endif
#ifndef LORA_CR
#define LORA_CR 5
#endif
#ifndef LORA_TX_POWER
#define LORA_TX_POWER 20
#endif
#ifndef MAX_LORA_TX_POWER
#define MAX_LORA_TX_POWER LORA_TX_POWER
#endif

#ifndef MAX_CONTACTS
#define MAX_CONTACTS 100
#endif

#ifndef OFFLINE_QUEUE_SIZE
#define OFFLINE_QUEUE_SIZE 16
#endif

#ifndef BLE_NAME_PREFIX
#define BLE_NAME_PREFIX "MeshCore-"
#endif

#include <helpers/BaseChatMesh.h>
#include <helpers/TransportKeyStore.h>

/* -------------------------------------------------------------------------------------- */

#define REQ_TYPE_GET_STATUS             0x01 // same as _GET_STATS
#define REQ_TYPE_KEEP_ALIVE             0x02
#define REQ_TYPE_GET_TELEMETRY_DATA     0x03

struct AdvertPath {
  uint8_t pubkey_prefix[7];
  uint8_t path_len;
  char    name[32];
  uint32_t recv_timestamp;
  uint8_t path[MAX_PATH_SIZE];
};

class MyMesh : public BaseChatMesh, public DataStoreHost {
public:
  MyMesh(mesh::Radio &radio, mesh::RNG &rng, mesh::RTCClock &rtc, SimpleMeshTables &tables, DataStore& store, AbstractUITask* ui=NULL);

  void begin(bool has_display);
  void startInterface(BaseSerialInterface &serial);

  const char *getNodeName();
  NodePrefs *getNodePrefs();
  uint32_t getBLEPin();

  void loop();
  void handleCmdFrame(size_t len);
  bool advert();
  void enterCLIRescue();

  int  getRecentlyHeard(AdvertPath dest[], int max_num);

protected:
  float getAirtimeBudgetFactor() const override;
  int getInterferenceThreshold() const override;
  bool getCADEnabled() const override;
  int calcRxDelay(float score, uint32_t air_time) const override;
  uint32_t getRetransmitDelay(const mesh::Packet *packet) override;
  uint32_t getDirectRetransmitDelay(const mesh::Packet *packet) override;
  uint8_t getExtraAckTransmitCount() const override;
  bool filterRecvFloodPacket(mesh::Packet* packet) override;
  bool allowPacketForward(const mesh::Packet* packet) override;

  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis);
  void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis=0) override;
  void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis=0) override;

  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;
  bool isAutoAddEnabled() const override;
  bool shouldAutoAddContactType(uint8_t type) const override;
  bool shouldOverwriteWhenFull() const override;
  uint8_t getAutoAddMaxHops() const override;
  void onContactsFull() override;
  void onContactOverwrite(const uint8_t* pub_key) override;
  bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  void onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) override;
  void onContactPathUpdated(const ContactInfo &contact) override;
  ContactInfo* processAck(const uint8_t *data) override;
  void queueMessage(const ContactInfo &from, uint8_t txt_type, mesh::Packet *pkt, uint32_t sender_timestamp,
                    const uint8_t *extra, int extra_len, const char *text);

  void onMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                     const char *text) override;
  void onCommandDataRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text) override;
  void onSignedMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                           const uint8_t *sender_prefix, const char *text) override;
  void onChannelMessageRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint32_t timestamp,
                            const char *text) override;
  void onChannelDataRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint16_t data_type,
                         const uint8_t *data, size_t data_len) override;

  uint8_t onContactRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                           uint8_t len, uint8_t *reply) override;
  void onContactResponse(const ContactInfo &contact, const uint8_t *data, uint8_t len) override;
  void onControlDataRecv(mesh::Packet *packet) override;
  void onRawDataRecv(mesh::Packet *packet) override;
  void onTraceRecv(mesh::Packet *packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                   const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) override;

  uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const override;
  uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const override;
  void onSendTimeout() override;

  // DataStoreHost methods
  bool onContactLoaded(const ContactInfo& contact) override { return addContact(contact); }
  bool getContactForSave(uint32_t idx, ContactInfo& contact) override { return getContactByIdx(idx, contact); }
  bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) override { return setChannel(channel_idx, ch); }
  bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) override { return getChannel(channel_idx, ch); }

  void clearPendingReqs() {
    pending_login = pending_status = pending_telemetry = pending_discovery = pending_req = 0;
  }

public:
  void savePrefs() {
    _prefs.node_lat = sensors.node_lat;
    _prefs.node_lon = sensors.node_lon;
    _store->savePrefs(_prefs);
  }
  uint32_t getStorageUsedKb() const { return _store->getStorageUsedKb(); }
  uint32_t getStorageTotalKb() const { return _store->getStorageTotalKb(); }

  // Shared by CMD_SET_CHANNEL and AddHashtagChannelScreen (ui-handheld) --
  // exactly one place mutates a channel slot and persists it, with the same
  // snapshot-before/restore-on-failure behavior for both callers, so a
  // failed saveChannels() never leaves a half-applied change live in RAM
  // while reporting failure over the wire/UI. A plain bool can't tell a bad
  // index apart from a failed save, and callers need to report those two
  // cases differently (ERR_CODE_NOT_FOUND vs ERR_CODE_FILE_IO_ERROR).
  enum class SetChannelResult { OK, BAD_INDEX, SAVE_FAILED };

  SetChannelResult setChannelAndSave(uint8_t idx, const ChannelDetails& details) {
    ChannelDetails snapshot;
    bool hadSnapshot = getChannel(idx, snapshot);
    if (!setChannel(idx, details)) return SetChannelResult::BAD_INDEX;
    if (saveChannels()) return SetChannelResult::OK;
    if (hadSnapshot) setChannel(idx, snapshot); // roll back the in-RAM mutation
    return SetChannelResult::SAVE_FAILED;
  }

#ifdef ENABLE_MESSAGE_HISTORY
  // Facade helpers so UI code never hand-constructs a MsgLogKey's
  // type/raw-vs-digest distinction itself (plans/channels-and-message
  // -history.md's key scheme): contact keys are the raw pub_key (not
  // secret -- a public key isn't secret); channel keys are
  // sha256(channel.secret) -- the digest, not the raw secret, so the
  // message-history file never duplicates real channel key material
  // that's already durably stored in /channels2.
  static MsgLogKey makeContactMsgLogKey(const ContactInfo& c) {
    MsgLogKey key;
    key.type = MSG_LOG_TYPE_CONTACT;
    memcpy(key.id, c.id.pub_key, sizeof(key.id));
    return key;
  }
  static MsgLogKey makeChannelMsgLogKey(const ChannelDetails& ch) {
    MsgLogKey key;
    key.type = MSG_LOG_TYPE_CHANNEL;
    mesh::Utils::sha256(key.id, sizeof(key.id), ch.channel.secret, sizeof(ch.channel.secret));
    return key;
  }

  // Thin facade over DataStore's message-history API -- UITask holds no
  // DataStore* (Part D of the plan).
  bool getVisibleMessagePage(const MsgLogKey& key, int start, MsgLogRecord out[],
                              int max_out, int& out_filled, int& out_total_visible) {
    return _store->getVisibleMessagePage(key, start, out, max_out, out_filled, out_total_visible);
  }

  // On-device compose/send -- same underlying primitive
  // CMD_SEND_CHANNEL_TXT_MSG's existing handler already uses
  // (BaseChatMesh::sendGroupMessage()), just using this device's own
  // local time instead of a companion-app-supplied timestamp (there is
  // no remote timestamp to use for an on-device compose).
  //
  // A sent message IS persisted (marked MSG_LOG_FLAG_OUTGOING) so it
  // shows up alongside received ones in this device's own
  // ChannelMessagesScreen, and is ALSO queued for the companion app via
  // the same offline_queue/CMD_SYNC_NEXT_MESSAGE pipeline
  // onChannelMessageRecv() uses, so an app that connects later (even
  // long after this message was sent) learns about it too -- both are
  // additions past the original plan's "received messages only" scope,
  // added specifically to support on-device compose.
  bool sendChannelMessage(uint8_t channel_idx, const char* text) {
    ChannelDetails ch;
    if (!getChannel(channel_idx, ch) || ch.name[0] == 0) return false;

    uint32_t timestamp = getRTCClock()->getCurrentTime();
    if (!sendGroupMessage(timestamp, ch.channel, _prefs.node_name, text, (int)strlen(text))) return false;

    // Reconstruct the exact "SenderName: text" shape sendGroupMessage()
    // already baked into the over-the-air packet (BaseChatMesh.cpp does
    // this same sprintf internally, but privately -- not exposed), so
    // this device's own record of what it sent matches exactly what
    // every other participant's device will decrypt and show for this
    // same broadcast.
    char prefixed[MSG_LOG_TEXT_LEN + 1];
    snprintf(prefixed, sizeof(prefixed), "%s: %s", _prefs.node_name, text);

    uint64_t record_id = 0; // appendMessage()'s out-param; queueChannelMessageForAppSync()
                            // doesn't need it -- see that declaration's comment.
    uint8_t text_len = (uint8_t)strlen(prefixed);
    if (text_len > MSG_LOG_TEXT_LEN) text_len = MSG_LOG_TEXT_LEN;
    _store->appendMessage(makeChannelMsgLogKey(ch), timestamp, /*path_len=*/0xFF, TXT_TYPE_PLAIN,
                           /*snr=*/0, nullptr, 0, ch.name, prefixed, text_len, /*outgoing=*/true, record_id);

    queueChannelMessageForAppSync(channel_idx, /*path_len=*/0xFF, /*snr=*/0, timestamp, prefixed);

    return true;
  }

  // Same shape as sendChannelMessage(), for a direct 1:1 contact message.
  // Unlike channel messages, BaseChatMesh::sendMessage() does not embed
  // any "sender: " prefix into the text (a direct message's identity
  // comes from the shared-secret/recipient pairing itself, not a text
  // convention), so the persisted/app-synced text is exactly what was
  // typed, unmodified. Uses attempt=0 and discards the expected_ack/
  // est_timeout out-params -- no delivery-confirmation UI exists for
  // this on-device compose flow, matching the plan's fire-and-forget
  // scope for the channel version.
  bool sendContactMessage(const ContactInfo& recipient, const char* text) {
    uint32_t timestamp = getRTCClock()->getCurrentTime();
    uint32_t expected_ack, est_timeout;
    int result = sendMessage(recipient, timestamp, /*attempt=*/0, text, expected_ack, est_timeout);
    if (result == MSG_SEND_FAILED) return false;

    uint64_t record_id = 0; // appendMessage()'s out-param; queueContactMessageForAppSync()
                            // doesn't need it -- see that declaration's comment.
    uint8_t text_len = (uint8_t)strlen(text);
    if (text_len > MSG_LOG_TEXT_LEN) text_len = MSG_LOG_TEXT_LEN;
    _store->appendMessage(makeContactMsgLogKey(recipient), timestamp, /*path_len=*/0xFF, TXT_TYPE_PLAIN,
                           /*snr=*/0, nullptr, 0, recipient.name, text, text_len, /*outgoing=*/true, record_id);

    queueContactMessageForAppSync(recipient.id.pub_key, /*path_len=*/0xFF, /*snr=*/0, TXT_TYPE_PLAIN,
                                   timestamp, nullptr, 0, text);
    return true;
  }
#endif

#if ENV_INCLUDE_GPS == 1
  void applyGpsPrefs() {
    sensors.setSettingValue("gps", _prefs.gps_enabled ? "1" : "0");
    if (_prefs.gps_interval > 0) {
      char interval_str[12];  // Max: 24 hours = 86400 seconds (5 digits + null)
      sprintf(interval_str, "%u", _prefs.gps_interval);
      sensors.setSettingValue("gps_interval", interval_str);
    }
  }
#endif

  // To check if there is pending work
  bool hasPendingWork() const;

private:
  void writeOKFrame();
  void writeErrFrame(uint8_t err_code);
  void writeDisabledFrame();
  void writeContactRespFrame(uint8_t code, const ContactInfo &contact);
  void updateContactFromFrame(ContactInfo &contact, uint32_t& last_mod, const uint8_t *frame, int len);
  void addToOfflineQueue(const uint8_t frame[], int len);
  int getFromOfflineQueue(uint8_t frame[]);
  // Shared, portable-scope (NOT gated by ENABLE_MESSAGE_HISTORY) -- this
  // is the pre-existing app-sync mechanism every companion-radio variant
  // needs, just factored out of onChannelMessageRecv()/queueMessage() so
  // the new on-device compose/send path (ENABLE_MESSAGE_HISTORY-gated,
  // ui-handheld only) can reuse it without duplicating the frame-building
  // logic. Gating these declarations behind the flag would break contact/
  // channel message delivery to the companion app on every OTHER variant.
  //
  // On an ENABLE_MESSAGE_HISTORY build, these do NOT enqueue into the RAM
  // offline_queue at all -- the MsgLog record appendMessage() just wrote
  // already durably holds this message with MSG_LOG_FLAG_PENDING_SYNC set,
  // and CMD_SYNC_NEXT_MESSAGE's handler pulls directly from that persisted
  // set (buildNextPendingMessageFrame(), below) instead of a separate
  // RAM-only queue that could lose entries to a reboot or an eviction
  // policy before the app ever connects.
  void queueChannelMessageForAppSync(uint8_t channel_idx, uint8_t path_len, int8_t snr,
                                      uint32_t app_timestamp, const char* text);
  void queueContactMessageForAppSync(const uint8_t pub_key[], uint8_t path_len, int8_t snr, uint8_t txt_type,
                                      uint32_t app_timestamp, const uint8_t* extra, int extra_len, const char* text);
#ifdef ENABLE_MESSAGE_HISTORY
  // Builds the next pending message's app-sync frame directly from the
  // persistent MsgLog store (oldest PENDING_SYNC record first), deleting
  // that record once the frame is built -- called from CMD_SYNC_NEXT_
  // MESSAGE's handler in preference to the RAM offline_queue. Returns the
  // frame length, or 0 if nothing is pending / buildable.
  int buildNextPendingMessageFrame(uint8_t* frame);
#endif
  // "How many messages are waiting for the app" for the on-device
  // notification badge -- offline_queue alone undercounts on an
  // ENABLE_MESSAGE_HISTORY build, since text messages no longer live
  // there (see queueChannelMessageForAppSync()'s comment).
  int pendingMessageCount() {
#ifdef ENABLE_MESSAGE_HISTORY
    return offline_queue_len + _store->countPendingSyncMessages();
#else
    return offline_queue_len;
#endif
  }
  int getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]) override {
    return _store->getBlobByKey(key, key_len, dest_buf);
  }
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], int len) override {
    return _store->putBlobByKey(key, key_len, src_buf, len);
  }

  void checkCLIRescueCmd();
  void checkSerialInterface();
  bool isValidClientRepeatFreq(uint32_t f) const;

  // helpers, short-cuts
  bool saveChannels() { return _store->saveChannels(this); }
  void saveContacts();

  DataStore* _store;
  NodePrefs _prefs;
  uint32_t pending_login;
  uint32_t pending_status;
  uint32_t pending_telemetry, pending_discovery;   // pending _TELEMETRY_REQ
  uint32_t pending_req;   // pending _BINARY_REQ
  BaseSerialInterface *_serial;
  AbstractUITask* _ui;

  ContactsIterator _iter;
  uint32_t _iter_filter_since;
  uint32_t _most_recent_lastmod;
  uint32_t _active_ble_pin;
  bool _iter_started;
  bool _cli_rescue;
  bool send_unscoped;   // force un-scoped flood (instead of using send_scope)
  char cli_command[80];
  uint8_t app_target_ver;
  uint8_t *sign_data;
  uint32_t sign_data_len;
  unsigned long dirty_contacts_expiry;

  TransportKey send_scope;

  uint8_t cmd_frame[MAX_FRAME_SIZE + 1];
  uint8_t out_frame[MAX_FRAME_SIZE + 1];
  CayenneLPP telemetry;

  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
  };
  int offline_queue_len;
  Frame offline_queue[OFFLINE_QUEUE_SIZE];

  struct AckTableEntry {
    unsigned long msg_sent;
    uint32_t ack;
    ContactInfo* contact;
  };
  #define EXPECTED_ACK_TABLE_SIZE 8
  AckTableEntry expected_ack_table[EXPECTED_ACK_TABLE_SIZE]; // circular table
  int next_ack_idx;

  #define ADVERT_PATH_TABLE_SIZE   16
  AdvertPath advert_paths[ADVERT_PATH_TABLE_SIZE]; // circular table
};

extern MyMesh the_mesh;
