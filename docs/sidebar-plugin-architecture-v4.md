# 侧边栏工具插件化框架 V4 设计规范

- 项目：`EmbStation`（Embedded Workstation）
- 版本：V4.0 Design Spec
- 状态：设计定稿
- 适用范围：工作台壳层、侧边栏 `+` 工具管理、懒加载生命周期、外部插件包规范、纯 C-ABI 插件 SDK、跨工具服务桥接

---

## 1. 现状架构诊断与核心约束

基于当前源码（[AppBootstrap.cpp](file:///d:/Github/EmbStation/EmbStation/src/app/AppBootstrap.cpp)、[ToolRegistry.h](file:///d:/Github/EmbStation/EmbStation/src/app/ToolRegistry.h)、[SidebarNav.qml](file:///d:/Github/EmbStation/EmbStation/qml/components/SidebarNav.qml)、[main.qml](file:///d:/Github/EmbStation/EmbStation/qml/main.qml)）评估，现状有 1 个好底座和 4 个硬约束：

1. **已具备的良好底座**：`ToolRegistry` 已经是数据驱动的 `QAbstractListModel`，侧边栏导航、分类 Header、实时状态徽标、快捷键、双栏 Split View 均已完全解耦。
2. **硬约束 1 — 静态单文件 EXE 与 Qt `QPluginLoader` 互斥**：
   - EmbStation 现已支持 `-static -static-runtime` 编译为 35 MB 零 DLL 依赖的单文件 `EmbStation.exe`（[releases/static/EmbStation.exe](file:///d:/Github/EmbStation/releases/static/EmbStation.exe)）。
   - 在静态 Qt 宿主下，无法通过 Qt 官方 `QPluginLoader` 加载外部基于 Qt C++ 编译的 `.dll`（Qt 全局单例、事件循环、`QMetaObject` 和 CRT 堆无法跨静态 EXE 与外部 DLL 共享）。
3. **硬约束 2 — 启动全量实例化**：当前 `AppBootstrap` 把全部 6 个工具 ViewModel 作为成员变量在启动时一次性构造，并全部挂到全局 `rootContext`，工具增多后会导致冷启动变慢、内存常驻、上下文变量污染。
4. **硬约束 3 — 缺少动态卸载与休眠**：`ToolRegistry` 仅有 `registerTool()`，缺少 `unregisterTool()`、显隐控制、用户排序、实例销毁与组件缓存回收。
5. **硬约束 4 — 缺少稳定的宿主服务契约**：外部插件需要通过版本化的 `IHostServices` 访问主题、UI 组件库、导出、剪贴板、隔离配置与 Wave Scope 绘图注入接口。

---

## 2. 插件架构选型结论

对比三种主流桌面插件方案：

| 方案 | 插件形态 | 兼容静态单文件 EXE | 性能 | 隔离性 | 插件开发门槛 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| A. 动态 Qt 宿主 + `QPluginLoader` | 宿主动态链接 Qt；插件为独立 Qt C++ `.dll` | **否**（必须放弃单文件 EXE，且强绑定同一 Qt 小版本 + MSVC ABI） | 极高 | 低（崩一个全崩） | 高（须装同版本 Qt SDK） |
| **B. 混合轻插件（外部 QML + 纯 C-ABI DLL）【主方案】** | 插件包 = `manifest.json` + 外部 `MainPage.qml` + 可选无 Qt 依赖纯 C-ABI `backend.dll` | **100% 兼容**（静态 `QQmlEngine` 原生支持加载磁盘 `.qml`；纯 C DLL 不触碰 Qt ABI） | **很高**（原生 Qt Quick GPU 渲染 + 原生 C/C++/Rust 后端） | 中高（QML 沙箱 + 清晰 C 边界） | **低**（纯界面无需编译器；硬件/算法仅需单头文件编译纯 C DLL） |
| **C. Sidecar 独立进程插件【补充方案】** | 任意语言独立 `.exe` / Python，通过 Pipe / JSON-RPC 与宿主通信 | **100% 兼容** | 高（大数据走 Pipe/SharedMem） | **最高**（进程崩溃互不影响） | 中低（Python/Go/Rust/C++ 皆可） |

**最终定案**：采用 **“懒加载内置核 + 方案 B 混合轻插件为主 + 方案 C 独立进程为辅”** 的双轨插件架构：
- **保住静态单文件 EXE**：用户下载单个 `EmbStation.exe` 依然双击即用，同时随时能点击侧边栏 `+` 导入/卸载外部插件。
- **不要求插件作者装 Qt**：开发纯 UI 工具只需写 QML；开发高性能硬件/协议工具只需引入 1 个纯 C 头文件，用任意 C/C++/Rust 编译器编出几十 KB 的 `backend.dll` 即可。

---

## 3. 插件整体架构与生命周期

```mermaid
flowchart TD
    subgraph UI["Workbench Shell (main.qml + SidebarNav)"]
        Plus["侧边栏 '+' 按钮\n工具与插件管理面板"]
        Stage["主舞台 + Split View\nToolPageHost (动态 Loader + 错误边界)"]
    end

    subgraph Core["Plugin Runtime (src/app/plugin/)"]
        PM["PluginManager\n扫描 builtin + user plugins\n仅读 manifest.json (< 5ms)"]
        Reg["ToolRegistry V4\nregister / unregister / visibility / order"]
        Host["ToolInstanceHost\n按需懒加载 / 休眠释放 / 局部 QQmlContext"]
        Svc["HostServicesBridge (IHostServices)\nExport / Clipboard / ScopedSettings / Toast / ScopeSink"]
    end

    subgraph Backends["三种工具实现源"]
        B1["Built-in ToolFactory\n(BLE / Serial / WaveScope / Utilities)\n首次打开才 new ViewModel"]
        B2["External Hybrid Plugin\nfile:///.../MainPage.qml + LoadLibrary(backend.dll)"]
        B3["External Sidecar Plugin\nMainPage.qml + QProcess / NamedPipe JSON-RPC"]
    end

    Plus --> PM
    PM --> Reg
    Reg --> Stage
    Stage -->|"首次点击激活"| Host
    Host --> Svc
    Host --> B1
    Host --> B2
    Host --> B3
```

### 工具生命周期状态机

```text
  [Discovered] (仅读 manifest.json，0 内存/0 DLL)
       │ 用户点击侧边栏
       ▼
   [Active]    (创建 backend + 局部 QQmlContext + 加载 QML)
       │ 切换到其他工具
       ▼
 [Background]  (若 active==true 如串口/BLE已连接，继续保活；否则进入空闲计时)
       │ 用户右键“休眠释放” / 超出 LRU 上限 / 点击卸载
       ▼
  [Suspended]  (调用 backend.stop/destroy -> Loader.active=false -> FreeLibrary -> trimComponentCache)
```

---

## 4. 插件包标准规范与 `manifest.json`

### 4.1 存放路径与分发格式
- **本地安装目录**：`%APPDATA%\EmbStation\plugins\<plugin-id>\`（同时支持便携模式：若 `EmbStation.exe` 同级目录存在 `plugins\` 文件夹，则优先扫描同级目录）。
- **分发格式**：`.embplugin`（标准 ZIP 压缩包，用户点击侧边栏 `+` 选择 `.embplugin` 或直接拖拽进窗口即可自动校验解压安装）。

### 4.2 标准插件目录结构
```text
can-analyzer/
├── manifest.json          # 必填：插件元数据与权限声明
├── ui/
│   ├── MainPage.qml       # 必填：工具入口页（根元素为 Item 或 Page）
│   └── *.qml              # 可选：子组件
└── bin/
    └── backend.dll        # 可选：纯 C-ABI 后端（或 sidecar.exe）
```

### 4.3 `manifest.json` 完整 Schema
```json
{
  "apiVersion": 1,
  "id": "acme.can-analyzer",
  "name": "CAN Analyzer",
  "version": "1.0.0",
  "author": "Embedded Team",
  "description": "CAN-FD Bus Monitor & DBC Signal Decoder",
  "category": "Connect",
  "iconGlyph": "CAN",
  "entryQml": "ui/MainPage.qml",
  "backend": {
    "type": "c-abi",
    "path": "bin/backend.dll"
  },
  "permissions": [
    "scope.sink",
    "filesystem.export",
    "clipboard"
  ],
  "keepAliveWhenActive": true
}
```
- `backend.type` 支持：`"none"`（纯 QML 工具）、`"c-abi"`（纯 C 动态库）、`"sidecar"`（独立子进程）。
- `permissions`：最小权限声明，宿主在安装弹窗展示权限摘要，并按声明控制 `IHostServices` 能力开放。

---

## 5. 宿主桥接接口（`IHostServices`）与纯 C-ABI 插件 SDK

### 5.1 QML 侧自动注入（局部上下文隔离，告别全局污染）
宿主为每个工具页面创建独立的子 `QQmlContext`（不再往 `rootContext` 堆全局属性），向插件页面提供以下标准对象：
- **公共设计系统**：宿主提前注册模块 `import AppleTheme 1.0` 与 `import EmbUI 1.0`（暴露 `AppleButton`、`AppleCard`、`AppleSwitch`、`AppleComboBox`、`AppleTextField`、`AppleSlider`、`AppleBadge`、`AppleSegmentedControl`），插件无需自带任何 UI 控件库即可获得 100% 原生视觉一致性。
- **`toolHost` 对象**（由 `HostServicesBridge` 提供）：
  - `toolHost.setStatus(text, isActive)`：更新侧边栏与顶栏实时状态和呼吸灯。
  - `toolHost.notify(text, level)`：弹出统一 Toast 提示。
  - `toolHost.copyText(text)` / `toolHost.exportText(suggestedName, content)`：调用剪贴板与异步导出服务。
  - `toolHost.getSetting(key, defaultVal)` / `toolHost.setSetting(key, val)`：按 `plugin-id` 自动隔离的持久化配置。
  - `toolHost.pushScopeSample(streamId, timestampSec, valuesArray)` / `toolHost.configureScopeSchema(streamId, schemaJson)`：**直接向 Wave Scope 推送实时波形与逻辑通道**，任意工具插件无需重复开发示波器！
- **`backend` 对象**（当配置了 `c-abi` 或 `sidecar` 后端时自动注入）：
  - `backend.invoke(method, argsJson)` -> 返回结果 JSON 或异步回调。
  - `backend.onEvent(topic, payloadJson)` 信号 -> 接收后端异步推送（已自动按 25 ms 节流合批）。

### 5.2 纯 C-ABI 后端头文件（`sdk/embstation_plugin_api.h`）

```c
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "embstation_codec_api.h" // 复用 emb_scope_sink_vtable_t，支持插件直接推波形

#define EMB_TOOL_PLUGIN_API_VERSION 1

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*set_status)(void *host_ctx, const char *status_utf8, int is_active);
    void (*emit_ui_event)(void *host_ctx, const char *topic_utf8, const char *payload_json_utf8);
    void (*log_message)(void *host_ctx, uint8_t level, const char *msg_utf8);
    // 可选：直连 Wave Scope 高性能批量绘图接口（零 QML 序列化开销）
    const emb_scope_sink_vtable_t *scope_sink;
    void *scope_sink_ctx;
} emb_tool_host_vtable_t;

typedef void* emb_tool_handle_t;

typedef struct {
    uint32_t api_version;  // 必须填 EMB_TOOL_PLUGIN_API_VERSION
    const char *id;        // 与 manifest.json 一致

    emb_tool_handle_t (*create)(const emb_tool_host_vtable_t *host, void *host_ctx);
    void (*on_activated)(emb_tool_handle_t handle);
    void (*on_deactivated)(emb_tool_handle_t handle);

    // 处理来自 QML 的指令调用，将 UTF-8 JSON 结果写入 out_json（返回实际长度或负错误码）
    int32_t (*invoke)(emb_tool_handle_t handle,
                      const char *method_utf8,
                      const char *args_json_utf8,
                      char *out_json,
                      size_t out_cap);

    void (*destroy)(emb_tool_handle_t handle);
} emb_tool_plugin_t;

// 插件 DLL 唯一导出符号
typedef const emb_tool_plugin_t* (*emb_get_tool_plugin_fn)(void);

#ifdef __cplusplus
}
#endif
```

> **性能亮点**：UI 控制面（点按钮、改波特率、显示表格）走轻量 JSON `invoke/emit_ui_event`；而高频数据面（例如 CAN 插件解出 10 kHz 电机信号要画图）直接通过 `host->scope_sink->push_batch(...)` 走纯 C 原生内存直达 Wave Scope，**完全绕过 QML/JSON 序列化**！

---

## 6. 插件工程组织：独立工程 + 标准模板

**标准做法是“独立工程开发 + 引用宿主 SDK”**，绝不将第三方或业务专用工具合入主工程：

1. **场景 A：轻量纯 QML 工具插件（零编译）**
   - 直接新建一个文件夹，放 `manifest.json` + `ui/MainPage.qml`，在侧边栏 `+` 选择“从文件夹加载（开发模式）”，支持点击“热重载 QML”即时调试界面。
2. **场景 B：高性能硬件/协议工具插件（独立 CMake / Rust / C 工程）**
   - 独立仓库结构：
     ```text
     my-can-plugin/
     ├── CMakeLists.txt         # 只编一个共享库 backend.dll，零 Qt 依赖
     ├── include/
     │   └── embstation_plugin_api.h  (从 EmbStation/sdk/ 复制)
     ├── src/
     │   └── can_backend.cpp
     ├── manifest.json
     └── ui/
         └── MainPage.qml
     ```
   - 编译产出的 `backend.dll` 通常仅 20–200 KB，打成 `.embplugin` 即可分发给团队任意安装了 `EmbStation.exe` 的同事使用。
3. **内置核心工具（主工程内）的改造**
   - 将现有 6 个内置工具从 `AppBootstrap` 成员变量改为注册 `ToolFactory` 回调（首次打开才实例化 ViewModel）。
   - 用户可在侧边栏 `+` 管理面板自由勾选隐藏不常用的内置工具，保持界面永远清爽。

---

## 7. 侧边栏 `+` 工具管理中心 UI 交互设计

1. **侧边栏底部新增 `+ 工具与插件` 入口**（折叠态显示简洁 `+` 图标按钮）。
2. **点击打开模态管理抽屉/弹窗**，分三个标签页（使用 `AppleSegmentedControl`）：
   - **已启用工具**：列表显示所有内置与外部工具，支持拖拽/上下调整侧边栏排序、开关显隐、查看状态（运行中/已休眠/未加载），以及一键“休眠释放内存”。
   - **导入插件**：支持“安装 `.embplugin` 包”或“挂载本地插件目录（开发热重载模式）”，自动校验 `manifest.json` 与 `apiVersion` 并展示权限清单。
   - **协议解码器（Codecs）**：集中管理 Wave Scope 的外部 JSON 协议模板与 C-ABI `.dll` 解码器。
3. **错误边界保护**：当外部插件 QML 语法报错或 DLL 缺失导出符号时，仅在该工具内容区渲染友好的错误诊断卡片（含详细报错行号与“重新加载 / 卸载”按钮），绝不导致主程序白屏或崩溃。

---

## 8. 性能与内存量化目标

| 指标 | V4 目标 | 保障手段 |
| :--- | :--- | :--- |
| 冷启动耗时（即使安装 30 个插件） | `< 300 ms`（插件扫描 `< 5 ms`） | 启动仅读 `manifest.json`，严禁预加载 DLL 与 QML |
| 空闲常驻内存 | 仅加载当前打开的 1~2 个工具 | `ToolFactory` 懒实例化 + 非活跃页面 LRU 自动休眠 + `trimComponentCache()` |
| 插件推波形吞吐 | `>= 50 kHz` 连续无丢帧，UI 稳 60 FPS | C-ABI `scope_sink->push_batch` 绕过 QML + 独立 Worker 线程 + 16 ms 渲染节流 |
| 安装与卸载可靠性 | 热插拔零重启 | 先停后台线程/释放句柄 -> `Loader.active=false` -> `FreeLibrary` -> 更新 `ToolRegistry` |

---

## 9. 分阶段实施路线图

### Milestone 1：Wave Scope 内核升级 + `EmbPlot` 统一协议
- 新增 `IScopeDataSink`、`CodecRegistry`、`EmbPlotCodec`（完整实现 8B 对齐头、6 种帧、32-bit 微秒回绕展开、丢帧统计、`SCHEMA` JSON 位域拆包）。
- 重构 `ScopeDataStore` 为按 `streamId` 独立环缓的多采样流模型，支持 `analog` / `logic` / `state` 与 `Marker`。
- 将 IO/解码迁入独立 `ScopeAcquisitionWorker` 线程，`WavePlotItem` 增加 60 FPS 节流、逻辑多轨紧凑渲染、状态块与 Marker 竖线绘制。
- 新增 `LocalFeederSource`（Named Pipe + Local UDP）与 `sdk/embplot_c/embplot.h`、`sdk/embplot_py/embplot.py`。
- **验收**：单元测试覆盖 `EmbPlot` 编解码、位域拆包、32-bit 回绕、多采样流对齐；Python 脚本通过 Local UDP/Pipe 实时喂入 10 kHz 模拟流 + 变间隔 8 路逻辑流流畅出图。

### Milestone 2：可插拔协议解码器（JSON + 纯 C-ABI DLL）
- 实现 `DeclarativeJsonCodec` 与 `NativeDllCodecLoader`（基于 `sdk/embstation_codec_api.h`）。
- 在 Wave Scope 顶部协议栏接入动态列表与 `+ Load Codec` 管理界面。
- 提供 1 个最小示例 C-ABI 解码器工程并在静态 `EmbStation.exe` 下实测热加载成功。

### Milestone 3：侧边栏工具插件化框架
- `AppBootstrap` 改造为 `ToolFactory` 懒加载 + `HostServicesBridge`；将 `Apple*` 组件注册为 `EmbUI 1.0` QML 模块。
- 实现 `PluginManager`、`ToolRegistry::unregisterTool()`、`ToolInstanceHost`（独立局部上下文 + 错误边界 + 休眠回收）及 C-ABI 工具桥接。
- 在 `SidebarNav` 落地 `+` 工具与插件管理面板（排序/显隐/安装 `.embplugin`/开发目录热重载）。
- 提供 1 个纯 QML 示例插件和 1 个 C-ABI 后端示例插件（演示通过 `scope_sink` 往 Wave Scope 推图），在静态 `EmbStation.exe` 下完成端到端实测。
