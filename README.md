# EmbStation — Embedded Workstation

An extensible, Apple-styled Windows desktop engineering workbench built with Qt 6.9 & QML. Ships with **Bluetooth LE GATT Debugger**, **High-Throughput Serial Console (921600+ baud)**, **Wave Scope (Multi-Source Real-Time Plotter)**, **Protocol Lab**, **MCU Firmware Diff (BIN / HEX / S19)**, and **Crypto Lab (AES / SM4 / CMAC / XXTEA / Hash / HMAC)** — architected around a dynamic `ToolRegistry` so new tools plug in without touching the workbench shell.

## Architecture & Directory Structure

- Core Workbench V3 Architecture: [docs/architecture-review-v3.md](docs/architecture-review-v3.md)
- Wave Scope V4 & EmbPlot Protocol Spec (Multi-Stream / Logic Channels / Pluggable Codecs): [docs/embplot-protocol-and-scope-v4.md](docs/embplot-protocol-and-scope-v4.md)
- Sidebar Plugin Framework V4 Spec (Hybrid QML + Pure C-ABI Plugins for Static EXE): [docs/sidebar-plugin-architecture-v4.md](docs/sidebar-plugin-architecture-v4.md)

```text
EmbStation/
├── EmbStation/
│   ├── EmbStation.pro
│   ├── src/
│   │   ├── app/                # main.cpp, AppBootstrap, ToolRegistry, ToolDescriptor
│   │   ├── core/               # ProtocolUtils, ExportService, ClipboardHelper, WindowAppearanceHelper
│   │   └── tools/
│   │       ├── ble/            # BleService, BleViewModel, GattUuidRegistry
│   │       ├── serial/         # SerialWorker, SerialLogModel, SerialViewModel
│   │       ├── scope/          # TelemetryProtocol, TelemetrySource, ScopeDataStore, WavePlotItem, ScopeViewModel
│   │       └── utility/
│   │           ├── protocol/       # ProtocolCalcViewModel
│   │           ├── firmware_diff/  # FirmwareImage, FirmwareDiffModel, FirmwareDiffViewModel
│   │           └── crypto/         # CryptoEngine, CryptoCalcViewModel
│   ├── qml/
│   │   ├── main.qml            # Extensible Apple-styled Workbench Shell + generic Split View
│   │   ├── theme/              # AppleTheme.qml (Light & Dark Apple.com design tokens)
│   │   ├── components/         # AppleButton, AppleCard, AppleSwitch, AppleSegmentedControl, SidebarNav...
│   │   └── tools/
│   │       ├── ble/
│   │       ├── serial/
│   │       ├── scope/          # ScopeToolPage, ScopeSourceBar, ScopeChannelSidebar, ScopeCommandDrawer
│   │       └── utility/
│   │           ├── protocol/       # ProtocolCalcPage.qml
│   │           ├── firmware_diff/  # FirmwareDiffPage.qml
│   │           └── crypto/         # CryptoCalcPage.qml
│   └── resources/              # qml.qrc & app icons
├── scripts/                    # common-env.ps1, build.ps1, package-win64.ps1, build-qt-static.ps1, build-app-static.ps1, prepare-release.ps1
├── releases/                   # Prebuilt single-file static executables tracked in Git
│   └── static/                 # EmbStation.exe + SHA256SUMS.txt (zero DLL dependencies)
├── docs/
└── tests/unit/                 # Qt Test automated suite (12 cases)
```

## Key Features

- **Extensible Multi-Tool Workbench**: Data-driven collapsible macOS sidebar (`ToolRegistry`), live status indicators per tool, tool keep-alive caching, and **generic Split View (`Ctrl+\` or right-click any sidebar tool)** to run any two tools side-by-side.
- **Apple.com / macOS Aesthetic**: Clean `#FFFFFF` / `#F5F5F7` layered Light Mode & `#000000` / `#1C1C1E` Dark Mode (`Ctrl+D`), Apple Blue `#0071E3` pill primary CTAs, `AppleSwitch`, `AppleSegmentedControl`, and calm typography.
- **Bluetooth LE**: Live scanner with RSSI bars, vendor ID resolution, real advertisement intervals, connection timeout & auto-reconnect, live ATT MTU, standard + vendor GATT UUID registry (Nordic NUS/DFU, BluFi, SIG), confirmed CCCD subscriptions, full Characteristic & Descriptor Read/Write, and async CSV/JSON export.
- **Serial Port**: Dedicated off-UI-thread `SerialWorker`, fixed Win32 CDC/USB-UART handling, DTR/RTS toggles, configurable RX frame-idle flush for binary protocols, virtualized ring-buffered `SerialLogModel`, CRC/Checksum auto-append (`CRC16-Modbus`, `CRC16-CCITT`, `Sum8`, `XOR8`), live file capture, grouped Quick Send (`quick-send.json`), and async TXT/CSV/JSON export.
- **Wave Scope**: Transport-agnostic real-time plotter supporting **UART / USB-CDC**, **J-Link RTT / OpenOCD (TCP)**, **UDP**, and a built-in **Motor FOC Simulator**; decodes **CSV / Key:Val**, **JustFloat (VOFA+)**, and **EmbFrame (AA55 + CRC16)**; native C++ 60 FPS Min-Max decimated plotting with `Ctrl+Wheel` X-zoom, `Shift+Wheel` Y-zoom, synchronized crosshair, drag-and-drop channel grouping, custom parameter-slider commands, CSV export, and `.json` profile import/export.
- **Protocol Lab**: Instant HEX/ASCII conversion, simultaneous CRC16-Modbus/CCITT/CRC32/Sum8/XOR8 calculation, and Little/Big-Endian `UInt16`/`Int32`/`Float32` inspector.
- **MCU Firmware Diff**: Address-level Beyond Compare–style comparator supporting BIN (custom base address), Intel HEX, and Motorola S19/S28/S37 cross-format diffing, drag-and-drop loading, diff navigation, and TXT/CSV report export.
- **Crypto Lab**: Pure-C++17 zero-dependency AES-128/192/256 (ECB/CBC/CTR), AES-CMAC (RFC 4493), SM4 (GB/T 32907), XXTEA, MD5/SHA/SHA3/BLAKE2b + HMAC (text/HEX or drag-and-drop file hashing), and Base64/Base64URL/HEX/UTF-8 encoding.

## Build & Test

> **Windows BLE Note**: Use **Qt 6.x MSVC 64-bit** (Qt 6.9+ recommended) for native Windows WinRT Bluetooth LE support. (Qt's MinGW kit uses a dummy Bluetooth backend, though Serial & Protocol Lab work on both.)

### Quick Start (Auto-Detect Qt 6 & Visual Studio)
All scripts in `scripts/` automatically detect installed Qt 6 (`C:\Qt`, `D:\Qt`, `C:\Qt6`, `QTDIR`, `PATH`) and Visual Studio (via `vswhere.exe`, supporting VS 2019 / 2022 / 2026+ and Build Tools), and prefer `jom` for parallel MSVC builds when available:

```powershell
# Build Release (auto-selects MSVC if available, otherwise MinGW)
.\scripts\build.ps1

# Build + run unit tests
.\scripts\build.ps1 -Test

# Run unit tests only, or build with MinGW / Debug / Launch app
.\scripts\build.ps1 -TestOnly
.\scripts\build.ps1 -Kit mingw -Config debug
.\scripts\build.ps1 -Run

# Create portable standalone folder (+ optional .zip archive) under dist/portable/
.\scripts\package-win64.ps1
.\scripts\package-win64.ps1 -Zip

# Static single-file EXE (zero Qt/MSVC DLL dependencies -> outputs to releases/static/)
.\scripts\build-qt-static.ps1             # One-time per machine: auto-downloads 5 Qt 6 submodules (~88 MB) & builds static Qt
.\scripts\build-app-static.ps1            # Builds & verifies releases/static/EmbStation.exe + SHA256SUMS.txt
# Or build & run tests with static kit directly:
.\scripts\build.ps1 -Kit static -Test
```

If a machine uses non-standard install locations or multiple Qt versions, override via parameters (`-QtVersion 6.9.0`, `-QtBin`, `-QtMsvcBin`, `-VsVarsBat`, `-MirrorUrl`) or environment variables (`EMBSTATION_QT_ROOT`, `EMBSTATION_QT_MSVC_BIN`, `EMBSTATION_QT_MINGW_BIN`, `EMBSTATION_QT_STATIC_BIN`, `EMBSTATION_VSVARS_BAT`).

### Manual Build Commands (Reference)
```powershell
# MSVC 64-bit (from Visual Studio x64 Developer Command Prompt)
mkdir build-msvc && cd build-msvc
<Qt6Dir>\msvc2022_64\bin\qmake.exe ..\EmbStation\EmbStation.pro
nmake release

# MinGW 64-bit
$env:PATH = "<Qt6Dir>\mingw_64\bin;<QtRoot>\Tools\mingw1310_64\bin;" + $env:PATH
mkdir build-mingw; cd build-mingw
qmake ..\EmbStation\EmbStation.pro -spec win32-g++
mingw32-make -f Makefile.Release -j4
```
