#include <Arduino.h>
#include "DataStore.h"

#if defined(EXTRAFS) || defined(QSPIFLASH)
  #define MAX_BLOBRECS 100
#else
  #define MAX_BLOBRECS 20
#endif

DataStore::DataStore(FILESYSTEM& fs, mesh::RTCClock& clock) : _fs(&fs), _fsExtra(nullptr), _clock(&clock),
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
    identity_store(fs, "")
#elif defined(RP2040_PLATFORM)
    identity_store(fs, "/identity")
#else
    identity_store(fs, "/identity")
#endif
{
}

#if defined(EXTRAFS) || defined(QSPIFLASH)
DataStore::DataStore(FILESYSTEM& fs, FILESYSTEM& fsExtra, mesh::RTCClock& clock) : _fs(&fs), _fsExtra(&fsExtra), _clock(&clock),
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
    identity_store(fs, "")
#elif defined(RP2040_PLATFORM)
    identity_store(fs, "/identity")
#else
    identity_store(fs, "/identity")
#endif
{
}
#endif

static File openWrite(FILESYSTEM* fs, const char* filename) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  fs->remove(filename);
  return fs->open(filename, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  return fs->open(filename, "w");
#else
  return fs->open(filename, "w", true);
#endif
}

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  static uint32_t _ContactsChannelsTotalBlocks = 0;
#endif

void DataStore::begin() {
#if defined(RP2040_PLATFORM)
  identity_store.begin();
#endif

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  _ContactsChannelsTotalBlocks = _getContactsChannelsFS()->_getFS()->cfg->block_count;
  // A stale "/channels2.tmp" left over from an attempt interrupted before
  // its rename() ever ran is never itself the source of truth -- the
  // canonical /channels2 file is untouched in that case (see saveChannels()
  // above), so the temp file is safe to discard unconditionally on boot.
  _getContactsChannelsFS()->remove("/channels2.tmp");
  checkAdvBlobFile();
  #if defined(EXTRAFS) || defined(QSPIFLASH)
  migrateToSecondaryFS();
  #endif
  #ifdef ENABLE_MESSAGE_HISTORY
  // Message-history init must run after migrateToSecondaryFS() -- it's a
  // brand-new store with no legacy data of its own to migrate, but it
  // still shouldn't touch ExtraFS while migration might still be
  // resolving contacts/channels/adv_blobs on the same filesystem.
  ensureMessageStoreReady();
  #endif
#else
  // init 'blob store' support
  _fs->mkdir("/bl");
#endif
}

#if defined(ESP32)
  #include <SPIFFS.h>
  #include <nvs_flash.h>
#elif defined(RP2040_PLATFORM)
  #include <LittleFS.h>
#elif defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  #if defined(QSPIFLASH)
    #include <CustomLFS_QSPIFlash.h>
  #elif defined(EXTRAFS)
    #include <CustomLFS.h>
  #else 
    #include <InternalFileSystem.h>
  #endif
#endif

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
int _countLfsBlock(void *p, lfs_block_t block){
      if (block > _ContactsChannelsTotalBlocks) {
        MESH_DEBUG_PRINTLN("ERROR: Block %d exceeds filesystem bounds - CORRUPTION DETECTED!", block);
        return LFS_ERR_CORRUPT;  // return error to abort lfs_traverse() gracefully
    }
  lfs_size_t *size = (lfs_size_t*) p;
  *size += 1;
    return 0;
}

lfs_ssize_t _getLfsUsedBlockCount(FILESYSTEM* fs) {
  lfs_size_t size = 0;
  int err = lfs_traverse(fs->_getFS(), _countLfsBlock, &size);
  if (err) {
    MESH_DEBUG_PRINTLN("ERROR: lfs_traverse() error: %d", err);
    return 0;
  }
  return size;
}
#endif

uint32_t DataStore::getStorageUsedKb() const {
#if defined(ESP32)
  return SPIFFS.usedBytes() / 1024;
#elif defined(RP2040_PLATFORM)
  FSInfo info;
  info.usedBytes = 0;
  _fs->info(info);
  return info.usedBytes / 1024;
#elif defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  const lfs_config* config = _getContactsChannelsFS()->_getFS()->cfg;
  int usedBlockCount = _getLfsUsedBlockCount(_getContactsChannelsFS());
  int usedBytes = config->block_size * usedBlockCount;
  return usedBytes / 1024;
#else
  return 0;
#endif
}

uint32_t DataStore::getStorageTotalKb() const {
#if defined(ESP32)
  return SPIFFS.totalBytes() / 1024;
#elif defined(RP2040_PLATFORM)
  FSInfo info;
  info.totalBytes = 0;
  _fs->info(info);
  return info.totalBytes / 1024;
#elif defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  const lfs_config* config = _getContactsChannelsFS()->_getFS()->cfg;
  int totalBytes = config->block_size * config->block_count;
  return totalBytes / 1024;
#else
  return 0;
#endif
}

File DataStore::openRead(const char* filename) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  return _fs->open(filename, FILE_O_READ);
#elif defined(RP2040_PLATFORM)
  return _fs->open(filename, "r");
#else
  return _fs->open(filename, "r", false);
#endif
}

File DataStore::openRead(FILESYSTEM* fs, const char* filename) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  return fs->open(filename, FILE_O_READ);
#elif defined(RP2040_PLATFORM)
  return fs->open(filename, "r");
#else
  return fs->open(filename, "r", false);
#endif
}

bool DataStore::removeFile(const char* filename) {
  return _fs->remove(filename);
}

bool DataStore::removeFile(FILESYSTEM* fs, const char* filename) {
  return fs->remove(filename);
}

bool DataStore::formatFileSystem() {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  if (_fsExtra == nullptr) {
    return _fs->format();
  } else {
    return _fs->format() && _fsExtra->format();
  }
#elif defined(RP2040_PLATFORM)
  return LittleFS.format();
#elif defined(ESP32)
  bool fs_success = ((fs::SPIFFSFS *)_fs)->format();
  esp_err_t nvs_err = nvs_flash_erase(); // no need to reinit, will be done by reboot
  return fs_success && (nvs_err == ESP_OK);
#else
  #error "need to implement format()"
#endif
}

bool DataStore::loadMainIdentity(mesh::LocalIdentity &identity) {
  return identity_store.load("_main", identity);
}

bool DataStore::saveMainIdentity(const mesh::LocalIdentity &identity) {
  return identity_store.save("_main", identity);
}

void DataStore::loadPrefs(NodePrefs& prefs, double& node_lat, double& node_lon) {
  if (_fs->exists("/new_prefs")) {
    loadPrefsInt("/new_prefs", prefs, node_lat, node_lon); // new filename
  } else if (_fs->exists("/node_prefs")) {
    loadPrefsInt("/node_prefs", prefs, node_lat, node_lon);
    savePrefs(prefs, node_lat, node_lon);                // save to new filename
    _fs->remove("/node_prefs"); // remove old
  }
}

void DataStore::loadPrefsInt(const char *filename, NodePrefs& _prefs, double& node_lat, double& node_lon) {
  File file = openRead(_fs, filename);
  if (file) {
    uint8_t pad[8];

    file.read((uint8_t *)&_prefs.airtime_factor, sizeof(float));                           // 0
    file.read((uint8_t *)_prefs.node_name, sizeof(_prefs.node_name));                      // 4
    file.read(pad, 4);                                                                     // 36
    file.read((uint8_t *)&node_lat, sizeof(node_lat));                                     // 40
    file.read((uint8_t *)&node_lon, sizeof(node_lon));                                     // 48
    file.read((uint8_t *)&_prefs.freq, sizeof(_prefs.freq));                               // 56
    file.read((uint8_t *)&_prefs.sf, sizeof(_prefs.sf));                                   // 60
    file.read((uint8_t *)&_prefs.cr, sizeof(_prefs.cr));                                   // 61
    file.read((uint8_t *)&_prefs.client_repeat, sizeof(_prefs.client_repeat));             // 62
    file.read((uint8_t *)&_prefs.manual_add_contacts, sizeof(_prefs.manual_add_contacts)); // 63
    file.read((uint8_t *)&_prefs.bw, sizeof(_prefs.bw));                                   // 64
    file.read((uint8_t *)&_prefs.tx_power_dbm, sizeof(_prefs.tx_power_dbm));               // 68
    file.read((uint8_t *)&_prefs.telemetry_mode_base, sizeof(_prefs.telemetry_mode_base)); // 69
    file.read((uint8_t *)&_prefs.telemetry_mode_loc, sizeof(_prefs.telemetry_mode_loc));   // 70
    file.read((uint8_t *)&_prefs.telemetry_mode_env, sizeof(_prefs.telemetry_mode_env));   // 71
    file.read((uint8_t *)&_prefs.rx_delay_base, sizeof(_prefs.rx_delay_base));             // 72
    file.read((uint8_t *)&_prefs.advert_loc_policy, sizeof(_prefs.advert_loc_policy));     // 76
    file.read((uint8_t *)&_prefs.multi_acks, sizeof(_prefs.multi_acks));                   // 77
    file.read((uint8_t *)&_prefs.path_hash_mode, sizeof(_prefs.path_hash_mode));           // 78
    file.read(pad, 1);                                                                     // 79
    file.read((uint8_t *)&_prefs.ble_pin, sizeof(_prefs.ble_pin));                         // 80
    file.read((uint8_t *)&_prefs.buzzer_quiet, sizeof(_prefs.buzzer_quiet));               // 84
    file.read((uint8_t *)&_prefs.gps_enabled, sizeof(_prefs.gps_enabled));                 // 85
    file.read((uint8_t *)&_prefs.gps_interval, sizeof(_prefs.gps_interval));               // 86
    file.read((uint8_t *)&_prefs.autoadd_config, sizeof(_prefs.autoadd_config));           // 87
    file.read((uint8_t *)&_prefs.autoadd_max_hops, sizeof(_prefs.autoadd_max_hops));       // 88
    file.read((uint8_t *)&_prefs.rx_boosted_gain, sizeof(_prefs.rx_boosted_gain));         // 89
    file.read((uint8_t *)_prefs.default_scope_name, sizeof(_prefs.default_scope_name));    // 90
    file.read((uint8_t *)_prefs.default_scope_key, sizeof(_prefs.default_scope_key));     // 121

    file.close();
  }
}

void DataStore::savePrefs(const NodePrefs& _prefs, double node_lat, double node_lon) {
  File file = openWrite(_fs, "/new_prefs");
  if (file) {
    uint8_t pad[8];
    memset(pad, 0, sizeof(pad));

    file.write((uint8_t *)&_prefs.airtime_factor, sizeof(float));                           // 0
    file.write((uint8_t *)_prefs.node_name, sizeof(_prefs.node_name));                      // 4
    file.write(pad, 4);                                                                     // 36
    file.write((uint8_t *)&node_lat, sizeof(node_lat));                                     // 40
    file.write((uint8_t *)&node_lon, sizeof(node_lon));                                     // 48
    file.write((uint8_t *)&_prefs.freq, sizeof(_prefs.freq));                               // 56
    file.write((uint8_t *)&_prefs.sf, sizeof(_prefs.sf));                                   // 60
    file.write((uint8_t *)&_prefs.cr, sizeof(_prefs.cr));                                   // 61
    file.write((uint8_t *)&_prefs.client_repeat, sizeof(_prefs.client_repeat));             // 62
    file.write((uint8_t *)&_prefs.manual_add_contacts, sizeof(_prefs.manual_add_contacts)); // 63
    file.write((uint8_t *)&_prefs.bw, sizeof(_prefs.bw));                                   // 64
    file.write((uint8_t *)&_prefs.tx_power_dbm, sizeof(_prefs.tx_power_dbm));               // 68
    file.write((uint8_t *)&_prefs.telemetry_mode_base, sizeof(_prefs.telemetry_mode_base)); // 69
    file.write((uint8_t *)&_prefs.telemetry_mode_loc, sizeof(_prefs.telemetry_mode_loc));   // 70
    file.write((uint8_t *)&_prefs.telemetry_mode_env, sizeof(_prefs.telemetry_mode_env));   // 71
    file.write((uint8_t *)&_prefs.rx_delay_base, sizeof(_prefs.rx_delay_base));             // 72
    file.write((uint8_t *)&_prefs.advert_loc_policy, sizeof(_prefs.advert_loc_policy));     // 76
    file.write((uint8_t *)&_prefs.multi_acks, sizeof(_prefs.multi_acks));                   // 77
    file.write((uint8_t *)&_prefs.path_hash_mode, sizeof(_prefs.path_hash_mode));           // 78
    file.write(pad, 1);                                                                     // 79
    file.write((uint8_t *)&_prefs.ble_pin, sizeof(_prefs.ble_pin));                         // 80
    file.write((uint8_t *)&_prefs.buzzer_quiet, sizeof(_prefs.buzzer_quiet));               // 84
    file.write((uint8_t *)&_prefs.gps_enabled, sizeof(_prefs.gps_enabled));                 // 85
    file.write((uint8_t *)&_prefs.gps_interval, sizeof(_prefs.gps_interval));               // 86
    file.write((uint8_t *)&_prefs.autoadd_config, sizeof(_prefs.autoadd_config));           // 87
    file.write((uint8_t *)&_prefs.autoadd_max_hops, sizeof(_prefs.autoadd_max_hops));       // 88
    file.write((uint8_t *)&_prefs.rx_boosted_gain, sizeof(_prefs.rx_boosted_gain));         // 89
    file.write((uint8_t *)_prefs.default_scope_name, sizeof(_prefs.default_scope_name));    // 90
    file.write((uint8_t *)_prefs.default_scope_key, sizeof(_prefs.default_scope_key));     // 121

    file.close();
  }
}

void DataStore::loadContacts(DataStoreHost* host) {
File file = openRead(_getContactsChannelsFS(), "/contacts3");
    if (file) {
      bool full = false;
      while (!full) {
        ContactInfo c;
        uint8_t pub_key[32];
        uint8_t unused;

        bool success = (file.read(pub_key, 32) == 32);
        success = success && (file.read((uint8_t *)&c.name, 32) == 32);
        success = success && (file.read(&c.type, 1) == 1);
        success = success && (file.read(&c.flags, 1) == 1);
        success = success && (file.read(&unused, 1) == 1);
        success = success && (file.read((uint8_t *)&c.sync_since, 4) == 4); // was 'reserved'
        success = success && (file.read((uint8_t *)&c.out_path_len, 1) == 1);
        success = success && (file.read((uint8_t *)&c.last_advert_timestamp, 4) == 4);
        success = success && (file.read(c.out_path, 64) == 64);
        success = success && (file.read((uint8_t *)&c.lastmod, 4) == 4);
        success = success && (file.read((uint8_t *)&c.gps_lat, 4) == 4);
        success = success && (file.read((uint8_t *)&c.gps_lon, 4) == 4);

        if (!success) break; // EOF

        c.id = mesh::Identity(pub_key);
        if (!host->onContactLoaded(c)) full = true;
      }
      file.close();
    }
}

void DataStore::saveContacts(DataStoreHost* host, bool (*filter)(const ContactInfo& c)) {
  File file = openWrite(_getContactsChannelsFS(), "/contacts3");
  if (file) {
    uint32_t idx = 0;
    ContactInfo c;
    uint8_t unused = 0;

    while (host->getContactForSave(idx, c)) {
      if (filter && !filter(c)) {
        idx++;  // advance to next contact
        continue;
      }
      bool success = (file.write(c.id.pub_key, 32) == 32);
      success = success && (file.write((uint8_t *)&c.name, 32) == 32);
      success = success && (file.write(&c.type, 1) == 1);
      success = success && (file.write(&c.flags, 1) == 1);
      success = success && (file.write(&unused, 1) == 1);
      success = success && (file.write((uint8_t *)&c.sync_since, 4) == 4);
      success = success && (file.write((uint8_t *)&c.out_path_len, 1) == 1);
      success = success && (file.write((uint8_t *)&c.last_advert_timestamp, 4) == 4);
      success = success && (file.write(c.out_path, 64) == 64);
      success = success && (file.write((uint8_t *)&c.lastmod, 4) == 4);
      success = success && (file.write((uint8_t *)&c.gps_lat, 4) == 4);
      success = success && (file.write((uint8_t *)&c.gps_lon, 4) == 4);

      if (!success) break; // write failed

      idx++;  // advance to next contact
    }
    file.close();
  }
}

void DataStore::loadChannels(DataStoreHost* host) {
    File file = openRead(_getContactsChannelsFS(), "/channels2");
    if (file) {
      bool full = false;
      uint8_t channel_idx = 0;
      while (!full) {
        ChannelDetails ch;
        uint8_t unused[4];

        bool success = (file.read(unused, 4) == 4);
        success = success && (file.read((uint8_t *)ch.name, 32) == 32);
        success = success && (file.read((uint8_t *)ch.channel.secret, 32) == 32);

        if (!success) break; // EOF

        if (host->onChannelLoaded(channel_idx, ch)) {
          channel_idx++;
        } else {
          full = true;
        }
      }
      file.close();
    }
}

// Shared by the write pass and the (NRF52/STM32-only) verify pass below --
// getChannelForSave() is a pure read of the live in-RAM channel table, so
// calling it twice in a row from this single-threaded function yields the
// identical sequence both times, with no need to buffer what was written.
static bool writeChannelRecords(File& file, DataStoreHost* host) {
  uint8_t channel_idx = 0;
  ChannelDetails ch;
  uint8_t unused[4];
  memset(unused, 0, 4);

  while (host->getChannelForSave(channel_idx, ch)) {
    bool success = (file.write(unused, 4) == 4);
    success = success && (file.write((uint8_t *)ch.name, 32) == 32);
    success = success && (file.write((uint8_t *)ch.channel.secret, 32) == 32);

    if (!success) return false; // write failed
    channel_idx++;
  }
  return true;
}

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
// Verify by content, not size alone -- re-derive the same record sequence
// from the host and compare every byte against what was actually read back
// from the reopened temp file, so a full-length wrong write (not just a
// truncated one) is caught too.
static bool verifyChannelRecords(File& file, DataStoreHost* host) {
  uint8_t channel_idx = 0;
  ChannelDetails ch;
  uint8_t expectUnused[4];
  memset(expectUnused, 0, 4);
  uint8_t readBuf[32];

  while (host->getChannelForSave(channel_idx, ch)) {
    if (file.read(readBuf, 4) != 4 || memcmp(readBuf, expectUnused, 4) != 0) return false;
    if (file.read(readBuf, 32) != 32 || memcmp(readBuf, ch.name, 32) != 0) return false;
    if (file.read(readBuf, 32) != 32 || memcmp(readBuf, ch.channel.secret, 32) != 0) return false;
    channel_idx++;
  }
  // confirm no trailing/extra bytes beyond the expected record sequence
  uint8_t probe;
  if (file.read(&probe, 1) != 0) return false;
  return true;
}
#endif

bool DataStore::saveChannels(DataStoreHost* host) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  FILESYSTEM* fs = _getContactsChannelsFS();
  const char* tmpName = "/channels2.tmp";

  fs->remove(tmpName); // clear any stale leftover from a prior interrupted attempt
  {
    File file = fs->open(tmpName, FILE_O_WRITE);
    if (!file) return false;
    bool ok = writeChannelRecords(file, host);
    file.close();
    if (!ok) { fs->remove(tmpName); return false; }
  }
  {
    File file = fs->open(tmpName, FILE_O_READ);
    if (!file) { fs->remove(tmpName); return false; }
    bool ok = verifyChannelRecords(file, host);
    file.close();
    if (!ok) { fs->remove(tmpName); return false; }
  }
  // Only now, with a verified-good temp file, replace the canonical file --
  // /channels2 is never touched (deleted, truncated, or opened for write)
  // until this exact point, so any failure above leaves it exactly as it
  // was before this call.
  if (!fs->rename(tmpName, "/channels2")) {
    fs->remove(tmpName);
    return false;
  }
  return true;
#else
  // Other platforms keep today's behavior unchanged (delete-then-write, no
  // atomicity) -- only the platform branch that actually gets hardened
  // changes here, matching this codebase's existing per-platform pattern.
  File file = openWrite(_getContactsChannelsFS(), "/channels2");
  if (!file) return false;
  bool ok = writeChannelRecords(file, host);
  file.close();
  return ok;
#endif
}

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)

#define MAX_ADVERT_PKT_LEN   (2 + 32 + PUB_KEY_SIZE + 4 + SIGNATURE_SIZE + MAX_ADVERT_DATA_SIZE)

struct BlobRec {
  uint32_t timestamp;
  uint8_t  key[7];
  uint8_t  len;
  uint8_t  data[MAX_ADVERT_PKT_LEN];
};

void DataStore::checkAdvBlobFile() {
  if (!_getContactsChannelsFS()->exists("/adv_blobs")) {
    File file = openWrite(_getContactsChannelsFS(), "/adv_blobs");
    if (file) {
      BlobRec zeroes;
      memset(&zeroes, 0, sizeof(zeroes));
      for (int i = 0; i < MAX_BLOBRECS; i++) {     // pre-allocate to fixed size
        file.write((uint8_t *) &zeroes, sizeof(zeroes));
      }
      file.close();
    }
  }
}

void DataStore::migrateToSecondaryFS() {
  // migrate old adv_blobs, contacts3 and channels2 files to secondary FS if they don't already exist
  if (!_fsExtra->exists("/adv_blobs")) {
    if (_fs->exists("/adv_blobs")) {
    File oldAdvBlobs = openRead(_fs, "/adv_blobs");
    File newAdvBlobs = openWrite(_fsExtra, "/adv_blobs");

    if (oldAdvBlobs && newAdvBlobs) {
      BlobRec rec;
      size_t count = 0;

      // Copy 20 BlobRecs from old to new
      while (count < 20 && oldAdvBlobs.read((uint8_t *)&rec, sizeof(rec)) == sizeof(rec)) {
        newAdvBlobs.seek(count * sizeof(BlobRec));
        newAdvBlobs.write((uint8_t *)&rec, sizeof(rec));
        count++;
      }
    }
    if (oldAdvBlobs) oldAdvBlobs.close();
    if (newAdvBlobs) newAdvBlobs.close();
    _fs->remove("/adv_blobs");
    }
  }
  if (!_fsExtra->exists("/contacts3")) {
    if (_fs->exists("/contacts3")) {
      File oldFile = openRead(_fs, "/contacts3");
      File newFile = openWrite(_fsExtra, "/contacts3");

      if (oldFile && newFile) {
        uint8_t buf[64];
        int n;
        while ((n = oldFile.read(buf, sizeof(buf))) > 0) {
          newFile.write(buf, n);
        }
      }
      if (oldFile) oldFile.close();
      if (newFile) newFile.close();
      _fs->remove("/contacts3");
    }
  }
  if (!_fsExtra->exists("/channels2")) {
    if (_fs->exists("/channels2")) {
      File oldFile = openRead(_fs, "/channels2");
      File newFile = openWrite(_fsExtra, "/channels2");

      if (oldFile && newFile) {
        uint8_t buf[64];
        int n;
        while ((n = oldFile.read(buf, sizeof(buf))) > 0) {
          newFile.write(buf, n);
        }
      }
      if (oldFile) oldFile.close();
      if (newFile) newFile.close();
      _fs->remove("/channels2");
    }
  }
  // cleanup nodes which have been testing the extra fs, copy _main.id and new_prefs back to primary
  if (_fsExtra->exists("/_main.id")) {
      if (_fs->exists("/_main.id")) {_fs->remove("/_main.id");}
      File oldFile = openRead(_fsExtra, "/_main.id");
      File newFile = openWrite(_fs, "/_main.id");

      if (oldFile && newFile) {
        uint8_t buf[64];
        int n;
        while ((n = oldFile.read(buf, sizeof(buf))) > 0) {
          newFile.write(buf, n);
        }
      }
      if (oldFile) oldFile.close();
      if (newFile) newFile.close();
      _fsExtra->remove("/_main.id");
  }
  if (_fsExtra->exists("/new_prefs")) {
    if (_fs->exists("/new_prefs")) {_fs->remove("/new_prefs");}
      File oldFile = openRead(_fsExtra, "/new_prefs");
      File newFile = openWrite(_fs, "/new_prefs");

      if (oldFile && newFile) {
        uint8_t buf[64];
        int n;
        while ((n = oldFile.read(buf, sizeof(buf))) > 0) {
          newFile.write(buf, n);
        }
      }
      if (oldFile) oldFile.close();
      if (newFile) newFile.close();
      _fsExtra->remove("/new_prefs");
  }
  // remove files from where they should not be anymore
  if (_fs->exists("/adv_blobs")) {
    _fs->remove("/adv_blobs");
  }
  if (_fs->exists("/contacts3")) {
    _fs->remove("/contacts3");
  }
  if (_fs->exists("/channels2")) {
    _fs->remove("/channels2");
  }
  if (_fsExtra->exists("/_main.id")) {
    _fsExtra->remove("/_main.id");
  }
  if (_fsExtra->exists("/new_prefs")) {
    _fsExtra->remove("/new_prefs");
  }
}

uint8_t DataStore::getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]) {
  File file = openRead(_getContactsChannelsFS(), "/adv_blobs");
  uint8_t len = 0;  // 0 = not found
  if (file) {
    BlobRec tmp;
    while (file.read((uint8_t *) &tmp, sizeof(tmp)) == sizeof(tmp)) {
      if (memcmp(key, tmp.key, sizeof(tmp.key)) == 0) {  // only match by 7 byte prefix
        len = tmp.len;
        memcpy(dest_buf, tmp.data, len);
        break;
      }
    }
    file.close();
  }
  return len;
}

bool DataStore::putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len) {
  if (len < PUB_KEY_SIZE+4+SIGNATURE_SIZE || len > MAX_ADVERT_PKT_LEN) return false;
  checkAdvBlobFile();
  File file = _getContactsChannelsFS()->open("/adv_blobs", FILE_O_WRITE);
  if (file) {
    uint32_t pos = 0, found_pos = 0;
    uint32_t min_timestamp = 0xFFFFFFFF;

    // search for matching key OR evict by oldest timestmap
    BlobRec tmp;
    file.seek(0);
    while (file.read((uint8_t *) &tmp, sizeof(tmp)) == sizeof(tmp)) {
      if (memcmp(key, tmp.key, sizeof(tmp.key)) == 0) {  // only match by 7 byte prefix
        found_pos = pos;
        break;
      }
      if (tmp.timestamp < min_timestamp) {
        min_timestamp = tmp.timestamp;
        found_pos = pos;
      }

      pos += sizeof(tmp);
    }

    memcpy(tmp.key, key, sizeof(tmp.key));  // just record 7 byte prefix of key
    memcpy(tmp.data, src_buf, len);
    tmp.len = len;
    tmp.timestamp = _clock->getCurrentTime();

    file.seek(found_pos);
    file.write((uint8_t *) &tmp, sizeof(tmp));

    file.close();
    return true;
  }
  return false; // error
}
bool DataStore::deleteBlobByKey(const uint8_t key[], int key_len) {
  return true; // this is just a stub on NRF52/STM32 platforms
}
#else
inline void makeBlobPath(const uint8_t key[], int key_len, char* path, size_t path_size) {
  char fname[18];
  if (key_len > 8) key_len = 8; // just use first 8 bytes (prefix)
  mesh::Utils::toHex(fname, key, key_len);
  sprintf(path, "/bl/%s", fname);
}

uint8_t DataStore::getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]) {
  char path[64];
  makeBlobPath(key, key_len, path, sizeof(path));

  if (_fs->exists(path)) {
    File f = openRead(_fs, path);
    if (f) {
      int len = f.read(dest_buf, 255); // currently MAX 255 byte blob len supported!!
      f.close();
      return len;
    }
  }
  return 0; // not found
}

bool DataStore::putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len) {
  char path[64];
  makeBlobPath(key, key_len, path, sizeof(path));

  File f = openWrite(_fs, path);
  if (f) {
    int n = f.write(src_buf, len);
    f.close();
    if (n == len) return true; // success!

    _fs->remove(path); // blob was only partially written!
  }
  return false; // error
}

bool DataStore::deleteBlobByKey(const uint8_t key[], int key_len) {
  char path[64];
  makeBlobPath(key, key_len, path, sizeof(path));

  _fs->remove(path);
  
  return true; // return true even if file did not exist
}
#endif

#ifdef ENABLE_MESSAGE_HISTORY
// Durable per-source message history -- see MsgLog.h for the record
// format/CRC32/encode-decode, and
// plans/channels-and-message-history.md's Part B for the full design this
// implements. Only ever defined for the NRF52_PLATFORM/STM32_PLATFORM
// build (ENABLE_MESSAGE_HISTORY is only set for wio-tracker-l1-promicro
// today), so this uses the same Adafruit_LittleFS-style API the rest of
// this file's NRF52/STM32 branches already use, with no separate platform
// #if needed here.

#define MSG_LOG_FILENAME "/msg_log"
#define MSG_LOG_RETRY_BACKOFF_MILLIS 30000UL

// DataStore has no Dispatcher base (that's MyMesh's inheritance chain), so
// it can't reuse Dispatcher::millisHasNowPassed()/futureMillis() directly
// -- these are the same wrap-safe pattern, reimplemented locally (2's
// complement subtraction handles millis() wraparound for any delta up to
// half the 32-bit range, same reasoning as the original).
static bool msgLogMillisHasNowPassed(uint32_t timestamp) {
  return (int32_t)(millis() - timestamp) > 0;
}
static uint32_t msgLogFutureMillis(uint32_t millis_from_now) {
  return millis() + millis_from_now;
}

static uint32_t msgLogSlotOffset(int slot) {
  return MSG_LOG_HEADER_SIZE + (uint32_t)slot * MSG_LOG_RECORD_SIZE;
}

// Field-by-field, matching every other loadX()/saveX() in this file --
// never a raw struct memcpy, since on-disk multi-byte fields are explicit
// little-endian and struct padding is compiler/target-dependent.
static bool msgLogWriteHeader(File& file) {
  uint8_t hdr[MSG_LOG_HEADER_SIZE];
  hdr[0] = (uint8_t)(MSG_LOG_MAGIC);
  hdr[1] = (uint8_t)(MSG_LOG_MAGIC >> 8);
  hdr[2] = (uint8_t)(MSG_LOG_MAGIC >> 16);
  hdr[3] = (uint8_t)(MSG_LOG_MAGIC >> 24);
  hdr[4] = MSG_LOG_FILE_VERSION;
  hdr[5] = (uint8_t)(MSG_LOG_RECORD_SIZE);
  hdr[6] = (uint8_t)(MSG_LOG_RECORD_SIZE >> 8);
  hdr[7] = (uint8_t)(MSG_LOG_SLOT_COUNT);
  hdr[8] = (uint8_t)(MSG_LOG_SLOT_COUNT >> 8);
  if (!file.seek(0)) return false;
  return file.write(hdr, MSG_LOG_HEADER_SIZE) == MSG_LOG_HEADER_SIZE;
}

// Returns false for any I/O failure (caller treats as transient) or a
// structurally-wrong header (caller treats as confirmed-incompatible);
// distinguished via the two out-parameters.
static bool msgLogReadAndValidateHeader(FILESYSTEM* fs, bool& out_io_ok, bool& out_confirmed_incompatible) {
  out_io_ok = false;
  out_confirmed_incompatible = false;

  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) return false; // doesn't exist -- caller creates it, not a validation failure

  uint8_t hdr[MSG_LOG_HEADER_SIZE];
  int n = file.read(hdr, MSG_LOG_HEADER_SIZE);
  if (n != MSG_LOG_HEADER_SIZE) {
    file.close();
    out_io_ok = true;
    out_confirmed_incompatible = true; // short file -- structurally wrong, not a transient read glitch
    return false;
  }

  uint32_t magic = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8) | ((uint32_t)hdr[2] << 16) | ((uint32_t)hdr[3] << 24);
  uint8_t file_format_version = hdr[4];
  uint16_t record_size = (uint16_t)hdr[5] | ((uint16_t)hdr[6] << 8);
  uint16_t slot_count = (uint16_t)hdr[7] | ((uint16_t)hdr[8] << 8);

  out_io_ok = true;
  if (magic != MSG_LOG_MAGIC || file_format_version != MSG_LOG_FILE_VERSION ||
      record_size != MSG_LOG_RECORD_SIZE || slot_count != MSG_LOG_SLOT_COUNT) {
    file.close();
    out_confirmed_incompatible = true;
    return false;
  }

  // also confirm total file size -- a truncated file with an otherwise
  // fine-looking header is still structurally wrong, not just "some slots
  // happen to read as empty."
  uint32_t expected_size = MSG_LOG_HEADER_SIZE + (uint32_t)MSG_LOG_SLOT_COUNT * MSG_LOG_RECORD_SIZE;
  uint32_t actual_size = file.size();
  file.close();
  if (actual_size != expected_size) {
    out_confirmed_incompatible = true;
    return false;
  }
  return true;
}

bool DataStore::msgLogCreateFile() {
  FILESYSTEM* fs = _getContactsChannelsFS();

  // Step 1: create/truncate.
  File file = openWrite(fs, MSG_LOG_FILENAME);
  if (!file) return false;

  // Step 2: 9 zero placeholder bytes (reads as "invalid magic" to anything
  // that looks before step 5 completes).
  uint8_t zero_hdr[MSG_LOG_HEADER_SIZE];
  memset(zero_hdr, 0, sizeof(zero_hdr));
  if (file.write(zero_hdr, MSG_LOG_HEADER_SIZE) != MSG_LOG_HEADER_SIZE) {
    file.close();
    return false;
  }

  // Step 3: append slot_count*record_size zero bytes (preallocated slots),
  // in chunks rather than one giant buffer.
  uint8_t zero_chunk[MSG_LOG_RECORD_SIZE];
  memset(zero_chunk, 0, sizeof(zero_chunk));
  for (int i = 0; i < MSG_LOG_SLOT_COUNT; i++) {
    if (file.write(zero_chunk, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) {
      file.close();
      return false;
    }
  }

  // Step 4.
  file.flush();

  // Step 5: seek to 0, write the real header, flush, close.
  bool ok = msgLogWriteHeader(file);
  file.flush();
  file.close();
  return ok;
}

bool DataStore::msgLogScanMaxRecordId() {
  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) return false;

  uint64_t max_id = 0;
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) { file.close(); return false; }
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) { file.close(); return false; }
    MsgLogRecord rec;
    if (decodeMsgLogRecord(buf, rec) && rec.record_id > max_id) max_id = rec.record_id;
  }
  file.close();
  _msgLogNextId = max_id + 1; // fresh device (no valid records) starts at 1
  return true;
}

bool DataStore::ensureMessageStoreReady() {
  if (_msgLogState == MsgLogState::READY) return true;
  if (_msgLogState == MsgLogState::UNAVAILABLE) {
    if (!msgLogMillisHasNowPassed(_msgLogRetryAfterMillis)) return false;
    // fall through and retry
  }

  FILESYSTEM* fs = _getContactsChannelsFS();
  bool io_ok, confirmed_incompatible;
  bool header_ok = false;

  if (!fs->exists(MSG_LOG_FILENAME)) {
    header_ok = msgLogCreateFile();
    io_ok = header_ok; // creation failure here is treated as transient (retry later), not confirmed-incompatible
  } else {
    header_ok = msgLogReadAndValidateHeader(fs, io_ok, confirmed_incompatible);
    if (!header_ok && io_ok && confirmed_incompatible) {
      // Confirmed structurally wrong (not a transient read failure) --
      // reinitialize. Acceptable data loss, matching adv_blobs'
      // checkAdvBlobFile()-style precedent for this store.
      header_ok = msgLogCreateFile();
    }
  }

  if (!header_ok) {
    _msgLogState = MsgLogState::UNAVAILABLE;
    _msgLogRetryAfterMillis = msgLogFutureMillis(MSG_LOG_RETRY_BACKOFF_MILLIS);
    return false;
  }

  if (!msgLogScanMaxRecordId()) {
    _msgLogState = MsgLogState::UNAVAILABLE;
    _msgLogRetryAfterMillis = msgLogFutureMillis(MSG_LOG_RETRY_BACKOFF_MILLIS);
    return false;
  }

  _msgLogState = MsgLogState::READY;
  return true;
}

bool DataStore::msgLogWriteRecordAtSlot(int slot, uint8_t version, const MsgLogRecord& rec) {
  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_WRITE);
  if (!file) return false;

  uint8_t buf[MSG_LOG_RECORD_SIZE];
  encodeMsgLogRecord(buf, version, rec);
  uint32_t offset = msgLogSlotOffset(slot);

  // Phase 1: invalidate (version=0) first -- matters for overwrite/eviction,
  // not just fresh slots, since a slot being evicted already holds a
  // structurally-valid older record.
  uint8_t zero = 0;
  bool ok = file.seek(offset) && (file.write(&zero, 1) == 1);
  file.flush();

  // Phase 2: everything else (bytes [1, RECORD_SIZE) of the encoded buffer).
  if (ok) {
    ok = file.seek(offset + 1) && (file.write(&buf[1], MSG_LOG_RECORD_SIZE - 1) == (size_t)(MSG_LOG_RECORD_SIZE - 1));
    file.flush();
  }

  // Phase 3: commit -- write the real version byte last.
  if (ok) {
    ok = file.seek(offset) && (file.write(&buf[0], 1) == 1);
    file.flush();
  }

  file.close();
  return ok;
}

bool DataStore::msgLogReadRecordAtSlot(int slot, MsgLogRecord& out) {
  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) return false;

  uint8_t buf[MSG_LOG_RECORD_SIZE];
  bool ok = file.seek(msgLogSlotOffset(slot)) && (file.read(buf, MSG_LOG_RECORD_SIZE) == MSG_LOG_RECORD_SIZE);
  file.close();
  if (!ok) return false;

  return decodeMsgLogRecord(buf, out);
}

bool DataStore::msgLogScanForAppend(const MsgLogKey& key, MsgLogScanResult& out) {
  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) return false;

  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) { file.close(); return false; }
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) { file.close(); return false; }

    MsgLogRecord rec;
    if (!decodeMsgLogRecord(buf, rec)) {
      if (out.empty_slot < 0) out.empty_slot = slot;
      continue;
    }

    bool is_cli = (rec.txt_type == TXT_TYPE_CLI_DATA);
    bool is_pending = (rec.flags & MSG_LOG_FLAG_PENDING_SYNC) != 0;
    bool same_key = msgLogKeyEquals(rec.key, key);

    if (!is_cli && same_key) {
      out.per_source_visible_count++;
      if (!is_pending && (out.per_source_cleared_slot < 0 || rec.record_id < out.per_source_cleared_id)) {
        out.per_source_cleared_slot = slot;
        out.per_source_cleared_id = rec.record_id;
      }
      if (out.per_source_any_slot < 0 || rec.record_id < out.per_source_any_id) {
        out.per_source_any_slot = slot;
        out.per_source_any_id = rec.record_id;
      }
    }

    if (is_cli) {
      if (!is_pending) {
        if (out.global_cleared_cli_slot < 0 || rec.record_id < out.global_cleared_cli_id) {
          out.global_cleared_cli_slot = slot;
          out.global_cleared_cli_id = rec.record_id;
        }
      } else {
        if (out.global_pending_cli_slot < 0 || rec.record_id < out.global_pending_cli_id) {
          out.global_pending_cli_slot = slot;
          out.global_pending_cli_id = rec.record_id;
        }
      }
    } else {
      if (!is_pending) {
        if (out.global_cleared_visible_slot < 0 || rec.record_id < out.global_cleared_visible_id) {
          out.global_cleared_visible_slot = slot;
          out.global_cleared_visible_id = rec.record_id;
        }
      } else {
        if (out.global_pending_visible_slot < 0 || rec.record_id < out.global_pending_visible_id) {
          out.global_pending_visible_slot = slot;
          out.global_pending_visible_id = rec.record_id;
        }
      }
    }
  }
  file.close();
  return true;
}

bool DataStore::appendMessage(const MsgLogKey& key, uint32_t timestamp, uint8_t path_len,
                               uint8_t txt_type, int8_t snr, const uint8_t* extra, uint8_t extra_len,
                               const char* origin, const char* text, uint8_t text_len,
                               bool outgoing, uint64_t& out_record_id) {
  out_record_id = 0;
  if (!ensureMessageStoreReady()) return false;

  MsgLogScanResult scan;
  if (!msgLogScanForAppend(key, scan)) {
    _msgLogState = MsgLogState::UNAVAILABLE;
    _msgLogRetryAfterMillis = msgLogFutureMillis(MSG_LOG_RETRY_BACKOFF_MILLIS);
    return false;
  }

  bool is_cli = (txt_type == TXT_TYPE_CLI_DATA);
  int target_slot = -1;

  // Mechanism 1: per-source visible cap -- takes priority over "is there a
  // free slot," so no single source can starve every other source's
  // share just because the file overall isn't full yet.
  if (!is_cli && scan.per_source_visible_count >= MSG_LOG_PER_SOURCE_CAP) {
    target_slot = (scan.per_source_cleared_slot >= 0) ? scan.per_source_cleared_slot : scan.per_source_any_slot;
  }

  // Otherwise: a genuinely empty slot.
  if (target_slot < 0 && scan.empty_slot >= 0) {
    target_slot = scan.empty_slot;
  }

  // Mechanism 2: global slot-pressure eviction, strict order, only once
  // neither of the above applied.
  if (target_slot < 0) {
    if (scan.global_cleared_cli_slot >= 0) target_slot = scan.global_cleared_cli_slot;
    else if (scan.global_pending_cli_slot >= 0) target_slot = scan.global_pending_cli_slot;
    else if (scan.global_cleared_visible_slot >= 0) target_slot = scan.global_cleared_visible_slot;
    else if (scan.global_pending_visible_slot >= 0) target_slot = scan.global_pending_visible_slot;
  }

  if (target_slot < 0) return false; // shouldn't happen -- file has SLOT_COUNT slots and we just scanned all of them

  // record_id is consumed unconditionally, even if the write below then
  // fails -- a failed append just leaves this id unassociated with any
  // record; the next successful append gets a strictly higher one.
  uint64_t record_id = _msgLogNextId++;

  MsgLogRecord rec;
  memset(&rec, 0, sizeof(rec));
  rec.record_id = record_id;
  rec.key = key;
  rec.timestamp = timestamp;
  rec.path_len = path_len;
  rec.txt_type = txt_type;
  rec.snr = snr;
  rec.extra_len = extra_len;
  if (extra_len > 0 && extra != nullptr) memcpy(rec.extra, extra, extra_len < MSG_LOG_EXTRA_LEN ? extra_len : MSG_LOG_EXTRA_LEN);
  StrHelper::strncpy(rec.origin, origin, sizeof(rec.origin));
  rec.origin_len = (uint8_t)strnlen(rec.origin, MSG_LOG_ORIGIN_LEN);
  uint8_t clamped_text_len = text_len > MSG_LOG_TEXT_LEN ? MSG_LOG_TEXT_LEN : text_len;
  memcpy(rec.text, text, clamped_text_len);
  rec.text_len = clamped_text_len;
  rec.flags = MSG_LOG_FLAG_PENDING_SYNC | (outgoing ? MSG_LOG_FLAG_OUTGOING : 0);

  if (!msgLogWriteRecordAtSlot(target_slot, /*version=*/1, rec)) {
    return false; // record_id still consumed, per the design above
  }

  out_record_id = record_id;
  return true;
}

bool DataStore::getVisibleMessagePage(const MsgLogKey& key, int start, MsgLogRecord out[],
                                       int max_out, int& out_filled, int& out_total_visible) {
  out_filled = 0;
  out_total_visible = 0;
  if (!ensureMessageStoreReady()) return false;
  if (start < 0 || max_out < 0) return false;

  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) {
    _msgLogState = MsgLogState::UNAVAILABLE;
    _msgLogRetryAfterMillis = msgLogFutureMillis(MSG_LOG_RETRY_BACKOFF_MILLIS);
    return false;
  }

  // Collect every visible (non-CLI) record for this key from one snapshot
  // pass, then sort by record_id descending -- MSG_LOG_SLOT_COUNT is small
  // (tens, not thousands), so an insertion-sorted fixed array here is
  // simpler and cheap enough rather than a second file pass.
  // static, not stack-local: sizeof(MsgLogRecord)*MSG_LOG_SLOT_COUNT is
  // ~6 KiB, too large to risk on an embedded task stack (this codebase's
  // own convention for sizeable scratch buffers -- see out_frame/cmd_frame
  // in MyMesh -- is static/member storage, not stack locals). Safe as
  // `static` specifically because this is a leaf, non-reentrant call in
  // single-threaded firmware, not because of any thread-safety guarantee.
  static MsgLogRecord matches[MSG_LOG_SLOT_COUNT];
  int n = 0;
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) { file.close(); return false; }
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) { file.close(); return false; }
    MsgLogRecord rec;
    if (!decodeMsgLogRecord(buf, rec)) continue;
    if (rec.txt_type == TXT_TYPE_CLI_DATA) continue;
    if (!msgLogKeyEquals(rec.key, key)) continue;

    // insertion sort, descending by record_id
    int pos = n;
    while (pos > 0 && matches[pos - 1].record_id < rec.record_id) {
      matches[pos] = matches[pos - 1];
      pos--;
    }
    matches[pos] = rec;
    n++;
  }
  file.close();

  out_total_visible = n;
  if (start >= n) { out_filled = 0; return true; } // scrolled past the end -- not an error

  int filled = 0;
  for (int i = start; i < n && filled < max_out; i++, filled++) {
    out[filled] = matches[i];
  }
  out_filled = filled;
  return true;
}

bool DataStore::getNextPendingSyncMessage(MsgLogRecord& out) {
  if (!ensureMessageStoreReady()) return false;

  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) return false;

  bool found = false;
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) { file.close(); return false; }
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) { file.close(); return false; }
    MsgLogRecord rec;
    if (!decodeMsgLogRecord(buf, rec)) continue;
    if (!(rec.flags & MSG_LOG_FLAG_PENDING_SYNC)) continue;
    if (!found || rec.record_id < out.record_id) {
      out = rec;
      found = true;
    }
  }
  file.close();
  return found;
}

int DataStore::countPendingSyncMessages() {
  if (!ensureMessageStoreReady()) return 0;

  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_READ);
  if (!file) return 0;

  int count = 0;
  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) break;
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) break;
    MsgLogRecord rec;
    if (!decodeMsgLogRecord(buf, rec)) continue;
    if (rec.flags & MSG_LOG_FLAG_PENDING_SYNC) count++;
  }
  file.close();
  return count;
}

bool DataStore::clearPendingSync(uint64_t record_id) {
  if (!ensureMessageStoreReady()) return false;

  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_WRITE);
  if (!file) return false;

  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) { file.close(); return false; }
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) { file.close(); return false; }
    MsgLogRecord rec;
    if (!decodeMsgLogRecord(buf, rec)) continue;
    if (rec.record_id != record_id) continue;

    // Re-verify record_id still matches right before mutating (defense in
    // depth against acting on a slot that got evicted/reused between the
    // scan above and this write -- both happen inside this same function
    // call, on the single open file handle, so this is a redundant-but-cheap
    // safety check, not a real race in this single-threaded firmware).
    uint8_t flags = rec.flags & (uint8_t)~MSG_LOG_FLAG_PENDING_SYNC;
    bool ok = file.seek(msgLogSlotOffset(slot) + 5 /* OFF_FLAGS, see MsgLog.cpp */) && (file.write(&flags, 1) == 1);
    file.flush();
    file.close();
    return ok;
  }
  file.close();
  return true; // record_id not found -- no-op, not an error
}

bool DataStore::deleteMessage(uint64_t record_id) {
  if (!ensureMessageStoreReady()) return false;

  FILESYSTEM* fs = _getContactsChannelsFS();
  File file = fs->open(MSG_LOG_FILENAME, FILE_O_WRITE);
  if (!file) return false;

  uint8_t buf[MSG_LOG_RECORD_SIZE];
  for (int slot = 0; slot < MSG_LOG_SLOT_COUNT; slot++) {
    if (!file.seek(msgLogSlotOffset(slot))) { file.close(); return false; }
    if (file.read(buf, MSG_LOG_RECORD_SIZE) != MSG_LOG_RECORD_SIZE) { file.close(); return false; }
    MsgLogRecord rec;
    if (!decodeMsgLogRecord(buf, rec)) continue;
    if (rec.record_id != record_id) continue;

    // Single-byte version=0 write -- the same "invalidate" phase
    // msgLogWriteRecordAtSlot() already relies on for eviction/overwrite,
    // just without a following write of a replacement record. Immediately
    // drops out of the next getVisibleMessagePage() scan and becomes an
    // empty_slot candidate for appendMessage().
    uint8_t zero = 0;
    bool ok = file.seek(msgLogSlotOffset(slot)) && (file.write(&zero, 1) == 1);
    file.flush();
    file.close();
    return ok;
  }
  file.close();
  return true; // record_id not found -- no-op, not an error
}
#endif
