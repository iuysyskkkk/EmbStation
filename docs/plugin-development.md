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

- `backend.type`: `"none"` (pure QML) or `"c-abi"` (with `"path": "bin/backend.dll"` implementing [sdk/plugin_c/embstation_plugin_api.h](../sdk/plugin_c/embstation_plugin_api.h)).

## 3. Host Services (`pluginHost`) & UI Module (`EmbUI 1.0`)

Every external QML tool receives a `pluginHost` (`PluginHostBridge`) context object:

- `pluginHost.setStatus(text, active)` — updates the sidebar status badge & green indicator dot.
- `pluginHost.copyText(text)` — copies to clipboard (requires `clipboard` permission).
- `pluginHost.pickSaveFile(...)` / `pluginHost.writeTextFile(...)` — async/safe file export (requires `export` permission).
- `pluginHost.configureScopeSchema(streamId, schemaJson)` / `pushScopeSample(streamId, tsSec, values)` / `pushScopeMarker(tsSec, level, label)` — push live data directly into Wave Scope (requires `scope.sink` permission).
- `pluginHost.invokeBackend(method, jsonArgs)` — calls a loaded C-ABI DLL backend.

Built-in Apple-styled components (`AppleButton`, `AppleCard`, `AppleBadge`, `AppleSwitch`, `AppleSegmentedControl`, `AppleSlider`, `AppleTextField`, `AppleComboBox`, `AppleCheckBox`) are exposed to external QML files via `import EmbUI 1.0`.

See the minimal working example in [sdk/examples/sample-qml-tool/](../sdk/examples/sample-qml-tool/).
