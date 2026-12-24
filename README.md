# EmbStation — Embedded Workstation

<p align="center">
  <a href="https://github.com/iuysyskkkk/EmbStation/releases"><img src="https://img.shields.io/github/v/release/iuysyskkkk/EmbStation?include_prereleases&label=Release&color=0A84FF" alt="GitHub Release"></a>
  <img src="https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-0078D6" alt="Windows 10/11 x64">
  <img src="https://img.shields.io/badge/C%2B%2B17-Qt%206-41CD52" alt="C++17 Qt 6">
  <img src="https://img.shields.io/badge/AI%20MCP-37%20Tools%20Built--in-7C3AED" alt="Built-in AI MCP Server">
  <img src="https://img.shields.io/badge/i18n-English%20%7C%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-orange" alt="English / Chinese">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-blue" alt="MIT License"></a>
</p>

> [English](README.md) | [简体中文](README.zh-CN.md)

**EmbStation** is an all-in-one, Apple-styled **Windows embedded workbench** for MCU, IoT, and firmware engineers. Inside one zero-install standalone native EXE (~37 MB), it integrates a **Bluetooth LE Scanner & GATT Debugger**, **High-Throughput Serial Port (UART) & Native J-Link RTT Console**, **Standalone SSH Terminal & SFTP Browser**, **Real-Time 60 FPS GPU Wave Scope (Serial Plotter / Oscilloscope)**, **MCU Firmware Diff & Hex Patcher (BIN / HEX / S19)**, **Protocol Lab**, **Crypto Lab**, **live English / Chinese i18n**, and a **built-in localhost AI MCP Server (37 hardware debugging tools)** — with pluggable waveform codecs and a C-ABI sidebar plugin framework.

![EmbStation Wave Scope — GPU 60 FPS Multi-Stream Analog + Logic Plotting](docs/images/wave-scope.png)

---

## Screenshots

| Light Mode & Split View | Protocol Lab | Crypto Lab |
|---|---|---|
| ![Light Mode Split View](docs/images/split-view-light.png) | ![Protocol Lab](docs/images/protocol-lab.png) | ![Crypto Lab](docs/images/crypto-lab.png) |

---

## Ready to Use (Zero-Install Single EXE)

No Qt installation or build setup required to try it:

- Download from [GitHub Releases](https://github.com/iuysyskkkk/EmbStation/releases/latest) or directly grab [releases/static/EmbStation.exe](releases/static/EmbStation.exe) (~37 MB standalone static executable, zero Qt/MSVC DLL dependencies on Windows 10/11)
- SHA-256 Checksum: [releases/static/SHA256SUMS.txt](releases/static/SHA256SUMS.txt)

---

## What It Does (User Features)

### 1. Bluetooth LE Debugger
- **Complete Advertising & Scan Response Capture**: Uses a native WinRT Active `BluetoothLEAdvertisementWatcher` with a periodic 2.5 s HCI refresh pulse on Windows to reliably capture and merge `ADV_IND` + `SCAN_RSP` packets even in dense 100+ device RF environments.
- **Expandable AD Inspector**: Click any device card to inspect every Bluetooth SIG AD structure (`0x01` Flags, Local Name, 16/32/128-bit Service UUIDs, Tx Power, Service Data, and **`0xFF` Manufacturer Specific Data** with Apple iBeacon decoding), complete with `SCAN_RSP` badges, `RAW` byte table view, and one-click `Copy RAW` / `Copy MAC`.
- **Smart Filtering & Pinning**: Filter by name/MAC/vendor, raw HEX payload, RSSI threshold, or connectable-only; star devices to pin them to the top.
- **Full GATT Client, SMP Bonding & Link-Layer Diagnostics**: Service/Characteristic/Descriptor discovery with standard + vendor UUID names (SIG, Nordic NUS/DFU, BluFi), Read/Write/WriteNoResp, confirmed CCCD Notify/Indicate, WinRT SMP Bonding/Unpairing (`Bonded` tab with live scan & `Refresh Bonds`, `LESC` detection), live Link Parameters (**ATT MTU**, **Connection Interval**, **Latency**, **Timeout**, **TX/RX PHY**) with Windows interval presets (`Default / Throughput / Balanced / Power`), one-click uncached **`Refresh GATT`**, auto-reconnect, and async CSV/JSON export.

### 2. High-Throughput Serial & Native J-Link RTT Console
- **UART / USB-CDC + Native SEGGER J-Link RTT**: Dedicated off-UI-thread `SerialWorker` with live COM hardware descriptions, 1 s hotplug disconnect detection & auto-reconnect, and a shared `JLinkSessionHub` (dynamically reads the full MCU device catalog at runtime from the installed SEGGER `JLink_x64.dll`, multiple saved RTT profiles per MCU, auto CB scan or custom control block address, live Up/Down channel inspection & switching, and symmetric Ozone / JLinkGDBServer coexistence with transient bus-error recovery).
- **Dense ANSI Terminal & Auto-Save**: Full ANSI/VT100 color rendering, virtualized ring-buffered log view with substring search highlighting, default auto-save to log files, saved/recent device presets with aliases, and single-line `↑/↓` command history input.
- **Protocol-Friendly TX**: HEX/ASCII display & transmit, DTR/RTS controls, configurable RX frame-idle timeout, automatic checksum/CRC append (`CRC16-Modbus`, `CRC16-CCITT`, `Sum8`, `XOR8`), grouped Quick Send (`quick-send.json`), and async TXT/CSV/JSON export.

### 3. Standalone SSH Terminal & SFTP File Browser
- **Direct Interactive OpenSSH Terminal**: Type commands directly in the terminal canvas, manage saved/recent hosts with custom aliases & notes, and run side-by-side with Serial/RTT via Split View.
- **Integrated SFTP File Browser**: Built-in remote directory tree with breadcrumb/button navigation, double-click folder browsing, drag-and-drop upload, and native OS drag-out download directly to Windows Explorer.

### 4. Wave Scope (GPU-Accelerated Real-Time Multi-Stream Plotter)
- **Smooth 60 FPS GPU Rendering at High Data Rates**: Full GPU-accelerated waveform & logic plotting handles tens of thousands of points smoothly at **60 FPS** with zero frame drops and low CPU usage — featuring **per-pixel Min-Max decimation** (100% spike/glitch preservation at any zoom level), **60 Hz / 64 KB batch ingestion** for high-rate RTT/UART streams, **50,000-sample/stream** ring buffers, and jitter-free **hysteresis Auto-Y**.
- **8 Data Sources**: `Serial (COM / CDC)`, `J-Link RTT (Native DLL)` (shares the probe session with Serial/RTT Console), `TCP / RTT Bridge`, `UDP`, `USB HID`, `USB Bulk (WinUSB)`, `Local Feeder` (Named Pipe / UDP), and a built-in **Motor FOC Simulator** (settings persist automatically).
- **Analog + Logic/State + Auto-Save Replay**: Pixel-aligned Analog & Logic cursors, subtle packet-drop tick markers, event markers, default auto-save `.embcap` captures on disconnect/exit, and drag-and-drop `.embcap` / `.csv` offline replay.
- **Flexible Layout, FFT & Cursors**: 1/2-column plot grid, drag-reorderable groups, floating resizable `Groups` drawer with cross-group channel drag, one-click `Auto Group` (custom names/colors/groups survive MCU schema resyncs), right-click **Radix-2 FFT** spectrum analyzer, `Wheel` / `Ctrl+Wheel` / `Shift+Wheel` zoom, `Shift+Click` reference cursor **A** (`Δt` / `1/|Δt|`), parameter-slider TX commands, and `.json` workspace profiles.

### 5. MCU Firmware Diff & Hex Patcher (BIN / HEX / S19)
- **Cross-Format Address-Level Diff**: Drag and drop any two files to compare **BIN (custom base address)**, **Intel HEX**, and **Motorola S19/S28/S37** aligned at real flash addresses.
- **1B / 2B / 4B Width & LE / BE Endianness**: Switch word width (**1B / 2B / 4B**) and byte order (**Little-Endian / Big-Endian**) live in the toolbar while preserving pinpoint per-byte diff highlighting inside each 16/32-bit word.
- **Inline Hex Editing, Sync & Lossless Save**: Patch individual bytes in place, copy/sync differences by **Row**, **Diff Block**, or **All** (`A → B` / `B → A`) with full **Undo**, and save modified images back to BIN, Intel HEX, or Motorola S19/S28/S37 losslessly (preserving original base/entry records).
- Diffs-only filter, prev/next diff block navigation, jump-to-address, bottom row inspector, and TXT/CSV report export.

### 6. Protocol Lab
- Instant HEX/ASCII conversion, simultaneous `CRC16-Modbus` / `CRC16-CCITT` / `CRC32` / `Sum8` / `XOR8` computation, and LE/BE integer/float inspector.

### 7. Crypto Lab
- Pure C++17 zero-dependency offline engine: **AES-128/192/256** (ECB/CBC/CTR), **AES-CMAC**, **SM4 (GB/T 32907)**, **XXTEA**, **MD5 / SHA / SHA3 / BLAKE2b + HMAC** (text, HEX, or drag-and-drop file byte-range hashing), and Base64/Base64URL/HEX/UTF-8 codecs.

### 8. Workbench Ergonomics, i18n & AI Automation (Built-in MCP)
- **Generic Split View (`Ctrl+Tab` / `Ctrl+\` or right-click any sidebar item)**: Run any two tools side-by-side with aligned dual headers and steady active-pane focus switching (no pane flipping). Window dimensions persist automatically across restarts.
- **Light & Dark Mode (`Ctrl+D`) & Live Bilingual Language Packs (`EN` / `中`)**: Layered macOS / Apple.com palette (yields to remote EOF in focused SSH terminals) plus instant zero-restart **English / 简体中文** switching from the top bar or Settings (`System / English / 简体中文`), backed by extensible JSON packs (`<appDir>/i18n/*.json` & `%LOCALAPPDATA%\EmbStation\i18n\*.json`).
- **Modular Sidebar (`+ Tools & Plugins`)**: Enable/disable built-in tools, reorder, hibernate inactive pages to free memory, or mount external plugins (verified via `--verify-plugin <dir>`).
- **Built-in Local AI MCP Server (`AI · RO` in top bar — 37 Tools)**: Auto-starts on launch in safe **Read-Only** mode (`127.0.0.1` + Bearer Token + automatic port fallback if `27182` is busy) alongside `EmbStation.exe --mcp-stdio` and a bundled Agent Skill. Supports **Read-Only / Read+Hardware-Write** policies and a live audit log so Claude Code, Cursor, Antigravity, Codex, and custom agents can inspect/operate BLE, Serial/RTT, SSH/SFTP, Wave Scope (stats, FFT, anomaly markers, captures), Firmware Diff, Protocol CRC, and Crypto Lab directly (see [docs/ai-mcp-interface.md](docs/ai-mcp-interface.md)).

| Scope | Shortcut / Gesture | Action |
|---|---|---|
| **Global** | `Ctrl+1` .. `Ctrl+9` | Switch to sidebar tool 1–9 |
| **Global** | `Ctrl+Tab` / `Ctrl+\` | Toggle dual-pane Split View (or right-click a sidebar tool) |
| **Global** | `Ctrl+D` | Toggle Light / Dark theme (yields to remote EOF in focused SSH terminal) |
| **Global** | `Ctrl+,` | Open Workbench Settings |
| **Serial / RTT** | `Enter` / `↑` `↓` / `Esc` | Send command / browse command history / clear input |
| **SSH Terminal** | `Ctrl+Shift+C` / `Ctrl+V` / `Right-Click` | Copy visible output / paste into PTY / right-click paste |
| **Wave Scope** | `Wheel` / `Ctrl+Wheel` / `Shift+Wheel` | Zoom X+Y / zoom X-axis only / zoom Y-axis only |
| **Wave Scope** | `Left-Drag` / `Double-Click` / `Right-Click` | Pan view / Fit (`Auto Y` + `Follow Live`) / reset `Auto Y` |
| **Wave Scope** | `Shift+Click` / `Shift+Right-Click` | Place or toggle reference cursor **A** (`Δt` & `1/\|Δt\|` vs crosshair) / clear **A** |

---

## Developer & Extension Guide

### 1. Pluggable Waveform Codecs & Firmware SDKs
Wave Scope decouples plotting from protocol decoding and supports three ways to feed custom data:
1. **Built-in `EmbPlot` Binary Protocol** (multi-stream analog/logic/state + markers + CRC16), plus `CSV / Key:Val` and `JustFloat`:
   - Header-only C99 MCU SDK: [sdk/embplot_c/embplot.h](sdk/embplot_c/embplot.h)
   - Python local feeder SDK: [sdk/embplot_py/embplot.py](sdk/embplot_py/embplot.py)
2. **Declarative JSON Codec (zero compile)**: Define custom binary frame headers/fields/scaling in JSON — see [sdk/examples/custom-codec-json/demo_frame_codec.json](sdk/examples/custom-codec-json/demo_frame_codec.json).
3. **Pure C-ABI Native DLL Codec (hot-loadable even in static EXE)**: Implement [sdk/plugin_c/embstation_codec_api.h](sdk/plugin_c/embstation_codec_api.h) with zero Qt dependency — see [sdk/examples/sample-native-codec/sample_codec.c](sdk/examples/sample-native-codec/sample_codec.c).

### 2. Sidebar Tool Plugin Framework (Modular C-ABI)
Extend the sidebar with external `manifest.json` + QML UI + optional zero-Qt C-ABI native backends built on the stable core ABI ([sdk/plugin_c/emb_plugin_core.h](sdk/plugin_c/emb_plugin_core.h)). Permission-gated host capabilities are queried dynamically at runtime via `host->query_interface(...)` with independent per-interface versioning:
- `emb.scope` ([emb_scope_api.h](sdk/plugin_c/emb_scope_api.h)), `emb.ble` ([emb_ble_api.h](sdk/plugin_c/emb_ble_api.h)), `emb.serial` ([emb_serial_api.h](sdk/plugin_c/emb_serial_api.h)), `emb.jlink` ([emb_jlink_api.h](sdk/plugin_c/emb_jlink_api.h)), `emb.ssh` ([emb_ssh_api.h](sdk/plugin_c/emb_ssh_api.h)), plus host clipboard, async export, and settings.
- Minimal QML tool example: [sdk/examples/sample-qml-tool/](sdk/examples/sample-qml-tool/)

### 3. Architecture Docs & Repository Layout
- Architecture Overview: [docs/architecture.md](docs/architecture.md)
- EmbPlot Protocol & Pluggable Codecs: [docs/embplot-protocol.md](docs/embplot-protocol.md)
- Sidebar Plugin Development: [docs/plugin-development.md](docs/plugin-development.md)
- AI Automation & Built-in MCP Spec: [docs/ai-mcp-interface.md](docs/ai-mcp-interface.md)
- Agent Skill (auto-discovered by AI agents): [.agents/skills/embstation/SKILL.md](.agents/skills/embstation/SKILL.md)

```text
EmbStation/
├── EmbStation/
│   ├── EmbStation.pro
│   ├── src/
│   │   ├── app/                # main.cpp, AppVersion.h, AppBootstrap, ToolRegistry, plugin/, mcp/
│   │   ├── core/               # I18nManager, ProtocolUtils, ExportService, ClipboardHelper, WindowAppearanceHelper
│   │   ├── transport/          # ITransportSource, StreamTransports, JLinkSessionHub, UsbTransports, SshTransport, SftpClient, NativeFileDrag, TerminalSessionStore
│   │   └── tools/
│   │       ├── ble/            # BleService, WinRtBleAdvWatcher, WinRtBlePairingManager, WinRtBleLinkManager, BleAdvParser, GattUuidRegistry
│   │       ├── serial/         # SerialWorker, SerialLogModel, SerialViewModel (UART + Native RTT)
│   │       ├── ssh/            # SshViewModel (Standalone SSH + SFTP)
│   │       ├── scope/          # ScopeTypes, ScopeDataStore, WavePlotItem, PluggableCodecs, ScopeFft, TelemetrySource
│   │       └── utility/        # protocol/, firmware_diff/, crypto/
│   ├── qml/                    # Apple-styled Workbench Shell, EmbUI components, and tool pages
│   └── resources/              # qml.qrc, app icons & built-in JSON i18n packs (en_US.json, zh_CN.json)
├── sdk/                        # C99 firmware SDK, Python SDK, C-ABI headers & examples
├── scripts/                    # Auto-detecting build, test, portable package, static Qt & release scripts
├── releases/static/            # Prebuilt single-file static EmbStation.exe + SHA256SUMS.txt
├── docs/                       # Architecture, protocol, plugin & MCP specifications
└── tests/unit/                 # Qt Test automated suite (29 unit tests)
```

### 4. Build, Test & Static Packaging

> **Windows BLE Note**: Use **Qt 6.9+ MSVC 64-bit** for native Windows WinRT BLE Active Scanning and GATT support. (MinGW supports Serial, Wave Scope, Firmware Diff, Protocol Lab, and Crypto Lab, with a stub Bluetooth backend.)

All PowerShell scripts under `scripts/` auto-detect Qt 6, Visual Studio (2019 / 2022 / 2026+ via `vswhere.exe`), and `jom`:

```powershell
# Build Release (auto-selects MSVC if available, otherwise MinGW)
.\scripts\build.ps1

# Build + run all 29 unit tests
.\scripts\build.ps1 -Test

# Run unit tests only / MinGW Debug / Launch app
.\scripts\build.ps1 -TestOnly
.\scripts\build.ps1 -Kit mingw -Config debug
.\scripts\build.ps1 -Run

# Create portable folder (+ optional .zip archive) under dist/portable/
.\scripts\package-win64.ps1 -Zip

# Static single-file EXE (zero Qt/MSVC DLL dependencies -> releases/static/)
.\scripts\build-qt-static.ps1             # One-time per machine: downloads & builds static Qt 6
.\scripts\build-app-static.ps1            # Builds & verifies releases/static/EmbStation.exe + SHA256SUMS.txt
.\scripts\build.ps1 -Kit static -Test     # Build & run all 29 unit tests with static Qt
```

Override non-standard install paths via script parameters (`-QtVersion`, `-QtBin`, `-VsVarsBat`, `-MirrorUrl`) or environment variables (`EMBSTATION_QT_ROOT`, `EMBSTATION_QT_MSVC_BIN`, `EMBSTATION_QT_MINGW_BIN`, `EMBSTATION_QT_STATIC_BIN`, `EMBSTATION_VSVARS_BAT`).

---

## License

- **EmbStation Source Code & Embedded SDK (`sdk/`)**: [MIT License](LICENSE). The MCU SDK under `sdk/` has zero Qt dependencies and can be freely integrated into commercial or internal firmware.
- **Third-Party Runtime (Qt 6 Open Source)**: Built with Qt 6 (`QtQuick`, `QtSerialPort`, `QtBluetooth`, `QtNetwork`). Dynamically linked builds follow **LGPL-3.0**, and standalone statically linked binaries (`releases/static/EmbStation.exe`) are distributed in compliance with **GPL-3.0**. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for details.
