# EmbStation AI Automation & Built-in MCP Interface

EmbStation includes a built-in localhost **MCP Server (Model Context Protocol, JSON-RPC 2.0 over Streamable HTTP)** and an **`EmbStation.exe --mcp-stdio`** bridge so AI assistants (Claude Code, Cursor, Antigravity, Codex, or custom agents) can inspect and operate the live workbench alongside you.

## 1. Architecture & Security

- **Localhost Only**: Strictly binds to `127.0.0.1:<port>` (default `27182`) and rejects non-loopback peers.
- **Auto-Start in Read-Only Mode & Port Fallback**: Automatically starts in safe **Read-Only** mode (`AI · RO`) when EmbStation launches (configurable via **Auto-Start** in the top-bar `AI MCP` popover). If port `27182` is already occupied by another process or EmbStation instance, it automatically binds the next available localhost port (`27183..27202` or an ephemeral port) and records the actual port in `mcp.json`.
- **Bearer Token Auth**: Generates a random 128-bit hex token and writes `%LOCALAPPDATA%\EmbStation\mcp.json` while running (removed automatically on stop/exit).
- **Safety Policy**:
  - **Read-Only (Default on every launch)**: Permits read/inspect/scan/stats/FFT/CRC/hash/diff/SFTP-list tools and blocks all hardware-write tools (`serial_open/close/send`, `rtt_open/set_channels`, `ble_connect/disconnect/write_char/subscribe/bond`, `ssh_send_command`, `scope_send_command/control`).
  - **Read + Hardware Write**: Explicitly unlocks hardware write tools for the active session when needed.
- **Audit Log**: Records every call (timestamp, tool name, `OK / BLOCKED / ERROR`, summary) inside the `AI MCP` control panel.

## 2. Endpoints & MCP Methods

- `GET /health` — status, protocol version (`2025-03-26`), listening port, and current permission mode.
- `POST /mcp` (`Authorization: Bearer <token>`) — supports `initialize`, `notifications/initialized`, `ping`, `tools/list`, `tools/call`, `resources/list`, and `resources/read`.

## 3. Built-in Tools & Resources

| Category | Read-Only Tools | Write Tools (requires `Read + Hardware Write`) |
| :--- | :--- | :--- |
| **Workbench** | `app_status`, `app_switch_tool` (`ble`, `serial`, `ssh`, `wave-scope`, `protocol-lab`, `firmware-diff`, `crypto-lab`, or plugin ID) | — |
| **Serial / J-Link RTT** | `serial_list_ports`, `serial_read_logs`, `rtt_list_channels` | `serial_open`, `serial_close`, `serial_send`, `rtt_open`, `rtt_set_channels` |
| **BLE** | `ble_scan_start`, `ble_scan_stop`, `ble_get_devices`, `ble_get_gatt`, `ble_read_char`, `ble_get_link_info`, `ble_refresh_gatt` | `ble_connect`, `ble_disconnect`, `ble_write_char`, `ble_subscribe`, `ble_bond` |
| **SSH / SFTP** | `ssh_status`, `ssh_read_logs`, `sftp_list_dir` | `ssh_send_command` |
| **Wave Scope** | `scope_get_channels`, `scope_get_stats`, `scope_get_fft`, `scope_push_marker`, `scope_auto_group`, `scope_save_capture` | `scope_send_command`, `scope_control` |
| **Utilities** | `diff_compare_files`, `protocol_crc`, `crypto_hash` | — |

**Resources**: `embstation://status`, `embstation://scope/summary`, `embstation://ble/devices`.

## 4. Client Configuration

EmbStation starts with **`AI · RO`** active out of the box. Open **`AI · RO`** in the top bar → click **`Copy STDIO Config`** (recommended, auto-reads live port & token from `mcp.json`) or **`Copy HTTP Config`**:

```json
{
  "mcpServers": {
    "embstation": {
      "command": "D:/Github/EmbStation/releases/static/EmbStation.exe",
      "args": ["--mcp-stdio"]
    }
  }
}
```

## 5. Agent Skill (Auto-Discovered by AI Coding Agents)

This repository ships an Agent Skill at [`.agents/skills/embstation/SKILL.md`](../.agents/skills/embstation/SKILL.md) together with a zero-config PowerShell helper [`.agents/skills/embstation/scripts/embstation_mcp.ps1`](../.agents/skills/embstation/scripts/embstation_mcp.ps1) that automatically reads `%LOCALAPPDATA%\EmbStation\mcp.json` so AI agents can invoke EmbStation even before configuring an MCP client entry.
