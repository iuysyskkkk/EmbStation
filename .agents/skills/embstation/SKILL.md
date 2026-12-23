---
name: embstation
description: >-
  Operate a running EmbStation embedded workbench via its built-in localhost MCP server:
  scan BLE peripherals (ADV_IND + SCAN_RSP + 0xFF vendor data) & inspect GATT, read/send
  UART serial logs, analyze live Wave Scope channel statistics and drop AI anomaly markers,
  compare MCU firmware images (BIN/HEX/S19, 1B/2B/4B LE/BE), and compute exact CRC/hashes.
  Use whenever the user asks to inspect hardware telemetry, BLE advertisements, serial output,
  waveforms, or firmware diffs with EmbStation.
---

# EmbStation AI Workbench Skill

Use this skill to interact with a running **EmbStation** instance over its built-in localhost MCP server (`127.0.0.1`, Bearer token auth).

## 1. Prerequisites & Connection Discovery

1. EmbStation starts **`AI MCP`** automatically in **Read-Only** mode (`AI · RO`) on launch (if port `27182` is busy, it automatically falls back to the next free localhost port). Switch to **`Read + Hardware Write`** (`AI · R/W`) only when write tools are needed.
2. While running, EmbStation writes its live endpoint and token to:
   - `%LOCALAPPDATA%\EmbStation\mcp.json` (`url`, `port`, `token`, `permissionMode`).
3. **Two ways to invoke EmbStation tools**:
   - **Preferred (native MCP)**: Call the configured `embstation` MCP server tools directly if connected.
   - **Zero-config CLI fallback**: Run the bundled helper script (auto-reads `%LOCALAPPDATA%\EmbStation\mcp.json`):
     ```powershell
     powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/embstation/scripts/embstation_mcp.ps1" -Health
     powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/embstation/scripts/embstation_mcp.ps1" -ListTools
     powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/embstation/scripts/embstation_mcp.ps1" -Tool app_status
     powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/embstation/scripts/embstation_mcp.ps1" -Tool protocol_crc -ArgsJson '{"data":"01 03 00 00 00 02","as_hex":true}'
     ```

## 2. Safety & Hardware Protection Rules

- **Default is Read-Only (`AI · RO`)**: Never ask the user to enable `Read + Hardware Write` unless a hardware write action (`serial_open`, `serial_close`, `serial_send`, `rtt_open`, `rtt_set_channels`, `ble_connect`, `ble_disconnect`, `ble_write_char`, `ble_subscribe`, `ble_bond`, `ssh_send_command`, `scope_send_command`, `scope_control`) is explicitly needed for the user's request.
- If a write tool returns `Blocked by EmbStation Read-Only safety policy`, stop and ask the user to switch **Safety Policy** to **`Read + Hardware Write`** in EmbStation's top-bar `AI MCP` panel (and confirm the exact payload/command first if it affects actuators, motors, or flash memory).
- Always prefer **summarized / bounded queries** (`scope_get_stats`, `serial_read_logs` with `limit`, `ble_get_devices` with `name_filter`/`rssi_min`) rather than dumping huge raw buffers.

## 3. Recommended Workflows

### A. BLE Advertising & Vendor Data Inspection
1. Start active scan: `ble_scan_start` (captures merged `ADV_IND` + `SCAN_RSP` via WinRT + 2.5 s HCI pulse).
2. Wait 3–6 seconds so peripherals complete `ADV_IND` + `SCAN_RSP` cycles.
3. Query filtered devices:
   - `ble_get_devices` with `{"name_filter":"charging_dock","rssi_min":-85,"limit":20}`
   - Inspect `adRecords` (look for `0xFF Manufacturer Specific Data`, `fromScanResponse: true`, `rawAdvHex`, `advType`).
4. Stop scan when done: `ble_scan_stop`.
5. For GATT inspection on a connected device: `ble_get_gatt`, then `ble_read_char` (or `ble_write_char` in `R/W` mode).

### B. Wave Scope Real-Time Analysis & Annotation
1. Inspect active groups/channels: `scope_get_channels`.
2. Pull concise statistics over a recent window: `scope_get_stats` with `{"window_sec":5.0}` → check `min`, `max`, `mean`, `rms`, `span`, `latest`.
3. If an anomaly, overshoot, or threshold breach is detected, annotate the user's live waveform directly:
   - `scope_push_marker` with `{"label":"Vbus dip 21.4V","level":"warn"}` (`level`: `info` | `warn` | `fault`).
4. Organize messy multi-scale channels automatically: `scope_auto_group`.

### C. Serial Console Diagnostics
1. Check ports & active state: `serial_list_ports`, `app_status`.
2. Read recent frames: `serial_read_logs` with `{"limit":50}` or `{"tag":"RX","limit":40}`.
3. Send HEX/ASCII probe (requires `R/W` mode):
   - `serial_send` with `{"data":"01 03 00 00 00 02","as_hex":true,"checksum":"CRC16-Modbus"}`.

### D. MCU Firmware Diff (BIN / HEX / S19)
- Call `diff_compare_files` with exact paths, base addresses (for BIN), word width (`1`/`2`/`4`), and endianness (`le`/`be`):
  ```json
  {
    "file_a": "D:/fw/app_v1.hex",
    "file_b": "D:/fw/app_v2.bin",
    "base_b": "0x08000000",
    "width": 4,
    "endian": "le",
    "max_diffs": 25
  }
  ```

### E. Exact Protocol Checksums & Crypto Digests
- Never compute CRC16/CRC32/SHA-256 mentally — always call `protocol_crc` or `crypto_hash`.

## 4. Quick Tool Reference

| Tool | Mode | Key Arguments |
| :--- | :--- | :--- |
| `app_status` | RO | *(none)* |
| `app_switch_tool` | RO | `tool_id` (`ble`/`serial`/`ssh`/`wave-scope`/`protocol-lab`/`firmware-diff`/`crypto-lab`/plugin ID), `as_split` |
| `serial_list_ports` / `serial_read_logs` | RO | `limit`, `tag` (`RX`/`TX`/`ERR`/`INFO`; covers UART & active J-Link RTT logs) |
| `serial_open` / `serial_close` / `serial_send` | **R/W** | `port`, `baud_rate`; `data`, `as_hex`, `newline`, `checksum` |
| `rtt_list_channels` | RO | *(none — reports active J-Link RTT up/down channels & target MCU)* |
| `rtt_open` / `rtt_set_channels` | **R/W** | `device`, `interface`, `speed_khz`, `up_channel`, `down_channel` |
| `ble_scan_start` / `ble_scan_stop` / `ble_get_devices` | RO | `name_filter`, `rssi_min`, `limit` |
| `ble_get_gatt` / `ble_read_char` / `ble_get_link_info` / `ble_refresh_gatt` | RO | `node_key`, `node_type` |
| `ble_connect` / `ble_disconnect` / `ble_write_char` / `ble_subscribe` / `ble_bond` | **R/W** | `address`; `node_key`, `data`, `format`, `with_response`; `mode` (`none`/`notify`/`indicate`); `action` (`pair`/`unpair`) |
| `ssh_status` / `ssh_read_logs` / `sftp_list_dir` | RO | `limit`, `path` |
| `ssh_send_command` | **R/W** | `command`, `append_newline` |
| `scope_get_channels` / `scope_get_stats` / `scope_get_fft` / `scope_push_marker` / `scope_auto_group` / `scope_save_capture` | RO | `window_sec`; `channel`, `window_size`; `label`, `level`; `path`, `format` (`embcap`/`csv`) |
| `scope_send_command` / `scope_control` | **R/W** | `data`, `as_hex`; `action` (`pause`/`resume`/`clear`/`reset_view`) |
| `diff_compare_files` | RO | `file_a`, `file_b`, `base_a`, `base_b`, `width`, `endian`, `max_diffs` |
| `protocol_crc` / `crypto_hash` | RO | `data`, `as_hex` |

**Resources**: `embstation://status`, `embstation://scope/summary`, `embstation://ble/devices`.
