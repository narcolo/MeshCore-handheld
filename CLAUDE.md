# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What is MeshCore

MeshCore is a lightweight, portable C++ library for multi-hop packet routing on embedded systems using LoRa and packet radios. It enables decentralized mesh networking without internet infrastructure, targeting devices like Heltec, RAK Wireless, LilyGo, and others. The primary build tool is **PlatformIO**, and there are 69 firmware variants across 4 hardware architectures (ESP32, nRF52, RP2040, STM32).

## Build Commands

```bash
# List all 69 available build targets
sh build.sh list

# Build a single firmware
sh build.sh build-firmware <target>
sh build.sh build-firmware Heltec_v3_repeater

# Build all targets matching a pattern (case-insensitive)
sh build.sh build-matching-firmwares RAK_4631

# Build firmware categories
sh build.sh build-companion-firmwares
sh build.sh build-repeater-firmwares
sh build.sh build-room-server-firmwares
sh build.sh build-firmwares   # all

# Environment variables
FIRMWARE_VERSION=v1.0.0 sh build.sh build-firmware <target>
DISABLE_DEBUG=1 sh build.sh build-firmware <target>  # strips MESH_DEBUG, MESH_PACKET_LOGGING, etc.
```

Compiled binaries land in `./out/` (`.bin`, `.uf2`, `.hex`, or `.zip` depending on platform).

There are **no automated unit tests** — successful compilation across representative platforms is the primary validation. The CI (`pr-build-check.yml`) builds 8+ representative targets on PRs to `main`/`dev`.

## Code Style

Enforced via `.clang-format`:
- 2-space indentation, no tabs
- `camelCase` for functions/variables, `UpperCamelCase` for classes, `ALL_CAPS` for `#define`s
- **Do NOT retroactively reformat** files — only format code you've changed

Design constraints:
- **No dynamic memory allocation** after `setup()`/`begin()` — think embedded, not high-level
- Avoid unnecessary abstraction layers; keep it simple

## Contribution Rules

- PRs should target the `dev` branch, not `main`
- Small fixes: direct PR. Major features: open an issue first
- New features should include example sketches
- Add `🤖🤖` to a PR title for automated fast-track merging

## Architecture

### Core Class Hierarchy

```
Radio (abstract)          ← platform-specific LoRa driver (via RadioLib)
  └─ Dispatcher           ← packet TX/RX scheduling, duty cycle, CAD
       └─ Mesh            ← multi-hop routing logic; subclassed by applications
            └─ BaseChatMesh  ← messaging, ACL, group channels
```

### Key Classes

**`Packet`** (`src/Packet.h/cpp`) — 184-byte max payload. Two route types: FLOOD and DIRECT. Payload type byte determines handler (TEXT_MSG, ADVERT, GROUP_TXT, ACK, PATH, TRACE, MULTIPART, etc.). Path is encoded as 1–3 byte hashes per hop.

**`Dispatcher`** (`src/Dispatcher.h/cpp`) — manages radio I/O, TX scheduling with collision avoidance, Channel Activity Detection (CAD), duty cycle budgeting, and error/statistics tracking.

**`Mesh`** (`src/Mesh.h`) — extends Dispatcher with routing decisions (flood vs. direct vs. zero-hop). Virtual callbacks for subclasses: `onPeerDataRecv()`, `onGroupDataRecv()`, `onAdvertRecv()`, `onPathRecv()`, `onTraceRecv()`. Packet factories: `createAdvert()`, `createDatagram()`, `createGroupDatagram()`.

**`Identity` / `LocalIdentity`** (`src/Identity.h/cpp`) — Ed25519 key pairs. `Identity` is a verified public key (32 bytes); `LocalIdentity` holds the private key and can sign/perform ECDH. The first byte (or `PATH_HASH_SIZE` bytes) of the identity hash drives routing.

**`BaseChatMesh`** (`src/helpers/BaseChatMesh.h/cpp`) — most complex helper (~33 KB); implements chat, contact list, ACL, group channels. Built on top of `Mesh`.

**`CommonCLI`** (`src/helpers/CommonCLI.h/cpp`) — serial command-line interface (~40 KB) shared across firmware types.

### Abstractions (defined in `src/MeshCore.h`)

- `MainBoard` — voltage, temperature, reboot, sleep, GPIO, OTA
- `RTCClock` — UNIX epoch time
- `MillisecondClock` — local tick counter
- `RNG` — random number generator

### Typical Firmware Loop

```
setup()  → radio init → identity load/create → Mesh::begin()
loop()   → Mesh::loop() → Dispatcher::loop()
         → recvRaw() → onRecvPacket() → routing decision
         → forward / deliver to application callbacks
         → handleCommand() (CLI)
```

### Crypto Stack

AES-128 (payload encryption), Ed25519 (identity/signing), SHA-256 (hashing) via the `Crypto` library. Private key import/export is disabled by default via build flags.

## Build Configuration System

`platformio.ini` defines base configs (`esp32_base`, `nrf52_base`, `rp2040_base`, `stm32_base`). Each of the 69 variants lives in `variants/<name>/platformio.ini` and inherits a base config, then sets device-specific pins, radio parameters, and display drivers. Common build flags:

```ini
-D LORA_FREQ=869.618        # LoRa frequency (MHz); default is EU ISM band
-D LORA_BW=62.5             # Bandwidth (kHz)
-D LORA_SF=8                # Spreading factor
-D MESH_DEBUG=1             # Verbose logging (stripped when DISABLE_DEBUG=1)
-D DISPLAY_CLASS=SSD1306Display
-D ADMIN_PASSWORD="password"
```

## Key Source Locations

| Path | Purpose |
|------|---------|
| `src/Mesh.cpp` | Core routing logic (~26 KB) |
| `src/helpers/BaseChatMesh.cpp` | Chat/messaging implementation (~33 KB) |
| `src/helpers/CommonCLI.cpp` | Serial CLI shared by all firmware types (~40 KB) |
| `src/helpers/RegionMap.cpp` | Frequency region configuration |
| `src/helpers/radiolib/` | RadioLib radio driver wrappers |
| `src/helpers/esp32/` | ESP32-specific: WiFi, BLE, ESPNow |
| `src/helpers/bridges/` | RS232 and ESPNow transport bridges |
| `examples/companion_radio/` | Most complex example: BLE/WiFi/USB companion device |
| `variants/` | 69 device-specific PlatformIO configs |
