#pragma once

#include <stdint.h>

// Snapshot of the LoRa radio presets MeshCore's phone app fetches live from
// https://api.meshcore.nz/api/v1/config ("suggested_radio_settings.entries")
// -- taken 2026-07-15. That API is managed externally (not part of this
// firmware repo, per meshcore-dev/MeshCore#1700) and can change without
// notice; this handheld has no general internet access to re-fetch it, so
// this is a fixed snapshot, not a live list. Restricted to the 868 MHz
// entries relevant to this board's region -- see the API response directly
// if you ever want to add more (other bands/countries).
struct RadioPreset {
  const char* name;
  float freq;   // MHz
  float bw;     // kHz
  uint8_t sf;
  uint8_t cr;
};

static const RadioPreset RADIO_PRESETS[] = {
  { "EU/UK (Narrow)",          869.618f, 62.5f,  8,  8 },
  { "EU/UK (Deprecated)",      869.525f, 250.0f, 11, 5 },
  { "Netherlands",             869.618f, 62.5f,  7,  5 },
  { "Czech Republic (Narrow)", 869.432f, 62.5f,  7,  5 },
  { "Portugal 868",            869.618f, 62.5f,  7,  6 },
  { "Switzerland",             869.618f, 62.5f,  8,  8 },
};
static const int RADIO_PRESETS_COUNT = sizeof(RADIO_PRESETS) / sizeof(RADIO_PRESETS[0]);
