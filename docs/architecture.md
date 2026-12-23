# EmbStation Architecture

EmbStation is a Windows desktop embedded workbench built with **Qt 6 + QML + C++17**, shipping as a standalone single-file static executable (`releases/static/EmbStation.exe`, ~37 MB, zero Qt/MSVC DLL dependencies).

## 1. Layered Structure

```text
EmbStation/src/
├── app/
│   ├── main.cpp                # GUI entry + `--mcp-stdio`, `--verify-qml`, `--verify-plugin <dir>`
│   ├── AppVersion.h            # Single source of truth for application version
│   ├── AppBootstrap            # Registers built-in tools, plugins, EmbUI 1.0, and QML context
│   ├── ToolRegistry            # Data-driven sidebar model (order, visibility, active status)
│   ├── plugin/PluginManager    # External QML + pure C-ABI plugin discovery, bridge & lifecycle
│   └── mcp/McpServer           # Localhost MCP Streamable HTTP server + safety policy + audit log
├── core/                       # ProtocolUtils (CRC/HEX), ExportService (async), ClipboardHelper, WindowAppearanceHelper
├── transport/                  # Shared transport layer: ITransportSource, StreamTransports (UART/TCP/UDP/Pipe),
│                               # JLinkSessionHub (native SEGGER DLL + Ozone coexistence), UsbTransports (HID/WinUSB),
│                               # SshTransport (OpenSSH PTY), SftpClient, NativeFileDrag, TerminalSessionStore
└── tools/
    ├── ble/                    # WinRtBleAdvWatcher, WinRtBlePairingManager (SMP), WinRtBleLinkManager (CI/PHY/GATT cache), BleAdvParser, BleService
    ├── serial/                 # Off-UI-thread SerialWorker, ANSI ring-buffered SerialLogModel, SerialViewModel (UART + RTT)
    ├── ssh/                    # Standalone SshViewModel (interactive SSH terminal + SFTP browser)
    ├── scope/                  # ScopeDataStore (multi-stream), WavePlotItem (60 FPS), PluggableCodecs, ScopeFft
    └── utility/
        ├── protocol/           # HEX/ASCII, CRC, LE/BE numeric inspector
        ├── firmware_diff/      # FirmwareImage (BIN/HEX/S19), FirmwareDiffModel (1B/2B/4B, LE/BE)
        └── crypto/             # Pure-C++17 AES, AES-CMAC, SM4, XXTEA, Hash & HMAC
```

## 2. Module Highlights

- **Workbench Shell (`qml/main.qml`)**: Collapsible macOS-style sidebar, persistent window size, `Ctrl+1..9` tool switching, `Ctrl+,` settings, generic dual-pane Split View (`Ctrl+Tab` / `Ctrl+\`) with aligned dual headers and steady active-pane focus switching (no pane flipping), Light/Dark theme (`Ctrl+D`, auto-yields to SSH terminal EOF when focused), keep-alive tool caching with error boundary and manual hibernation, `+ Tools & Plugins` manager, and top-bar `AI MCP` control panel.
- **Bluetooth LE**: Runs a native WRL WinRT Active `BluetoothLEAdvertisementWatcher` (with a 2.5 s 40 ms Stop/Start HCI pulse to reset Windows `Filter_Duplicates` / backoff in dense RF rooms) to merge `ADV_IND` + `SCAN_RSP`, parse full Bluetooth SIG AD records (`0x01–0xFF`, iBeacon, multi-`0xFF`), manage SMP bonding/unpairing (`WinRtBlePairingManager` + `Bonded` tab), inspect & manage Link-Layer parameters (`WinRtBleLinkManager` via `IBluetoothLEDevice3/5/6`: live Connection Interval/Latency/Timeout, TX/RX PHY, `Throughput`/`Balanced`/`Power`/`Default` presets, `Refresh GATT` uncached discovery, LESC & adapter capability probing), and drive `QLowEnergyController` GATT client operations.
- **Serial / Native J-Link RTT Console**: Background `QThread` `SerialWorker` supporting both UART/USB-CDC and native SEGGER J-Link RTT via shared `JLinkSessionHub` (dynamically reads the full MCU catalog from installed SEGGER `JLink_x64.dll`, auto CB scan or custom address, live Up/Down channel switching, symmetric Ozone / JLinkGDBServer coexistence with transient bus-error auto-recovery). Includes virtualized ANSI/VT100 color `SerialLogModel` with substring search highlight, default auto-save logs, single-line `↑/↓` history input, saved/recent device presets, CRC auto-append, and async export.
- **SSH Terminal & SFTP Browser**: Standalone OpenSSH interactive terminal (`SshViewModel` + `SshTransport`) with direct terminal typing, saved/recent hosts with aliases, ANSI rendering, and an integrated SFTP file browser (`SftpBrowserPane.qml`, `SftpClient`, `NativeFileDrag`) supporting directory navigation, drag-and-drop upload, and drag-out download to Windows Explorer.
- **Wave Scope**: Decoupled standard plotting sink (`IScopeDataSink` / `ScopeDataStore`) supporting independent analog, logic, and state streams (50,000-sample circular buffers per stream) + markers across 8 sources (`Serial (COM / CDC)`, `J-Link RTT Native`, `TCP / RTT Bridge`, `UDP`, `USB HID`, `USB Bulk WinUSB`, `Local Feeder`, `Motor FOC Sim`); GPU Scene Graph `WavePlotItem` (`QSGGeometryNode`, 60 FPS Min-Max decimated analog + logic step tracks, dual-rate 25/60 FPS HUD overlay, hysteresis Auto-Y, 16 ms / 64 KB RX coalescing); 1/2-column grid, drag-reorderable groups, floating resizable `Groups` panel (`AppleFloatingPanel`), value-range `Auto Group`, and custom layout preservation across MCU schema resyncs; default auto-save `.embcap` / `.csv` capture & replay; decoupled Radix-2 FFT (`ScopeFft` + lazy `ScopeFftPanel.qml`); `Shift+Click` reference cursor **A** (`Δt` / `1/|Δt|`); and pluggable codecs (`EmbPlot`, `CSV`, `JustFloat`, JSON, C-ABI DLL).
- **Firmware Diff**: Cross-format BIN / Intel HEX / Motorola S19 comparator aligned by real flash address, with live `1B / 2B / 4B` width & `LE / BE` endianness switching and per-byte diff highlighting inside multi-byte words.
- **Crypto & Protocol Lab**: Zero-dependency C++17 implementations (`AES-128/192/256`, `AES-CMAC`, `SM4`, `XXTEA`, `MD5/SHA/SHA3/BLAKE2b/HMAC`, byte-range file hashing, CRC/checksums).

## 3. Related Specifications

- [EmbPlot Protocol & Pluggable Codecs](embplot-protocol.md)
- [Sidebar Plugin Development](plugin-development.md)
- [AI Automation & Built-in MCP Interface](ai-mcp-interface.md)
