# EmbStation Architecture

EmbStation is a Windows desktop embedded workbench built with **Qt 6 + QML + C++17**, shipping as a standalone single-file static executable (`releases/static/EmbStation.exe`, zero Qt/MSVC DLL dependencies).

## 1. Layered Structure

```text
EmbStation/src/
├── app/
│   ├── main.cpp                # GUI entry + `--mcp-stdio` headless JSON-RPC bridge
│   ├── AppBootstrap            # Registers built-in tools, plugins, EmbUI 1.0, and QML context
│   ├── ToolRegistry            # Data-driven sidebar model (order, visibility, active status)
│   ├── plugin/PluginManager    # External QML + pure C-ABI plugin discovery, bridge & lifecycle
│   └── mcp/McpServer           # Localhost MCP Streamable HTTP server + safety policy + audit log
├── core/                       # ProtocolUtils (CRC/HEX), ExportService (async), ClipboardHelper
└── tools/
    ├── ble/                    # WinRtBleAdvWatcher (Active + 2.5s HCI pulse), BleAdvParser, BleService
    ├── serial/                 # Off-UI-thread SerialWorker, ring-buffered SerialLogModel, SerialViewModel
    ├── scope/                  # ScopeDataStore (multi-stream), WavePlotItem (60 FPS), PluggableCodecs
    └── utility/
        ├── protocol/           # HEX/ASCII, CRC, LE/BE numeric inspector
        ├── firmware_diff/      # FirmwareImage (BIN/HEX/S19), FirmwareDiffModel (1B/2B/4B, LE/BE)
        └── crypto/             # Pure-C++17 AES, AES-CMAC, SM4, XXTEA, Hash & HMAC
```

## 2. Module Highlights

- **Workbench Shell (`qml/main.qml`)**: Collapsible macOS-style sidebar, generic dual-pane Split View (`Ctrl+\`), Light/Dark theme (`Ctrl+D`), keep-alive tool caching with error boundary and manual hibernation, `+ Tools & Plugins` manager, and top-bar `AI MCP` control panel.
- **Bluetooth LE**: Runs a native WRL WinRT Active `BluetoothLEAdvertisementWatcher` (with a 2.5 s 40 ms Stop/Start HCI pulse to reset Windows `Filter_Duplicates` / backoff in dense RF rooms) to merge `ADV_IND` + `SCAN_RSP`, parse full Bluetooth SIG AD records (`0x01–0xFF`, iBeacon, multi-`0xFF`), and drive `QLowEnergyController` GATT client operations.
- **Serial Console**: Background `QThread` `SerialWorker` with configurable frame-idle flush, virtualized ring-buffered `SerialLogModel`, CRC/checksum auto-append, and async export.
- **Wave Scope**: Decoupled standard plotting sink (`IScopeDataSink` / `ScopeDataStore`) supporting independent analog, logic, and state streams + markers; 60 FPS Min-Max decimated `WavePlotItem`; drag-and-drop grouping (auto-creates new group from single group) and value-range `Auto Group`; pluggable codecs (`EmbPlot`, `CSV`, `JustFloat`, JSON, C-ABI DLL) and local Named Pipe / UDP feeder.
- **Firmware Diff**: Cross-format BIN / Intel HEX / Motorola S19 comparator aligned by real flash address, with live `1B / 2B / 4B` width & `LE / BE` endianness switching and per-byte diff highlighting inside multi-byte words.
- **Crypto & Protocol Lab**: Zero-dependency C++17 implementations (`AES-128/192/256`, `AES-CMAC`, `SM4`, `XXTEA`, `MD5/SHA/SHA3/BLAKE2b/HMAC`, byte-range file hashing, CRC/checksums).

## 3. Related Specifications

- [EmbPlot Protocol & Pluggable Codecs](embplot-protocol.md)
- [Sidebar Plugin Development](plugin-development.md)
- [AI Automation & Built-in MCP Interface](ai-mcp-interface.md)
