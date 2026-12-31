# Changelog

All notable changes to **EmbStation (Embedded Workstation)** are documented in this file.

## [v4.12.2] - 2026-12-30

### Features
- **Optional "TX → Latest" Auto-Scroll on Send (`SerialToolPage`, `SshToolPage`)**:
  - Added a persisted `TX → Latest` checkbox next to `Time` in both Serial/RTT and SSH log toolbars (enabled by default). When checked, sending any payload, Quick Send command, or SSH terminal input immediately re-enables auto-follow and jumps to the latest log line even if you were scrolled up reviewing history.

## [v4.12.1] - 2026-12-30

### Bug Fixes
- **Fix Multi-Line Log Selection Interception (`SerialToolPage`, `SshToolPage`, `BleLogView`)**:
  - Set `interactive: false` on the Serial/RTT, SSH, and BLE log `ListView`s (with deterministic `WheelHandler` scrolling across all three) so vertical left-mouse drags are no longer hijacked by `Flickable` pan/flick gestures.
  - Moved the passive `PointHandler` onto an above-list overlay (`z: 10`, with floating pills at `z: 20`) so it observes left-mouse presses and cross-row drags *before* delegate `TextEdit` / `MouseArea` items consume them, while keeping single-row character selection intact and eliminating partial-row selection flicker during multi-line drag.
  - Unified single-line and multi-line log selection highlight colors via a shared `AppleTheme.logSelectionBg` token across Serial/RTT, SSH, and BLE.

## [v4.12.0] - 2026-12-30

### Overnight Long-Run Stability & Multi-Line Log Selection
- **Windows Sleep / Screen-Lock GPU Recovery & Popup Hardening (`WindowAppearanceHelper`, `main.cpp`, `WavePlotItem`, `SshToolPage`, `BleToolPage`, `BleGattView`, `ScopeToolPage`, `AppleComboBox`, `main.qml`)**:
  - Installed a native Win32 event filter (`WM_POWERBROADCAST`, `WM_DISPLAYCHANGE`, `WM_WTSSESSION_CHANGE`) and connected root `QQuickWindow::sceneGraphError`, `exposedChanged`, and `applicationStateChanged` to automatically release and recreate the D3D11/RHI swapchain on wake/unlock—eliminating the overnight "UI visible but completely unclickable" failure mode.
  - Gated `WavePlotItem` 60 FPS GPU repaints on `window()->isExposed()` and SSH cursor blink timers on `Qt.ApplicationActive` so locked/minimized sessions consume zero idle GPU/CPU.
  - Pinned modal popups and dropdowns to `popupType: Popup.Item` (preventing stuck transparent overlays across wake), auto-closed tool popups on page hide, and ensured BLE SMP pairing modal always closes on timeout/finish.
- **ConPTY Deadlock & COM Hotplug Thread-Storm Fixes (`SshTransport`, `SftpClient`, `SerialViewModel`)**:
  - Fixed a guaranteed GUI-thread deadlock in `ClosePseudoConsole()` when SSH/SFTP drops overnight by keeping `readerLoop()` draining the ConPTY output pipe until EOF during shutdown.
  - Replaced `SerialViewModel`'s 1-second COM polling thread storm (~19k–57k `QThread` spawns overnight) with event-driven Win32 `WM_DEVICECHANGE` notifications, reusable `QThreadPool` workers, and zero idle polling.
- **Long-Run Numerical, USB RX & WinRT Async Hardening (`WavePlotItem`, `TelemetryProtocol`, `ScopeDataStore`, `UsbTransports`, `WinRtBleLinkManager`, `WinRtBlePairingManager`)**:
  - Guarded all 5 `WavePlotItem` axis tick loops and `resolveYRange()` with `std::isfinite()` checks, ULP stagnation breaks, and 128-tick iteration caps so corrupted/extreme telemetry values can never spin the UI/render thread.
  - Fixed `EmbPlotCodec` false MCU-reset detection after 32-bit microsecond rollover (> 1.19 h), capped `ScopeDataStore` to 16 streams / 128 channels, added 16 ms / 2 MB RX coalescing + overlapped cancel wait in both USB HID and WinUSB transports, and moved WinRT BLE async wait state to `std::shared_ptr` (eliminating stack UAF on sleep timeouts).
- **Multi-Line Log Selection & Copy (`SerialLogModel`, `SerialToolPage`, `SshToolPage`, `BleLogView`)**:
  - Added seamless multi-line selection across Serial/RTT, SSH Terminal, and BLE Session Log: drag horizontally inside a line for exact character selection, drag vertically across rows (with automatic edge scrolling) or `Shift+Click` to select a multi-line range, and copy via `Ctrl+C`, Right-Click, or the floating selection pill (capped safely at 5,000 lines; preserves SSH `Ctrl+C` → `SIGINT` when nothing is selected).

## [v4.11.1] - 2026-12-28

### UI & Consistency Polish
- **Unified Auto-Save Popover & Filename Visibility (`ScopeViewModel`, `ScopeSourceBar`, `SerialToolPage`, `SshToolPage`)**:
  - Aligned Wave Scope's `Data ● ▾` popover layout, typography, rounded `ON`/`OFF` pill badges, and action ordering with Serial/RTT & SSH's `Save ● ▾` popover.
  - Added `autoSaveFilePath`, `autoSaveFileName`, and `autoSavePreviewName` to `ScopeViewModel` so Wave Scope displays both the last auto-saved capture filename (or live naming pattern) and target folder directly beneath the Auto-Save toggle, with full-path hover tooltips across Wave Scope, Serial/RTT, and SSH.
- **Direct Channel & Group Solo on Wave Scope Headers (`ScopeDataStore`, `ScopeViewModel`, `ScopeToolPage`)**:
  - Made every channel legend item on plot card headers directly clickable: left-click toggles visibility immediately (hollow ring + strikeout when hidden), and right-click runs an atomic C++ `soloGroupChannel()` to solo that channel or restore all channels in the group in a single update—no need to open or scroll the Groups drawer.
  - Added matching atomic right-click `soloGroup()` on plot card headers and the collapse (`−`/`+`) button: right-click collapses all other groups to maximize this waveform, and right-clicking again expands all groups.
- **Interactive Zoom & Pan in FFT Spectrum (`ScopeFftPanel`)**:
  - Added mouse-wheel frequency zoom (cursor-anchored down to individual FFT bins), `Shift+Wheel` amplitude Y-zoom, left-drag frequency panning, and `Fit` / double-click reset.

## [v4.11.0] - 2026-12-28

### Comprehensive Cross-Module Audit & Reliability Fixes
- **File Dialogs & Export Consistency (`ExportService`, `ScopeViewModel`, `SerialViewModel`, `SshViewModel`)**:
  - Added `EMBCAP`, `BIN`, `HEX`, `S19` suffix mapping in `ExportService::buildSuggestedFileName()` and `detectFormatFromPath()` so Wave Scope `.embcap` saves no longer default to `.txt`.
  - Added `"ALL"` save filter (SFTP Download As no longer defaults to `*.txt` or appends `.txt` to extensionless files) and dedicated `"DLL"` / `"CODEC"` open filters (`JLink_x64.dll` and external protocol codecs); stopped system DLL/codec/SSH-key opens from polluting the default export directory.
  - Added `*.ihx` and `*.sx` to firmware open/save extension filters.
- **Wave Scope & App Shell (`ScopeDataStore`, `ScopeViewModel`, `ScopeToolPage`, `ScopeCommandDrawer`, `ScopeChannelSidebar`, `ScopeSourceBar`, `ToolRegistry`, `PluginManager`, `McpServer`, `main.qml`)**:
  - Fixed `Auto Y` button staying stuck ON after manual Y-zoom/pan (`setGroupYRange()` now emits `structureChanged()` when `autoY` flips) and hid `Auto Y` on Logic groups in sidebar.
  - Fixed Commands drawer `AppleSlider` aborting mid-drag (stopped recreating `Repeater` delegates on value ticks) and fixed `Max = 0` parsing in the Add Command form.
  - Fixed `ScopeFftPanel` floating window sizing/collapsing by removing `anchors.fill: parent` on its `Loader`.
  - Restored external JSON/DLL codec selection before startup settings save, persisted sidebar tool order (`Plugins/ToolOrder`), prevented disabling the last enabled tool from blanking the workspace, prevented hibernating the visible Split View right pane, fixed `replayFullView()` stale values, preserved Drop markers (`level = 3`) in `.embcap` reload, and fixed Preferences Cancel rollback + Language/MCP segmented control sync + MCP Port layout/validation.
  - Fixed MCP `scope_get_fft` stripping `"amps"`, `scope_send_command` reporting real errors, and `scope_control` simulator name normalization.
  - Replaced Qt 6.11 Basic style's default square right-click context menus across all `TextField`/`TextArea` inputs and app dropdown/context menus with native Apple-styled `AppleMenu` / `AppleMenuItem` / `AppleTextContextMenu`.
- **Serial / J-Link RTT, SSH / SFTP & BLE (`SerialViewModel`, `SerialToolPage`, `JLinkRttConfigBar`, `SftpClient`, `SshViewModel`, `SshToolPage`, `BleService`, `BleGattView`, `BleLogView`, `BleSessionView`, `BleDeviceCard`)**:
  - Fixed RTT Stream Capture when armed before connect, closed RTT capture file on unexpected drop, fixed RTT flush order, repaired `JLinkRttConfigBar` ComboBox sync, prevented mode switching during Connecting / waitingReconnect, refreshed Quick Send groups on edits, and enabled mouse drag-selection + `Ctrl+C` / right-click / double-click copy in both Serial/RTT (`SerialToolPage`) and BLE (`BleLogView`) log consoles (matching SSH).
  - Implemented real RFC-4180 CSV export for SSH logs, fixed SFTP `Home`/`Back` when remote home is `/` or on reconnect, added `clearLastError()` so the SSH error toast `×` dismisses backend errors, restored saved SSH alias & remembered DPAPI password on startup, guarded premature SFTP reconnect during auth, and added page-level `Ctrl+F`.
  - Fixed BLE GATT `N`/`I` pill switching, 5,000-row ring-buffer Pause tracking, added session status/error toast in `BleSessionView`, guarded `pairingBusy` in card overflow menu, and reset `connectState` on invalid address early return.
- **Firmware Diff, Crypto Lab & Protocol Lab (`FirmwareImage`, `FirmwareDiffModel`, `FirmwareDiffViewModel`, `FirmwareDiffPage`, `CryptoCalcViewModel`, `CryptoCalcPage`, `ProtocolCalcPage`)**:
  - Made Firmware Diff `saveSideAs()` atomic (never truncates to 0 bytes on serialization failure), preserved HEX/S19 `minAddress` when saving as BIN (no unintended `0xFF` padding), guarded 32-bit address wrap in HEX/S19 parsers, cleared partial segments & stale comparisons on load failure, scoped `Ctrl+Z` to visible non-text-input focus, synced row selection on `Diffs Only` toggle, aligned `diffBlocks`/`Next`/`Prev` across address gaps, and fixed `copySummary()` / `clearAll()` / control syncing.
  - Enabled strict `AbortOnBase64DecodingErrors` in Crypto Lab, fixed undefined `AppleTheme.selectionBg`/`selectionFg`, skipped hidden IV validation for ECB/CMAC/XXTEA, cleared stale outputs/hashes on failure, disabled `Copy` on truncated >16 KB previews, removed duplicate Enter hashing, and fixed Protocol Lab startup `ASCII / UTF-8` recompute + notice elision.

## [v4.10.2] - 2026-12-28

### Bug Fixes & Improvements
- **Wave Scope Blank Plot After MCU Reflash / Reboot & History Depth (`TelemetryProtocol`, `ScopeDataStore`, `WavePlotItem`)**:
  - Detected genuine MCU reboots / firmware reflashes in `EmbPlotCodec::resolveTimestampSec()` using two-frame monotonic confirmation, ignoring marker (`0xFF`) frames and minor cross-stream timestamp skew while unifying multi-stream 32-bit timer rollover — preventing false `"MCU Reset"` triggers and forward timebase teleports, and seamlessly continuing the live timeline (+10 ms seam with `"MCU Reset"` marker).
  - Added backward-timestamp session-restart detection (> 1.0 s) and per-stream monotonic clamping in `ScopeDataStore::pushBatch()` so reconnecting after a reflash/reboot immediately clears stale old timestamps and snaps the X-axis to live data instead of freezing blank on the previous session's X range.
  - Upgraded `ScopeStreamBuffer` from fixed 50k samples to dynamic-grow circular buffers (`4,096 -> 250,000` samples max): high-rate 2 kHz FOC telemetry now retains >2 minutes of waveform history while low-rate/event streams (`FSM`/`Flags`) stay compact (~32 KB), and `earliestTimeSec()` prefers periodic streams so `.embcap` replay doesn't stretch to ancient sparse events.
  - Added a subtle shaded left boundary (`History Start` / `Stream Start`) in `WavePlotItem` whenever the X-axis viewport extends past a group's oldest buffered sample.

## [v4.10.1] - 2026-12-25

### Bug Fixes & Improvements
- **Non-Preemptive J-Link RTT Disconnect (`JLinkSessionHub`, `JLinkRttConfigBar`)**:
  - Made J-Link RTT auto-reattach opt-in via a persistent `Auto-Reconnect J-Link on disconnect` checkbox in the shared J-Link RTT config bar (**default OFF**).
  - When OFF, any RTT read error / disconnect immediately stops RTT, calls `JLINKARM_Close()` to release the probe without calling `JLINKARM_Connect()`, and notifies the user — eliminating debugger/flasher preemption when switching to Ozone, Keil, or J-Flash.

## [v4.10.0] - 2026-12-25

### Large-File Utilities, Memory Ceilings & Runtime Hardening (Sprint 4)
- **Firmware Diff High-Speed Engine & Memory Bound (`FirmwareImage`, `FirmwareDiffModel`, `FirmwareDiffViewModel`, `FirmwareDiffPage`)**:
  - Replaced bitwise CRC-32 with a 256-entry lookup table (~15–25× faster on 16–64 MB binaries).
  - Replaced per-byte `std::upper_bound` binary searches in `FirmwareDiffModel::computeDiff()` with a monotonic two-pointer segment cursor + 16-byte `memcmp` fast path (~30–50× faster).
  - Rendered identical firmware rows via zero-overhead `Text.PlainText` and ASCII diff rows via `Text.StyledText` (eliminating 64 `<span>` HTML parses per identical row), fixed triple-diff in `reloadAndCompare()`, bounded `m_undoStack` to <= 128 MB, and moved firmware serialization & direct-buffer CSV/TXT diff report generation onto the `ExportService` worker thread.
- **Crypto Tools Throughput & Input Responsiveness (`CryptoEngine`, `CryptoCalcViewModel`, `CryptoCalcPage`)**:
  - Replaced scalar GF(2^8) `gfMul()` loops in AES MixColumns / InvMixColumns with precomputed `mul2/3/9/11/13/14` lookup tables (~15× faster AES encrypt/decrypt).
  - Offloaded `saveCipherOutputToFile()` to `ExportService::writeAsync(..., binaryMode = true)` and added a 220 ms debounce timer on hash/HMAC text inputs so editing HMAC keys with large files never stalls per keystroke.
- **Console Memory Cap, Faster Search & ProtocolUtils Fast Paths (`SerialLogModel`, `ProtocolUtils`, `SerialToolPage`, `SshToolPage`)**:
  - Enforced a strict 64 MB raw byte ceiling across both live and paused queues in `SerialLogModel` (even on wide 4–8 KB log lines).
  - Used direct `QString::contains()` for non-whole-word log search (~5–10× faster than PCRE2 regex) and separated `searchNavigated()` from background `searchHitsChanged()` so live log eviction never yanks viewport scroll during search.
  - Added printable-UTF8 fast path in `ProtocolUtils::formatTerminalPlainText()`, stack `QVarLengthArray<int, 16>` CSI parameters, and single-allocation lookup-table `formatHex()`.
- **MCP Server & Plugin Client Hardening (`McpServer`, `PluginBleClient`, `PluginTransportClients`)**:
  - Stopped mirroring BLE advertisements into `McpServer` while MCP is OFF, capped MCP BLE cache / concurrent clients (16) / socket idle timeout (15 s), cleared oversized 413 buffers, removed blocking `socket->flush()`, and cached `buildToolSchemas()`.
  - Bounded `PluginBleClient` MAC caches (2,048, cleared on scan start) and write queue (256 frames backpressure), switched `m_writePaceTimer` to `Qt::PreciseTimer` for full BLE OTA throughput, and added 1 MB TX backlog backpressure in `PluginSerialClient`.

## [v4.9.0] - 2026-12-25

### Startup, BLE & Console Smoothness (Sprint 3)
- **Faster Cold Startup & Stable Tool Lifecycle (`main.qml`, `ToolRegistry`, `ScopeViewModel`, `SerialToolPage`)**:
  - Lazy-loaded all 4 main-window modal popups (`settingsPopup`, `aboutPopup`, `pluginPopup`, `mcpPopup` — 1,160+ lines of QML) via `Loader` on first open, and stopped rebuilding `allToolsSnapshot` when `pluginPopup` is closed or on status-only updates.
  - Replaced `ToolRegistry::setToolEnabled()` / `moveTool()` full model resets (`beginResetModel`) with incremental `beginInsertRows` / `beginRemoveRows` / `beginMoveRows`, preventing sidebar toggles or reordering from tearing down live tool pages.
  - Deferred `ScopeViewModel` startup serial-port & external-codec disk scans until after the first UI frame and removed redundant synchronous `SerialToolPage.onCompleted` port enumeration.
- **Crowded-RF BLE Scanning Smoothness (`WinRtBleAdvWatcher`, `BleService`, `BleDeviceCard`, `BleScannerView`)**:
  - Added 150 ms per-`(MAC, advType)` off-GUI-thread packet coalescing in `WinRtBleAdvWatcher` (cutting cross-thread GUI events 10–30× while preserving `ADV_IND` + `SCAN_RSP` + `0xFF` vendor sections).
  - Cached parsed `BleParsedAdvPacket` in `BleService` so RSSI-only advertisement updates skip full AD decoding & hex formatting; capped `m_advCache` at 2,048 devices.
  - Lazy-loaded expanded AD record tables (and `⋮` action popup) in `BleDeviceCard.qml` via `Loader`, eliminating hidden `Repeater` churn on collapsed cards; gated `filteredBondedDevices` computation to Bonded tab only.
- **SSH & Serial Console Efficiency (`SshViewModel`, `SshToolPage`, `SerialToolPage`)**:
  - Replaced 530 ms HTML cursor string mutation in `SshToolPage.qml` with a lightweight GPU `Rectangle` overlay (zero `QTextDocument` relayout on blink) and lazy-loaded `SftpBrowserPane` (780 lines) until opened.
  - Gated `scrollToBottom` and cursor blink timer on page `visible` in both SSH & Serial consoles so hidden tabs do zero layout work during background logging.
  - Unified SSH ANSI line classification into a single pass, added `m_currentLineDirty` to avoid duplicate live-row updates, stopped idle SSH rate timer when disconnected, and cleaned up `%TEMP%\EmbStation_sftp_drag` on exit.

## [v4.8.0] - 2026-12-25

### Performance & Reliability Overhaul (Sprint 1 & Sprint 2)
- **Correctness & Concurrency Fixes**:
  - Fixed Windows binary `.embcap` capture corruption by passing `binaryMode = true` to `ExportService::writeAsync()` (`ScopeViewModel`).
  - Eliminated GUI/render-thread data race on `WavePlotItem` auto-Y bounds by resolving Y-range strictly on the GUI thread inside `updatePolish()`.
  - Eliminated potential Windows ConPTY read/write pipe deadlock in `SshTransport` & `SftpClient` by capturing `hRead` once before the reader loop (and passing `pendingEsc` in `SftpClient`).
  - Fixed `BleService::connectToDevice()` leaking the previous `QLowEnergyController` when directly switching targets.
- **Wave Scope 60 FPS GPU & Codec Pipeline (`WavePlotItem`, `ScopeDataStore`, `ScopeViewModel`, `TelemetryProtocol`)**:
  - Replaced per-sample `QHash` + modulo lookups across `WavePlotItem` (`resolveYRange`, Analog/Logic GPU curves, State overlay) with direct raw ring-buffer pointer scans.
  - Pooled `QSGGeometryNode`s & scratch vertex buffers in `PlotRootNode` (zero per-frame delete/new) and decoupled `m_curvesDirty` from `m_crosshairDirty` so mouse hover updates only cursor lines without rebuilding waveforms; skipped redundant 25 FPS full-canvas overlay repaints on static analog panes.
  - Eliminated $O(C^2)$ `channelLatestTexts` rebuilds via C++ dirty-flag caching, page-root QML binding, and 12 Hz replay text throttling; batched `setAllChannelsVisible()` into a single signal; stopped idle 4 Hz `metricsChanged()` emissions.
  - Coalesced consecutive `EmbPlot` frames per `streamId` within `EmbPlotCodec::feed()` and eliminated per-sample heap `QVector<double>` allocations; offloaded `.embcap` & direct-buffer CSV serialization onto `ExportService` worker thread with exact pre-allocation.
- **Serial / RTT / SSH / Plugin Throughput & Zero-Stall I/O (`JLinkSessionHub`, `SerialWorker`, `SerialViewModel`, `SshViewModel`, `PluginManager`, `AsyncFileWriter`)**:
  - Moved periodic COM hotplug enumeration off the GUI thread (adaptive 1s/3s async scan), eliminating the global 1 Hz SetupAPI UI stutter.
  - Upgraded `JLinkSessionHub::runWorker()` to a lock-free active-channel bitmask + versioned callback cache with bounded TX queue, added coalesced 2 MB backpressure RX batching in `JLinkRttTelemetrySource`, and added 25 ms RTT batching in `SerialViewModel`.
  - Replaced $O(N^2)$ `m_rxBuffer.remove(0, ...)` per-line memmove in `SerialWorker::handleRxBytes()` with single-pass cursor scanning, bounded `m_pendingEntries`, and 1 s capture flush throttling.
  - Added dedicated background `AsyncFileWriter` for Serial/RTT and SSH auto-save logs (zero GUI-thread disk writes/flushes) and reused a persistent 64 KB buffer in `NativeToolBackend::invoke()` instead of allocating & zero-filling 1 MB per call.
  - Cached `model.styledText` once per row in `SerialToolPage.qml`.

## [v4.7.6] - 2026-12-25

### Bug Fixes & Improvements
- **SSH Login Clean Output (`SshTransport`, `SshViewModel`, `SshToolPage`)**:
  - Stopped large ConPTY cursor jumps (e.g. BusyBox `resize` probing `ESC[999;999H` on login) from dumping 7–8 blank timestamped rows, and collapsed redundant consecutive blank lines to at most 1.
  - Pre-synced ConPTY dimensions before `openSsh()` (predicting SFTP drawer width) and added resize hysteresis when connected so Windows ConPTY no longer triggers a duplicate full-screen repaint of `password:` / `Last login:` right after authentication.
  - Updated password prompt hint to reflect direct terminal input.

## [v4.7.5] - 2026-12-25

### Bug Fixes & Improvements
- **SSH ConPTY Wrapping & Phantom Indentation Fix (`ProtocolUtils`, `SshViewModel`, `SshToolPage`)**:
  - Prevented `CSI G` / `CSI H` / `CSI f` cursor-column escapes on empty ConPTY continuation lines from padding 100+ phantom leading spaces, and widened default/minimum SSH ConPTY width to 240 cols (up to 512) so long Linux log lines no longer fragment mid-word across multiple timestamped rows.
- **Immediate Wheel-Up Scroll Lock & Aligned Search UX (`SshToolPage`, `SerialToolPage`)**:
  - Added `WheelHandler` on both SSH and Serial/RTT log views so scrolling up immediately unlocks auto-scroll without live floods yanking the viewport back to the bottom.
  - Aligned SSH search controls with Serial/RTT (`Ctrl+F`, `Aa`, `Word`, `▲/▼`, `Esc` clear/refocus).

## [v4.7.4] - 2026-12-24

### Bug Fixes & Improvements
- **SSH Terminal Text Selection & Copy (`SshToolPage`)**:
  - Upgraded SSH terminal output lines from plain `Text` to read-only `TextEdit` (`selectByMouse: true`) so users can drag-select any substring and copy via `Ctrl+C` or right-click (sending `0x03` SIGINT / pasting only when no text is selected), while keeping double-click full-line copy and seamless keyboard focus return.
  - Stopped pre-filling `Alias (Optional)` with the previous host's alias on startup or when typing a new Host/IP.

## [v4.7.3] - 2026-12-23

### Improvements
- **Subtle Waveform Drop Indicators (`ScopeDataStore`, `WavePlotItem`, `ScopeToolPage`)**:
  - Automatically records coalesced drop markers (250 ms merge window) at the exact MCU waveform timestamp whenever `EmbPlot` sequence gaps occur.
  - Renders drops non-intrusively on the waveform as a faint translucent dashed vertical hairline plus a tiny 7×5 px top-border downward triangle (zero text clutter), and highlights `Drop: N` in red on the bottom status bar when `N > 0`.
- **Pixel-Perfect Analog & Logic X-Axis Alignment (`WavePlotItem`)**:
  - Unified `leftMargin` (68 px) across Analog and Logic groups so vertical grid lines, hover crosshair, Reference Cursor A, and drop markers align strictly vertically across stacked panes.
- **Group Drag Ghost & Split View Ratio Persistence (`ScopeToolPage`, `main.qml`)**:
  - Clamped group/channel drag ghost inside viewport bounds, sized `groupDragGhost` snugly with opaque background, and enabled dragging across the entire group header bar when legend doesn't overflow.
  - Persisted Split View left/right pane ratio (`splitSecondaryRatio`) across restarts.

## [v4.7.2] - 2026-12-23

### Improvements
- **Preserve Manual Channel & Group Customizations Across MCU Schema Re-Sync (`ScopeDataStore`)**:
  - Tracked per-channel user customization flags (`userCustomizedName`, `userCustomizedGroup`, `userCustomizedColor`, `userCustomizedScaleOffset`) whenever the user manually renames channels/groups, drags channels between groups, deletes groups, or tweaks color/scale/offset.
  - Subsequent MCU `SCHEMA` frames (on MCU reset, reconnect, or periodic resend) now preserve user customizations instead of overwriting them or recreating deleted/renamed groups, while still registering new channels and updating units/state maps.
- **Compact Logic Pane Hover HUD Anti-Clip (`WavePlotItem`)**:
  - Used compact HUD typography/padding and clamped `boxY` within full item bounds so hover readouts on 1–2 track compact Logic panes never clip at the bottom edge.

## [v4.7.1] - 2026-12-23

### Bug Fixes & Polish
- **Wave Scope Smooth Hysteresis Auto-Y (`WavePlotItem`)**:
  - Eliminated Y-axis breathing/jitter during live high-frequency streaming by removing stride-parity aliasing (full-sample scan up to 16k points), adding an 18% headroom + 42% deadband hysteresis window (immediate expand on peaks, rock-steady hold during steady noise, gentle shrink when amplitude drops), and locking GPU grid lines with overlay Y-axis labels in O(1).
- **Drag-to-Reorder Plot Groups (`ScopeDataStore`, `ScopeViewModel`, `ScopeToolPage`, `ScopeChannelSidebar`)**:
  - Added `moveGroup()` reordering support so users can drag any plot group header bar (or its `⋮⋮` grip in the floating `Groups` panel) to reorder waveform groups freely while keeping single-click expand/collapse.
- **Compact Logic/State Track Height (`WavePlotItem`, `ScopeToolPage`)**:
  - Capped Logic/State bar thickness to 26 px and sized Logic groups proportionally to their visible track count in 1-column mode, returning vertical space to Analog waveform panes.
- **Auto-Save Waveform Captures (`ScopeViewModel`, `ScopeSourceBar`)**:
  - Aligned Wave Scope with Serial/RTT & SSH auto-save UX: automatically archives `.embcap` captures on Stop/Disconnect/Exit to `Documents/EmbStation/captures/` (configurable & toggleable via `Data ▾` menu with `Open Captures Folder`).

## [v4.7.0] - 2026-12-23

### Performance
- **GPU Scene Graph Wave Scope Renderer (`WavePlotItem`)**:
  - Upgraded `WavePlotItem` from software `QQuickPaintedItem` (`QPainterPath`) to native GPU `QQuickItem` (`ItemHasContents` + `QSGGeometryNode`) rendering for background, grid/zero/border lines, min-max decimated analog curves (`DrawLineStrip`), digital step-hold logic tracks (`DrawLineStrip` + `DrawTriangles`), event markers, playback limit, and cursor lines.
  - Decoupled sparse text/badges/state pills/hover HUD into a lightweight transparent `WavePlotOverlayItem` (`QQuickPaintedItem::Image`) throttled to ~25 FPS during live streaming (60 FPS on interaction), and skipped scheduling/rendering for collapsed plot groups.
- **High-Frequency EmbPlot RX Coalescing & Zero-Copy Codec (`ScopeViewModel`, `TelemetryProtocol`, `ProtocolUtils`)**:
  - Added 16 ms RX buffer coalescing (immediate flush at ≥64 KB) in `ScopeViewModel` so 500–2000 Hz J-Link RTT streams wake the GUI thread at most ≤60 Hz.
  - Added zero-copy `crc16Modbus(const char *, int)` overload and stack-allocated uniform frame buffers in `EmbPlotCodec`, eliminating per-frame heap allocations.

### UI Polish
- **Wave Scope Group Header, Widescreen Grid & Compact Icon Buttons (`ScopeToolPage`, `ScopeSourceBar`, `AppleButton`, `AppleFloatingPanel`)**:
  - Fixed horizontal centering for compact non-pill icon `AppleButton`s (`+`, `−`, `×`, `★`, `✎`) by removing horizontal padding when `width <= 32`.
  - Fixed right-edge clipping of the `×` close button in the floating `Groups` panel (`AppleFloatingPanel` title bar & default width).
  - Made the entire Wave Scope plot group header bar clickable (with subtle hover feedback) to expand/collapse groups directly.
  - Added a `1 Col` / `2 Col` widescreen grid layout toggle, shared X-axis in 1-column stack mode (only bottom-most expanded plot renders X ticks), and tighter plot/card margins to maximize waveform viewport area.
- **Persistent User Settings (`ScopeViewModel`, `ScopeToolPage`, `CryptoCalcPage`, `ProtocolCalcPage`, `FirmwareDiffPage`)**:
  - Persisted Wave Scope data source, protocol codec, J-Link RTT/Serial/TCP/UDP/Feeder/HID/WinUSB settings, `Auto Group` mode, and `1 Col / 2 Col` + panel visibility across restarts instead of resetting to `Motor FOC Sim`.
  - Persisted active tab/format preferences in Crypto Tools, Protocol Calc, and Firmware Diff.

## [v4.6.2] - 2026-12-22

### Bug Fixes
- **J-Link RTT & SSH Disconnect Button State Sync (`SerialViewModel`, `SerialToolPage`, `SshToolPage`)**:
  - Emitted `savedSessionsChanged()` on J-Link RTT manual disconnect, link loss, and connection error so saved device rows immediately transition from `Disconnect` back to `Connect`.
  - Scoped RTT row `isActive` strictly to the active RTT session ID (`m_activeRttSessionId`) instead of lighting up every saved RTT row simultaneously.
  - Unified `Cancel` state during `Connecting` phase across Serial/RTT top bar, config popover, and SSH config popover, and deferred saved-row list actions via `Qt.callLater`.

## [v4.6.1] - 2026-12-22

### Improvements
- **Multiple J-Link RTT History Profiles per MCU (`TerminalSessionStore`)**:
  - Extended J-Link RTT saved session identity from `device + iface` to `device + iface + speedKhz + upChannel/downChannel + rttAddress`, allowing the same MCU target with different RTT control block addresses, channels, or speeds to be saved, annotated, and switched independently (with automatic in-place migration of existing saved entries).

## [v4.6.0] - 2026-12-22

### Highlights
- **Modular Plugin C-ABI (`sdk/plugin_c/`)**:
  - Split the monolithic plugin API header into a stable **Core ABI** (`emb_plugin_core.h`, `apiVersion = 1`) plus independent, individually versioned capability headers:
    - `emb_scope_api.h` (`"emb.scope"` v1)
    - `emb_ble_api.h` (`"emb.ble"` v1)
    - `emb_serial_api.h` (`"emb.serial"` v1)
    - `emb_jlink_api.h` (`"emb.jlink"` v1)
    - `emb_ssh_api.h` (`"emb.ssh"` v1)
  - Plugins now acquire only the host capabilities they use via `host->query_interface(host_ctx, name, version, &iface_ctx)` with lazy host-side instantiation and permission + version gating — future module additions or upgrades never force unrelated plugins to bump versions or recompile.

## [v4.5.0] - 2026-12-22

### Highlights
- **Plugin C-ABI v3 Full Transport Export (`sdk/plugin_c/embstation_plugin_api.h`, `PluginTransportClients`)**:
  - Extended `emb_tool_host_vtable_t` to `EMB_TOOL_PLUGIN_API_VERSION = 3u`, exporting EmbStation's remaining native transport stacks behind permission gates so external plugins remain thin and driver-free:
    - **`serial.client`** (`PluginSerialClient`): COM port enumeration JSON, async UART open/close/read/write, and DTR/RTS control.
    - **`jlink.client`** (`PluginJLinkClient`): Shared `JLinkSessionHub` RTT Up/Down channel subscription (coexists symmetrically with Serial/RTT, Wave Scope, and SEGGER Ozone).
    - **`ssh.client`** (`PluginSshClient`): Native Windows ConPTY OpenSSH interactive shell + persistent SFTP list/upload/download client.
  - Added host unit test coverage for all v3 transport client vtables and state JSON snapshots.

## [v4.4.0] - 2026-12-22

### Highlights
- **Plugin C-ABI v2 & Native Host BLE Export (`sdk/plugin_c/embstation_plugin_api.h`, `PluginBleClient`)**:
  - Upgraded the pure C-ABI plugin interface cleanly to `EMB_TOOL_PLUGIN_API_VERSION = 2u` (removed legacy v1 compat shims).
  - Exported EmbStation's native Windows BLE stack to external plugins declaring `"ble.client"` via `host->ble` (`emb_ble_host_vtable_t`): WinRT active BLE advertisement scanning, GATT Service/Write/Notify channel, automatic `min(MTU-3, 244)` chunking & pacing, Bootloader auto-reconnect, live Link Parameters / PHY telemetry, and Windows Connection Interval Presets (`Default / Throughput / Balanced / Power`), keeping plugins thin with zero Qt/WinRT dependency.
  - Hardened `PluginBleClient` lifecycle with `QPointer` guards and a safe reconnect teardown delay.
- **External Plugin QML Context Fix (`EmbStation/qml/main.qml`)**:
  - Moved `toolHost`, `backend`, `tid`, `isBuiltin`, `isLoaded`, and `rev` onto the `Repeater` delegate root (`toolHolder`) so external disk QML plugins loaded by `pageLoader` always resolve `toolHost` and `backend` reliably (including across Split View reparenting and hot-reload).

## [v4.3.0] - 2026-12-22

### Highlights
- **BLE Link-Layer Control & Diagnostics (`WinRtBleLinkManager`, `IBluetoothLEDevice3/5/6`, `IBluetoothAdapter4`)**:
  - Live negotiated **Connection Interval** (`ms` & `×1.25ms`), **Slave Latency**, **Supervision Timeout**, and **TX/RX PHY** (`1M / 2M / Coded`) monitoring with real-time `ConnectionParametersChanged` & `ConnectionPhyChanged` events logged to the BLE Session Log.
  - **Preferred Connection Interval Presets**: switch between Windows `Default` (release preference), `Throughput`, `Balanced`, and `Power` presets with safe `IClosable::Close()` lifecycle cleanup before disconnect (no lingering ACL links).
  - **nRF Connect-Style `Refresh GATT` (Uncached)**: bypass Windows GATT cache (`BluetoothCacheMode_Uncached`) and re-discover services/characteristics after MCU firmware table changes.
  - **Security & Adapter Telemetry**: detect `LESC` vs `Legacy` pairing (`WasSecureConnectionUsedForPairing`) and probe local Bluetooth adapter capabilities (`2M PHY`, `Coded PHY`, `LESC`, `ExtAdv`).
- **BLE SMP Bonding & Unified Session Header (`WinRtBlePairingManager`, `BleSessionView.qml`, `BleScannerView.qml`)**:
  - Consolidated BLE Session header into a compact `Link & Security` telemetry pill + unified Apple-themed popover (`MTU / Interval / Latency / Timeout / PHY`, `Preferred Interval Preset`, `Security & Bonding`, `Auto-Reconnect`).
  - Enabled live `Start Scan / Stop Scan` directly inside the `Bonded` tab to check online `In Range` / RSSI status alongside `Refresh Bonds`.
- **Serial COM Descriptions & Cross-Page UI Alignment**:
  - Show friendly Windows COM port descriptions and handle unplug disconnect / auto-reconnect.
  - Fixed vertical toolbar alignment in `BleSessionView.qml`, `BleDeviceCard.qml`, `BleLogView.qml`, `FirmwareDiffPage.qml`, and `ScopeToolPage.qml`.

## [v4.2.4] - 2026-12-21

### Improvements & Alignment
- **Complete Tool Shortcuts (`Ctrl+1..9`) & SSH `Ctrl+D` Conflict Fix (`main.qml`, `SshToolPage.qml`)**:
  - Extended sidebar tool switching shortcuts from `Ctrl+1..6` to `Ctrl+1..9` to cover all 7 built-in tools plus external plugins.
  - Global `Ctrl+D` theme toggle now yields cleanly to the remote PTY (`EOF`) whenever the live SSH terminal input canvas is focused.
  - Updated Settings shortcut hint (`Enter Send`, `Ctrl+, Settings`, `Ctrl+1..9`), Wave Scope protocol modal (all 8 sources), and MCP `app_switch_tool` schema description (`ssh` included).
- **Documentation Alignment**: Reconciled keyboard shortcuts, mouse gestures (single reference cursor **A** vs hover crosshair, Groups-drawer right-click FFT, `Ctrl+Tab`, `Ctrl+,`), and `EmbPlot` `CMD`/`ACK` opcodes across `README.md`, `README.zh-CN.md`, and `docs/`.

## [v4.2.3] - 2026-12-21

### Bug Fixes
- **Split View Dual Headers & Steady Pane Behavior (`main.qml`)**:
  - Fixed Split View pane ordering using explicit `primarySlot` (left) and `secondarySlot` (right) containers with live-tool reparenting so primary is always left and Side Pane is always right regardless of `toolRegistry` index order.
  - Top bar now displays both left and right pane titles aligned directly with the SplitView divider in real time.
  - Clicking a tool in the left sidebar that is already open in the right split pane now switches active pane focus (`focusedSplitPane`) with sidebar highlight, top-bar accent underline, and a crisp focus-ring pulse — without flipping left/right panes. Also fixed `Side Pane` ComboBox selection sync when switching primary tools.

## [v4.2.2] - 2026-12-21

### Bug Fixes
- **Serial/RTT ANSI Control-Only Lines in ASCII Mode**: Prevented pure ANSI erase/control sequences (such as Zephyr shell prompt erase `\x1b[1;32mrtt:~$ \x1b[m\x1b[7D\x1b[J`, whose rendered text is empty) from falling back to raw HEX dump in ASCII view; such rows are now cleanly omitted in `ASCII` mode while remaining 100% lossless when switching to `HEX` or `BOTH`.
- **Symmetric J-Link RTT & Ozone Coexistence**: `JLinkSessionHub` now detects active external debuggers (`Ozone.exe` / `JLinkGDBServer.exe`) so connecting RTT never resumes a paused breakpoint, and automatically recovers (~6s tolerance) from transient J-Link bus errors when Ozone attaches, detaches, downloads, or resets the target — supporting arbitrary start/close order between EmbStation and Ozone.
- **Higher-Density Console & Compact UI Spacing**: Tightened log line height (`lineHeight: 1.0`, ~30% more visible log lines per screen across Serial/RTT, SSH, and BLE) and global layout tokens (`AppleTheme`: `pageMargin: 5`, `sectionGap: 4`, `cardPadding: 6`, `controlHeight: 26`, `toolbarHeight: 32`, slimmer sidebar & split handle).

## [v4.2.1] - 2026-12-21

### Bug Fixes
- **External Plugin Host/Backend Binding Order (`main.qml`)**: Delayed plugin `pageLoader` activation until `toolPane.toolHost` is resolved (`active: toolPane.isLoaded && (toolPane.isBuiltin || toolPane.toolHost !== null)`), ensuring `toolHost` and `backend` are always non-null during every plugin's `Component.onCompleted`.

## [v4.2.0] - 2026-12-21

### Highlights
- **Reusable 8-Edge Floating Window (`AppleFloatingPanel` in `EmbUI 1.0`)**: Smooth title-bar & empty-area drag, all 8 edges/corners resize, full wheel/click isolation shield, and translucent hover (`0.48 → 1.0`).
- **Wave Scope Upgrades**:
  - Floating translucent **`Groups`** panel with instant signal search filter, `All` / `None` visibility buttons, and right-click channel context menu (`Open FFT Spectrum…`, show/hide, move to new group) — giving plots 100% full width.
  - **Decoupled Radix-2 FFT Spectrum Analyzer (`ScopeFft` + lazy-loaded `ScopeFftPanel.qml`)**: zero startup overhead when unused; supports Visible X / Full Buffer, Hann window, `−DC` removal, Top-5 peak frequency badges, and hover frequency/amplitude crosshair.
  - **Lightweight A/B Time Cursors (`Δt` & `1/Δt Hz`)**: `Shift+Click` on any plot to place/toggle an orange **A** reference cursor (`Shift+Right-Click` to clear) without disturbing `Double-Click: Fit` or toolbar/status-bar space.
  - **Auto-Group on CSV Import**: importing CSV captures automatically clusters channels by value range.
- **Plugin Host Bridge Enhancements**: Added `toolHost.pickOpenFile()`, `toolHost.pickDirectory()`, `toolHost.openTool(toolId, asSplit)`, 1 MB–32 MB auto-growing C-ABI `backend.invoke()` buffer, and `--verify-plugin <dir>` CLI validator.

## [v4.1.0] - 2026-12-21

### Highlights
- **Standalone SSH Terminal (`Ctrl+3`)**: Native Windows ConPTY (`ssh.exe`) interactive terminal with direct keyboard/IME input, ANSI color rendering, inline session alias & note annotations, Windows DPAPI encrypted password persistence, and side-by-side MobaXterm-style SFTP browser (`sftp.exe` ConPTY) with native Windows OLE drag-out download (`CFSTR_FILEDESCRIPTORW` + `IStream` / `CF_HDROP`) and drag-in upload.
- **Unified Port Configuration UX**:
  - `AppleComboBox` dropdowns now auto-size to fit long COM port, USB HID/WinUSB, and SEGGER RTT channel labels without clipping, with elided-item hover tooltips.
  - Added clear, compact field labels across all port/connection popovers (`Serial / RTT`, `J-Link RTT`, `SSH`, `Wave Scope` all 8 sources, `BLE`, `Firmware Diff`, and `Crypto Lab`).
- **Reliable Window Geometry Persistence**: Fixed startup race and maximized-close clobbering so window size, multi-monitor position, and maximized state persist cleanly across restarts.
- **Version Metadata**: Embedded Windows EXE `VERSION` (`4.1.0`) and centralized C++ `EmbStation::kAppVersion`.

## [v4.0.0] - 2026-12-18

### Highlights
- **Native SEGGER J-Link RTT Integration**: Shared `JLinkSessionHub` (`JLink_x64.dll`) powering both `Serial / RTT` (replacing standalone RTT Viewer with ANSI colors, live Up/Down channel switching, 14,000+ MCU autocomplete, and RTT Control Block inspector) and `Wave Scope` simultaneously on a single probe.
- **Local AI MCP Server & EmbStation Skill**: Built-in localhost HTTP JSON-RPC (`2025-03-26`) + `--mcp-stdio` bridge for AI agents with read-only / read-write permission control, BLE/Serial/Scope/Firmware Diff/Crypto tools, and workspace `.agents/skills/embstation/SKILL.md`.
- **Wave Scope Upgrades**: Native USB HID & WinUSB Bulk transports, Local Feeder (Named Pipe / UDP), EmbPlot multi-stream + Logic/FSM lanes, `.eswave` capture save/load & CSV replay, and declarative JSON / native C-ABI `.dll` codecs.
- **BLE & Firmware Diff Enhancements**: Full `ADV_IND` + `SCAN_RSP` merging with `0xFF` vendor data parsing, `1B / 2B / 4B` Little/Big-Endian Firmware Diff inspection, automatic log file saving, and canvas-first compact UI layout.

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
