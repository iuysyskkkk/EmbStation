# Changelog

All notable changes to **EmbStation (Embedded Workstation)** are documented in this file.

## [v3.0.0] - 2026-12-18

### Highlights
- **Extensible Multi-Tool Workbench (`ToolRegistry`)**: Collapsible macOS-style sidebar, live tool status badges, tool keep-alive caching, keyboard shortcuts (`Ctrl+1..6`, `Ctrl+\`, `Ctrl+D`, `Ctrl+,`), and generic dual-pane Split View.
- **Apple.com / macOS Design Language**: Layered Light & Dark mode with Win32 DWM native dark title bar synchronization, custom `Apple*` UI controls, and minimalist signal squircle app icon.
- **Zero-DLL Single-EXE Static Build**: Statically linked against Qt 6.9.0 MSVC 2022 64-bit (`-static -static-runtime`) with native WinRT BLE and SerialPort support — single standalone executable (`~35 MB`) with zero Qt or MSVC runtime DLL dependencies.

### Tools Included
1. **Bluetooth LE (`Ctrl+1`)**: Live scanner with inline Name/MAC/Vendor, Adv Data/UUID HEX, and RSSI slider filters; connection timeout & auto-reconnect; live ATT MTU; SIG & vendor GATT UUID registry (Nordic NUS/DFU, BluFi, HM-10); clickable `R/W/WWR/N/I` action pills; side-by-side collapsible Session Log.
2. **Serial Port (`Ctrl+2`)**: Off-UI-thread `SerialWorker` with Win32 CDC/USB-UART support, DTR/RTS controls, virtualized ring-buffered `SerialLogModel`, CRC/Checksum auto-append, streaming file capture, grouped Quick Send, and one-click `TXT` export with remembered directory & configurable naming rules in Preferences.
3. **Wave Scope (`Ctrl+3`)**: Transport-agnostic real-time plotter (`UART / USB-CDC`, `J-Link RTT / OpenOCD TCP`, `UDP`, and 250 Hz 6-ch `Motor FOC Sim`); `CSV / Key:Val`, `JustFloat (VOFA+)`, and `EmbFrame (AA55 + CRC16)` protocols; 60 FPS Min-Max decimated C++ renderer with `Ctrl+Wheel` X-zoom, `Shift+Wheel` Y-zoom, drag-and-drop channel grouping, parameter-slider custom commands, CSV export, and `.json` profile import/export.
4. **Protocol Lab (`Ctrl+4`)**: HEX/ASCII conversion, simultaneous CRC16-Modbus/CCITT/CRC32/Sum8/XOR8 calculation, and Little/Big-Endian `UInt16/Int32/Float32` inspector.
5. **Firmware Diff (`Ctrl+5`)**: Beyond Compare–style address-level comparator for BIN (custom base address), Intel HEX, and Motorola S19/S28/S37 cross-format diffing, drag-and-drop loading, diff block navigation, and TXT/CSV diff report export.
6. **Crypto Lab (`Ctrl+6`)**: Pure-C++17 zero-dependency `AES-128/192/256` (ECB/CBC/CTR), `AES-CMAC` (RFC 4493), `SM4` (GB/T 32907), `XXTEA`, `MD5/SHA/SHA3/BLAKE2b + HMAC`, and `Base64/Base64URL/HEX/UTF-8` encoding — with drag-and-drop file input, byte-range slicing (`Start` + `Length / End`), and binary output save.
