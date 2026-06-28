# microReticulum_Firmware

Fork of RNode_Firmware with integration of the [microReticulum](https://github.com/attermann/microReticulum) Network Stack to implement a completeley self-contained standalone Reticulum node.

## Installation

This firmware can be easily installed on devices in the same way as RNode using the new `fw-url` switch to `rnodeconf` which allows firmware images to be pulled from an alternate repository. RNS may need to be updated to the latest version to use this new switch.

The latest version of this firmware can be installed in the usual RNode way with the following command:
```
rnodeconf --autoinstall --fw-url https://github.com/attermann/microReticulum_Firmware/releases/
```

NOTE: If re-installing a new build of the same version installed previously, be sure to clear the rnodeconf cache first to force it to download the very latest.
```
rnodeconf --clear-cache
```

## Enabling Transport Mode

By default this firmware will operate just like any other RNode firmware allowing it to be used as just a radio by RNS installed on an attached machine.

To enable `Transport Mode` using the RNS embedded on the device, the device must be switched to TNC mode using a command like the following:
```
rnodeconf --tnc --freq 915000000 --bw 125000 --sf 8 --cr 5 --txp 17 /dev/ttyACM0
```
When in `Transport Mode`, the device will display "TRANSPORT" across the top of the AirTime panel of the display to indicate that the embedded RNS is active and routing packets.

Note that at the present time, when in TNC mode this firmware does not operate like a regular RNode does when in TNC mode due to logging from the embedded RNS that is output on the serial port. This can clobber KISS communication from the attached machine so do not attempt to attach another RNS to the device while in this mode. On the plus side, there is extensive logging available on the serial port to observe the embedded RNS in action and to aid in troubleshooting.

## Supported Hardware

### Seeed XIAO nRF52840 + Wio-SX1262

The [Seeed XIAO nRF52840](https://wiki.seeedstudio.com/XIAO_BLE/) paired with the [Wio-SX1262 expansion board](https://wiki.seeedstudio.com/wio_sx1262_with_xiao_nrf52840_kit/) is a compact, low-power LoRa node well suited for deployment as a standalone Reticulum transport/repeater.

**Pin mapping (do not modify — consumed by radio):**

| Function | Arduino pin | nRF52840 GPIO |
|----------|-------------|---------------|
| RF switch (RXEN) | D5 | P0.05 |
| Radio reset | D2 | P0.28 |
| SPI CS | D4 | P0.04 |
| SPI SCK | D8 | P1.13 |
| SPI MOSI | D10 | P1.15 |
| SPI MISO | D9 | P1.14 |
| BUSY | D3 | P0.29 |
| DIO1 / IRQ | D1 | P0.03 |

Free GPIO for external use: D0, D6, D7.

**PlatformIO environments:**

| Environment | Description |
|-------------|-------------|
| `xiao_nrf52840` | Standard build — continuous RX, ~10 mA |
| `xiao_nrf52840_lowpower` | Low-power build — 7 ms RX / 50 ms sleep, ~500 µA (requires ≥32 symbol preamble on transmitters) |

**Build and flash:**

The Seeed platform is downloaded automatically on the first build.
```
pio run -e xiao_nrf52840
```

Flashing uses the nRF52 UF2 DFU bootloader. Double-tap the reset button on the XIAO to enter bootloader mode (the LED pulses slowly), then upload:
```
pio run -e xiao_nrf52840 -t upload
```
The post-upload script automatically provisions the EEPROM and writes the firmware hash via `rnodeconf`.

**Configuration:**

For standalone TNC / transport mode:
```
rnodeconf /dev/ttyACM0 --tnc --freq 869525000 --bw 125000 --sf 8 --cr 5 --txp 14
```

For host-controlled mode (attached RNS / meshchat):
```
rnodeconf /dev/ttyACM0 --normal
```

Verify with:
```
rnodeconf /dev/ttyACM0 --info
```

The onboard red LED indicates radio state: briefly lit on RX/TX activity in HOST mode; lit while the channel is sensed busy (CSMA) in TNC mode.

**Flash storage and RNS persistence:**

The nRF52840 has 1 MB of internal flash, but the Adafruit nRF52 BSP hard-codes the LittleFS filesystem region (`InternalFileSystem`) to only 28 KB. This severely limits how many RNS paths and announces microReticulum can persist across reboots.

This fork works around the limitation with a pre-build patcher in `extra_script.py`. At every build, `patch_internalfs_for_xiao()` locates `InternalFileSystem.cpp` inside the PlatformIO package cache and rewrites two `#define`s to enlarge the region to 128 KB (32 × 4096-byte pages):

```
LFS_FLASH_ADDR:       0xED000 → 0xD4000
LFS_FLASH_TOTAL_SIZE: 7 pages → 32 pages  (28 KB → 128 KB)
```

The resulting flash layout (with S140 v7.3.0 SoftDevice):

| Region | Address range | Size |
|---|---|---|
| MBR | `0x00000`–`0x01000` | 4 KB |
| SoftDevice S140 | `0x01000`–`0x27000` | 152 KB |
| Application | `0x27000`–`0xD4000` | 692 KB |
| LittleFS (InternalFS) | `0xD4000`–`0xF4000` | **128 KB** |
| Bootloader | `0xF4000`–`0x100000` | 48 KB |

The patch is idempotent — it skips cleanly on subsequent builds once applied, backs up the original file to `InternalFileSystem.cpp.xiao.orig`, and raises an error if the BSP changes in a way that breaks the regex so the failure is explicit rather than silent. The region size is configurable via `-DXIAO_INTERNALFS_PAGES=N` (supported values: 7, 16, 32, 64).

With 128 KB available, the path table cap is raised to 100 entries (`-DRNS_PATH_TABLE_MAX=100`) — the nRF52840 boots using ~42 KB of its 237 KB RAM, leaving ample headroom. The firmware prints the mounted filesystem size at INFO level on boot:

```
Total flash: 131072 bytes
Free flash:  130048 bytes
```

Connect a serial monitor after flashing to confirm the new region is in use.

**Notes:**
- The Seeed bootloader does not write the image size at the Adafruit nRF52 `IMG_SIZE_START` address, so `VALIDATE_FIRMWARE` is disabled for this board to prevent the firmware hash check from failing.
- No dedicated `rnodeconf` product/model ID exists for the XIAO nRF52840 yet; the RAK4631 bytes (`0x10`/`0x12`) are reused during provisioning.
- PlatformIO's USB HWID auto-detection crashes on the Seeed platform (the XIAO enumerates as `0x2886:0x0045`, which is absent from the board JSON's hwid list). `upload_port = /dev/ttyACM0` is pinned in the env to bypass this; the board's `use_1200bps_touch` setting still triggers DFU automatically on upload.

## Build Dependencies

Build environment is configured for use in [VSCode](https://code.visualstudio.com/) and [PlatformIO](https://platformio.org/).

## Building from Source

Building and uploading to hardware is simple through the VSCode PlatformIO IDE
- Install VSCode and PlatformIO
- Clone this repo
- Launch PlatformIO and load repo
- In PlatformIO, select the environment for intended board
- Build, Upload, and Monitor to observe application logging

Uploading to devices requires access to the `rnodeconf` utility included in the official [Reticulum](https://github.com/markqvist/Reticulum) distribution to update the device firmware hash. Without this step the device will report invalid firmware and will fail to fully initialize.

Instructions for command line builds and packaging for firmware distribution.

## Build Options

- `-DHAS_RNS` Used to enable the microReticulum RNS stack and transport node.
- `-DUDP_TRANSPORT` Used to enable WiFi connection (when configured through `rnodeconf` as an additional transport medium (currently hard-coded to use port 4242).
- `-DXIAO_INTERNALFS_PAGES=N` *(XIAO nRF52840 only)* Sets the number of 4096-byte pages reserved for the LittleFS region. Supported values: `7` (28 KB, BSP default), `16` (64 KB), `32` (128 KB, default in this fork), `64` (256 KB). Larger values trade application flash for persistence capacity.
- `-DURTN_PATH_TABLE_MAX_RECS=N` Sets the maximum number of RNS path table entries held in RAM and persisted to flash (default: `100`). Passed directly to `RNS::Transport::path_table_maxsize()` at startup.

## PlatformIO Command Line

Clean all environments (boards):
```
pio run -t clean
```

Full Clean (including libdeps) all environments (boards):
```
pio run -t fullclean
```

Build a single environment (board):
```
pio run -e ttgo-t-beam
pio run -e wiscore_rak4631
pio run -e xiao_nrf52840
```

Build and upload a single environment (board):
```
pio run -e ttgo-t-beam -t upload
pio run -e wiscore_rak4631 -t upload
pio run -e xiao_nrf52840 -t upload
```

Build and package a single environment (board):
```
pio run -e ttgo-t-beam -t package
pio run -e wiscore_rak4631 -t package
pio run -e xiao_nrf52840 -t package
```

Build all environments (boards):
```
pio run
```

Build and package all environments (boards):
```
pio run -t package
```

Write version info:
  python release_hashes.py > Release/release.json

## Firmware Release

New firmware release procedure:

  1. Ensure that microReticulum repo is updated for build (and package versioning is incremented if changed)

  2. Shutdown microReticulum_Firmware project in IDE (if open)

  3. Clean build directory
     ```
     pio run -t fullclean
     ```

  4. Clean release directory
     ```
     rm Release/release.json
     ```

  5. Build new releases
     ```
     pio run -t package
     ```

  6. Upload all files (except README.md and esptool) to github release

## Provisioning System and RNode Console

This firmware adds a structured **Provisioning** subsystem on top of the legacy RNode KISS protocol and a single-page web app — the **RNode Console** — that drives it. Together they replace ad-hoc `rnodeconf` invocations for day-to-day setup and give the same view of a node whether you are sitting next to it with a USB cable or several LoRa hops away.

For an end-user walkthrough (including remote management and per-transport caveats) see [docs/Provisioning.md](docs/Provisioning.md).

### Provisioning subsystem

The Provisioning subsystem is a typed, namespaced configuration engine running inside the embedded microReticulum stack. Each settable item (LoRa interface mode, NomadNet site name, KISS-framed logging, etc.) is declared as a field with a type, flags (`LIVE_APPLY`, `REBOOT_REQUIRED`, `READ_ONLY`, `WRITE_ONLY`, `SECRET`), and a setter/getter. Live metrics (radio link, channel utilisation, RNS destination hashes, WiFi info) are surfaced through the same engine as read-only fields. A draft/commit model — `SetState` → `Commit` (or `Discard`) — means changes are staged before they touch the device, with reboot-required changes flagged separately. Persisted state is stored in MsgPack files alongside Reticulum's path table. See `Provisioning.h` / `Provisioning.cpp` and the `RNS_USE_PROVISIONING` / `RNS_ENABLE_REMOTE_PROVISIONING` build flags for the wire protocol.

Crucially, the same wire protocol is available **locally** (KISS-framed over USB / BLE / WiFi WebSocket) and **remotely** (carried over a Reticulum Link to the node's `rnstransport.remote.management` destination), so the node can be configured from anywhere it can be reached on the mesh.

### RNode Console (web UI)

The RNode Console is a single-page web app (sources in `webconsole/index.html`, packaged delivery artifact in `Release/console.html`) that speaks the Provisioning protocol directly from the browser. It runs entirely client-side — no backend other than the node itself. Open `Release/console.html` from disk (or host it from any static web server) and pick a transport:

| Transport | Use case | Requires |
|-----------|----------|----------|
| **Serial** | Direct USB connection (sitting at the node) | Chrome / Edge with Web Serial |
| **Bluetooth** | BLE-equipped boards in range | Chrome / Edge with Web Bluetooth |
| **WebSocket** | Node on the LAN over WiFi | Node in WiFi STA/AP mode and reachable on port 81 (embedded) / 8080 (native) |
| **RNS (via MeshChatX)** | Remote node anywhere on the Reticulum mesh | A locally running [MeshChatX](https://meshtastic.org/) instance exposing the `rns.link.*` WebSocket API |

Features available through the Console:

- **Node Status** — live radio link metrics (RSSI, SNR, noise floor), channel utilisation, PHY parameters, CSMA, battery / temperature, device info (board / platform / MCU / firmware), and Danger Zone actions (Reboot, Factory reset).
- **Node Config** — legacy RNode opcodes (radio, Bluetooth, WiFi, display, EEPROM) using the same KISS commands `rnodeconf` issues, exposed in a structured form with set-only badges where the firmware has no read counterpart.
- **Transport Config** — the live Provisioning namespace tree (Reticulum, Transport, General, Metrics, optional Radio) rendered from the schema the device advertises. Edits are staged in a per-namespace draft and saved with explicit Save / Revert / Commit-all controls; reboot-required changes raise a persistent reboot banner.
- **Logs** — KISS-framed log frames streamed from the device in real time (not available over the RNS transport, which forwards only Provisioning frames).
- **Auto-reconnect** across reboots so early-boot logs are captured.

### Activating the web console on the device

The embedded web console (HTTP on port 80, KISS-over-WebSocket on port 81) is started by **quick-rebooting the device twice**. The first reboot stores a marker in the LoRa modem; the second reboot detects it and brings up a WiFi AP named after the device. Connect to that AP and point a browser at `http://10.0.0.1/`. On `native` builds the KISS-over-WebSocket endpoint is exposed on port 8080 — see the Native daemon section below.

> NOTE: To access a node on the LAN from the browser, Chrome's [Local Network Access Checks](chrome://flags/#local-network-access-check) flag may need to be temporarily disabled depending on your Chrome version.

### Building the web console artifact

The packaged delivery artifact is produced by `webconsole/package.sh`, which slices the `?selftest=1` block and runs the result through `html-minifier-terser`:

```
webconsole/package.sh           # default: strip comments + whitespace
webconsole/package.sh --minify  # full minification with JS identifier mangling
```

Output lands in `Release/console.html` by default. The same artifact is baked into the embedded firmware via `Console/build.py`.

## Native Daemon Support

In addition to the embedded ESP32 / nRF52 firmware images, the project now builds two **native** targets backed by Meshtastic's [platform-native](https://github.com/meshtastic/platform-native) (Portduino). These produce a real binary you can run on a host machine — useful for development without a board attached, and for running a self-contained Reticulum transport node on small Linux SBCs.

### Targets

| PlatformIO env | Backend | Purpose |
|----------------|---------|---------|
| **`native-macos`** | Portduino simulated SPI / GPIO (returns zeros) | Dev iteration on macOS without any radio hardware. Launches with `-ULORA_TRANSPORT`, so no Reticulum interface is registered — the binary boots, exposes the Provisioning + web console surfaces, and otherwise idles. |
| **`native`** | Portduino Linux backend (`libgpiod` + `/dev/spidev`) | Real Reticulum transport daemon on Linux. Drives a SX1262 / SX1276 / SX1278 / SX1280 LoRa radio over a real SPI bus and real GPIO lines. |

Both share `lib_deps`; Portduino's `#ifdef __linux__` guards pick the simulated vs real backend at compile time.

### Features

- **Same firmware, same protocols.** The native build is the same `RNode_Firmware.ino` codebase as the embedded targets; the Provisioning subsystem, microReticulum stack, NomadNet stats pages, and legacy KISS opcodes all behave identically.
- **`rnoded.conf` runtime configuration.** Pin map, GPIO chip, SPI device + speed, LoRa modem family + parameters, TCXO voltage, RF-switch behaviour, auxiliary "radio enable" pins, and TX-failure recovery are all read at startup from a key=value text file. See `rnoded.example.conf` for the full schema. Overrides: `--config PATH` / `-c PATH` on the command line, or `$MR_CONFIG`. The data directory (where Reticulum's path store, the EEPROM image, etc. live) is set by `data_dir` in the config or `$MR_DATA_DIR`.
- **Self-provisioning EEPROM.** On first boot, `native/PinMap.cpp::seed_eeprom_if_unprovisioned()` seeds the EEPROM image so `rnodeconf` is not needed to bring the daemon up. The rnodeconf-style MD5 firmware-image check is bypassed (`-DDISABLE_FIRMWARE_CHECKSUM`).
- **KISS over localhost TCP.** The embedded USB-serial KISS channel is replaced by a TCP server (default `127.0.0.1:7633`). Tools that would normally open `/dev/ttyACM0` (rnodeconf, RNS `KISSInterface`) connect to that socket instead. Loopback by default; `kiss_tcp_public = true` in `rnoded.conf` opts into binding `0.0.0.0`.
- **KISS over WebSocket** on port 8080 so the RNode Console can drive the daemon from a browser. Same loopback-by-default model — `kiss_ws_public = true` opens it up.
- **Forced TNC mode.** The native daemon boots with `op_mode = MODE_TNC` so the Reticulum Transport runs in routing mode without needing a host to flip the bit.
- **Re-exec on reboot.** A `Reboot` from the Console (or any other source) re-execs the daemon in place — the cwd is captured at launch so the child resolves `rnoded.conf` against the same directory.
- **Systemd-ready.** A reference unit file is included (`rnoded.example.service`) — drop a copy into `/etc/systemd/system/` and adapt the user/working directory.

### Supported host platforms

- **macOS (Apple Silicon / Intel)** via `native-macos`. Builds on macOS only; needs `argp-standalone` (`brew install argp-standalone`) because Apple's libc lacks `argp.h`. The simulated SPI / GPIO backend means no LoRa traffic actually flows, but everything else — provisioning, KISS over TCP + WebSocket, the web console, microReticulum's path store — runs end-to-end.
- **Linux** via `native`. Tested on Raspberry Pi (Bookworm), FemtoFox, and LuckFox Pico (Mini / Plus). Any Linux host with `libgpiod` and `/dev/spidev` will work as long as a supported SX12xx modem is wired to it. Cross-build environments for Debian Bookworm and Ubuntu Jammy on amd64 / arm64 / armhf are provided under `docker/`.

Common HATs / wirings are documented in `rnoded.example.conf`, including RAK6421 + RAK13302 (SX1262 with PA), the Waveshare SX126x LoRa HAT, and LuckFox Pico + RFM95x (SX1276).

## Roadmap

- [x] Extend KISS interface to support config/control of the integrated microReticulum stack
- [x] Add interface for easy customization of firmware
- [x] Use XIAO nRF52840 onboard 2 MB QSPI flash for larger RNS persistence (path table, announce cache)
- [x] Enlarge XIAO nRF52840 InternalFS from 28 KB to 128 KB via pre-build BSP patcher; raise path table cap to 100 entries
- [x] Add power management and sleep states to extend battery runtime (XIAO nRF52840: PERFORMANCE / BALANCED / LOW_POWER modes)
- [x] Add build targets for NRF52 boards
- [x] Add build target for Seeed XIAO nRF52840 + Wio-SX1262

Please open an Issue if you have trouble building or using the firmware or daemon, and feel free to start a new Discussion for anything else.

