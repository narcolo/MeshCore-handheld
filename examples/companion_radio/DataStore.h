#pragma once

#include <helpers/IdentityStore.h>
#include <helpers/ContactInfo.h>
#include <helpers/ChannelDetails.h>
#include "NodePrefs.h"
#ifdef ENABLE_MESSAGE_HISTORY
#include "MsgLog.h"
#endif

class DataStoreHost {
public:
  virtual bool onContactLoaded(const ContactInfo& contact) =0;
  virtual bool getContactForSave(uint32_t idx, ContactInfo& contact) =0;
  virtual bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) =0;
  virtual bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) =0;
};

class DataStore {
  FILESYSTEM* _fs;
  FILESYSTEM* _fsExtra;
  mesh::RTCClock* _clock;
  IdentityStore identity_store;

  void loadPrefsInt(const char *filename, NodePrefs& prefs, double& node_lat, double& node_lon);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  void checkAdvBlobFile();
#endif

#ifdef ENABLE_MESSAGE_HISTORY
  // Message-history store state -- see plans/channels-and-message-history.md
  // Part B. UNINITIALIZED until begin() (or a lazy retry) runs the
  // header-check/create/max-id-scan sequence; READY once that succeeds;
  // UNAVAILABLE if the filesystem itself is inaccessible (not merely one
  // bad record) -- distinct from a confirmed-corrupt file, which
  // reinitializes instead of going UNAVAILABLE.
  enum class MsgLogState { UNINITIALIZED, READY, UNAVAILABLE };
  MsgLogState _msgLogState = MsgLogState::UNINITIALIZED;
  uint64_t _msgLogNextId = 1;
  uint32_t _msgLogRetryAfterMillis = 0;

  bool ensureMessageStoreReady();
  bool msgLogCreateFile();
  bool msgLogScanMaxRecordId();
  // Scans the whole file once, returning the first empty slot (if any) and
  // the eviction-candidate slots the two-mechanism policy needs -- see
  // appendMessage()'s implementation for how these are combined. Returns
  // false only on a read failure (store already known bad going in).
  struct MsgLogScanResult {
    int empty_slot = -1;
    int per_source_cleared_slot = -1;   // smallest record_id, cleared, this key, visible
    uint64_t per_source_cleared_id = 0;
    int per_source_any_slot = -1;       // smallest record_id, any pending state, this key, visible
    uint64_t per_source_any_id = 0;
    int per_source_visible_count = 0;
    int global_cleared_cli_slot = -1;
    uint64_t global_cleared_cli_id = 0;
    int global_pending_cli_slot = -1;
    uint64_t global_pending_cli_id = 0;
    int global_cleared_visible_slot = -1;
    uint64_t global_cleared_visible_id = 0;
    int global_pending_visible_slot = -1;
    uint64_t global_pending_visible_id = 0;
  };
  bool msgLogScanForAppend(const MsgLogKey& key, MsgLogScanResult& out);
  bool msgLogWriteRecordAtSlot(int slot, uint8_t version, const MsgLogRecord& rec);
  bool msgLogReadRecordAtSlot(int slot, MsgLogRecord& out);
#endif

public:
  DataStore(FILESYSTEM& fs, mesh::RTCClock& clock);
  DataStore(FILESYSTEM& fs, FILESYSTEM& fsExtra, mesh::RTCClock& clock);
  void begin();
  bool formatFileSystem();
  FILESYSTEM* getPrimaryFS() const { return _fs; }
  FILESYSTEM* getSecondaryFS() const { return _fsExtra; }
  bool loadMainIdentity(mesh::LocalIdentity &identity);
  bool saveMainIdentity(const mesh::LocalIdentity &identity);
  void loadPrefs(NodePrefs& prefs, double& node_lat, double& node_lon);
  void savePrefs(const NodePrefs& prefs, double node_lat, double node_lon);
  void loadContacts(DataStoreHost* host);
  void saveContacts(DataStoreHost* host, bool (*filter)(const ContactInfo& c) = NULL);
  void loadChannels(DataStoreHost* host);
  bool saveChannels(DataStoreHost* host);
  void migrateToSecondaryFS();
  uint8_t getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]);
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len);
  bool deleteBlobByKey(const uint8_t key[], int key_len);
  File openRead(const char* filename);
  File openRead(FILESYSTEM* fs, const char* filename);
  bool removeFile(const char* filename);
  bool removeFile(FILESYSTEM* fs, const char* filename);
  uint32_t getStorageUsedKb() const;
  uint32_t getStorageTotalKb() const;

#ifdef ENABLE_MESSAGE_HISTORY
  // Persists one message, received OR sent (see MSG_LOG_FLAG_OUTGOING in
  // MsgLog.h -- a later addition; the original design was received-only).
  // Assigns a fresh monotonic record_id (consumed even if the write
  // itself then fails -- a failed append simply leaves that id
  // unassociated with any record) and returns it via out_record_id;
  // callers must proceed with a 0 sentinel id if this returns false,
  // exactly as if persistence didn't exist -- live message delivery must
  // never depend on flash succeeding.
  bool appendMessage(const MsgLogKey& key, uint32_t timestamp, uint8_t path_len,
                      uint8_t txt_type, int8_t snr, const uint8_t* extra, uint8_t extra_len,
                      const char* origin, const char* text, uint8_t text_len,
                      bool outgoing, uint64_t& out_record_id);

  // One scan, returns both the requested page AND the total visible count
  // from the same snapshot. Ordered by record_id descending (receive
  // order) -- never timestamp. Excludes TXT_TYPE_CLI_DATA. Includes
  // records regardless of PENDING_SYNC (pending is delivery status, not
  // visibility). start >= out_total_visible is not an error -- returns
  // true with out_filled=0 and the current out_total_visible so the
  // caller can re-clamp and re-issue.
  bool getVisibleMessagePage(const MsgLogKey& key, int start, MsgLogRecord out[],
                              int max_out, int& out_filled, int& out_total_visible);

  // Finds the oldest (smallest record_id) record still marked
  // PENDING_SYNC, of any type/key -- this is the persistent store acting
  // as the queue of "things the companion app hasn't downloaded yet" (see
  // CMD_SYNC_NEXT_MESSAGE's handler), in place of a separate RAM-only
  // queue that can lose entries to a reboot or a capacity-eviction policy
  // before the app ever connects. False if nothing is pending.
  bool getNextPendingSyncMessage(MsgLogRecord& out);

  // Returns how many records are currently PENDING_SYNC -- used only for
  // the on-device "N messages waiting" notification count, not for any
  // delivery decision.
  int countPendingSyncMessages();

  // Marks one record's PENDING_SYNC flag clear (Part C). A single-byte
  // rewrite against an already-committed record -- never touches the
  // 3-phase write or recomputes crc32 (flags isn't crc-covered). True
  // (no-op) if record_id isn't found.
  bool clearPendingSync(uint64_t record_id);

  // Invalidates one record outright (version=0), immediately freeing its
  // slot for reuse -- unlike clearPendingSync() (mutates a flag, keeps the
  // record), this removes it entirely. Called once a message has actually
  // been delivered to the companion app (CMD_SYNC_NEXT_MESSAGE): permanent
  // on-device history is a bridge until the phone has a message, not a
  // second copy kept alongside it forever. True (no-op) if record_id isn't
  // found.
  bool deleteMessage(uint64_t record_id);
#endif

private:
  FILESYSTEM* _getContactsChannelsFS() const { if (_fsExtra) return _fsExtra; return _fs;};
};
