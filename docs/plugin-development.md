# Sidebar Tool Plugin Development

EmbStation supports external sidebar tools under both dynamic and **single-file static EXE** builds using a **QML UI + optional zero-Qt C-ABI DLL** plugin model.

## 1. Plugin Package Layout

Install folder: `%APPDATA%\EmbStation\plugins\<plugin-id>\` (or `plugins\<plugin-id>\` next to `EmbStation.exe` in portable mode). Install or remove directly via **`+ Tools & Plugins`** in the sidebar.

```text
my-tool/
├── manifest.json          # Required metadata & permissions
├── ui/
│   └── MainPage.qml       # Required QML entry page (can `import EmbUI 1.0`)
└── bin/
    └── backend.dll        # Optional pure C-ABI native backend
```

## 2. `manifest.json` Schema

```json
{
  "apiVersion": 1,
  "id": "acme.my-tool",
  "name": "My Tool",
  "version": "1.0.0",
  "description": "Short tool subtitle",
  "category": "Plugins",
  "iconGlyph": "MY",
  "entryQml": "ui/MainPage.qml",
  "backend": {
    "type": "none"
  },
  "permissions": ["clipboard", "export", "scope.sink"]
}
```

- `apiVersion`: `1` (stable Core ABI `emb_plugin_core.h`; individual host capability modules carry their own independent versions via `host->query_interface`).
- `backend.type`: `"none"` (pure QML) or `"c-abi"` (with `"path": "bin/backend.dll"` implementing [sdk/plugin_c/emb_plugin_core.h](../sdk/plugin_c/emb_plugin_core.h)).
- `permissions`: optional host capabilities acquired at runtime via `host->query_interface(host_ctx, name, version, &iface_ctx)`:
  - `"clipboard"`, `"export"`
  - `"scope.sink"` -> `"emb.scope"` v1 ([emb_scope_api.h](../sdk/plugin_c/emb_scope_api.h))
  - `"ble.client"` -> `"emb.ble"` v1 ([emb_ble_api.h](../sdk/plugin_c/emb_ble_api.h))
  - `"serial.client"` -> `"emb.serial"` v1 ([emb_serial_api.h](../sdk/plugin_c/emb_serial_api.h))
  - `"jlink.client"` -> `"emb.jlink"` v1 ([emb_jlink_api.h](../sdk/plugin_c/emb_jlink_api.h))
  - `"ssh.client"` -> `"emb.ssh"` v1 ([emb_ssh_api.h](../sdk/plugin_c/emb_ssh_api.h))

## 3. Host Services (`toolHost`) & UI Module (`EmbUI 1.0`)

Every external QML tool receives `toolHost` (`PluginHostBridge`) and `backend` (`NativeToolBackend`) in its scope:

- `toolHost.setStatus(text, active)` — updates the sidebar status badge & green indicator dot.
- `toolHost.copyText(text)` — copies to clipboard (requires `clipboard` permission).
- `toolHost.exportText(suggestedName, content, formatHint)` — opens native Save dialog and writes UTF-8 text asynchronously (requires `export` or `filesystem.export` permission).
- `toolHost.pickOpenFile(title, formatHint, initialDir)` / `toolHost.pickDirectory(title, initialDir)` — opens native Windows file (`CSV`, `LOG`, `JSON`, `TXT`, `ALL`) or folder selector.
- `toolHost.openTool(toolId, asSplit)` — switches to or opens another tool (e.g. `"wave-scope"`, `"serial"`, `"ssh"`) in Split View.
- `toolHost.getSetting(key, defaultVal)` / `toolHost.setSetting(key, value)` — persists plugin-scoped preferences. On Windows (`QSettings` registry `REG_SZ`), percent-encode JSON arrays/objects (`encodeURIComponent` / `decodeURIComponent`) so commas or quotes are never split.
- `toolHost.configureScopeSchema(streamId, schemaJson)` / `pushScopeSample(streamId, tsSec, values)` / `pushScopeMarker(tsSec, level, label)` — push live data directly into Wave Scope (requires `scope.sink` permission).
- `backend.invoke(method, jsonArgs)` — calls a loaded C-ABI DLL backend (auto-growing buffer up to 32 MB for large JSON responses).

Built-in Apple-styled components (`AppleButton`, `AppleCard`, `AppleBadge`, `AppleFloatingPanel`, `AppleSwitch`, `AppleSegmentedControl`, `AppleSlider`, `AppleTextField`, `AppleComboBox`, `AppleCheckBox`) are exposed to external QML files via `import EmbUI 1.0`. `AppleFloatingPanel` provides an 8-edge resizable, draggable floating overlay that absorbs mouse-wheel events so underlying plots do not zoom accidentally.

## 4. Headless Plugin Verification

Verify any unpacked plugin directory (checks `manifest.json`, QML compilation, C-ABI DLL loading, and initial `get_state`) before installing:

```powershell
.\releases\static\EmbStation.exe --verify-plugin "D:\path\to\my-tool"
```

See the minimal working example in [sdk/examples/sample-qml-tool/](../sdk/examples/sample-qml-tool/).
