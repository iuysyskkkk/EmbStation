# EmbStation AI Automation & Built-in MCP Interface

EmbStation includes a built-in localhost **MCP Server (Model Context Protocol, JSON-RPC 2.0 over Streamable HTTP)** and an **`EmbStation.exe --mcp-stdio`** bridge so AI assistants (Claude Code, Cursor, Antigravity, Codex, or custom agents) can inspect and operate the live workbench alongside you.

## 1. Architecture & Security

- **Localhost Only**: Strictly binds to `127.0.0.1:<port>` (default `27182`) and rejects non-loopback peers.
- **Opt-In & Instant Kill Switch**: Disabled by default (`AI · OFF` in the top bar); click to toggle ON/OFF at any time.
- **Bearer Token Auth**: Generates a random 128-bit hex token and writes `%LOCALAPPDATA%\EmbStation\mcp.json` while running (removed automatically on stop/exit).
- **Safety Policy**:
  - **Read-Only (Default)**: Permits read/inspect/scan/stats/CRC/hash/diff tools and blocks all hardware-write tools (`serial_open/close/send`, `ble_connect/disconnect/write_char`, `scope_send_command`).
  - **Read + Hardware Write**: Explicitly unlocks hardware write tools when needed.
- **Audit Log**: Records every call (timestamp, tool name, `OK / BLOCKED / ERROR`, summary) inside the `AI MCP` control panel.

## 2. Endpoints & MCP Methods

- `GET /health` — status, protocol version (`2025-03-26`), and current permission mode.
- `POST /mcp` (`Authorization: Bearer <token>`) — supports `initialize`, `notifications/initialized`, `ping`, `tools/list`, `tools/call`, `resources/list`, and `resources/read`.

## 3. Built-in Tools & Resources

| Category | Read-Only Tools | Write Tools (requires `Read + Hardware Write`) |
| :--- | :--- | :--- |
| **Workbench** | `app_status`, `app_switch_tool` (`ble`, `serial`, `ssh`, `wave-scope`, `protocol-lab`, `firmware-diff`, `crypto-lab`, or plugin ID) | — |
| **Serial / RTT** | `serial_list_ports`, `serial_read_logs` (UART & active J-Link RTT console logs) | `serial_open`, `serial_close`, `serial_send` |
| **BLE** | `ble_scan_start`, `ble_scan_stop`, `ble_get_devices`, `ble_get_gatt`, `ble_read_char` | `ble_connect`, `ble_disconnect`, `ble_write_char` |
| **Wave Scope** | `scope_get_channels`, `scope_get_stats`, `scope_push_marker`, `scope_auto_group` | `scope_send_command` |
| **Utilities** | `diff_compare_files`, `protocol_crc`, `crypto_hash` | — |

**Resources**: `embstation://status`, `embstation://scope/summary`, `embstation://ble/devices`.

## 4. Client Configuration

Open **`AI · OFF`** in the top bar → turn ON → click **`Copy STDIO Config`** (recommended, auto-reads token) or **`Copy HTTP Config`**:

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
