# EmbStation — 嵌入式工程师桌面工作台

<p align="center">
  <a href="https://github.com/iuysyskkkk/EmbStation/releases"><img src="https://img.shields.io/github/v/release/iuysyskkkk/EmbStation?include_prereleases&label=Release&color=0A84FF" alt="GitHub Release"></a>
  <img src="https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-0078D6" alt="Windows 10/11 x64">
  <img src="https://img.shields.io/badge/C%2B%2B17-Qt%206-41CD52" alt="C++17 Qt 6">
  <img src="https://img.shields.io/badge/AI%20MCP-%E5%86%85%E7%BD%AE%2037%20%E4%B8%AA%E5%B7%A5%E5%85%B7-7C3AED" alt="内置 AI MCP Server">
  <img src="https://img.shields.io/badge/%E8%AF%AD%E8%A8%80-English%20%7C%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-orange" alt="中英文实时切换">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-blue" alt="MIT License"></a>
</p>

> [简体中文](README.zh-CN.md) | [English](README.md)

**EmbStation** 是一款面向嵌入式 / MCU / 物联网工程师的一体化 Windows 桌面调试工具箱（单文件免安装约 37 MB，支持中英文免重启实时切换、浅色/深色主题与任意双工具分屏）。把日常高频用到的 **BLE 蓝牙调试工具、高速串口调试助手与原生 J-Link RTT 终端、独立 SSH 终端与 SFTP 文件浏览、GPU 60 FPS 实时串口示波器（波形绘图）、MCU 固件差异比对与十六进制修补（BIN / HEX / S19）、协议计算器、加解密实验室** 以及 **内置本地 AI MCP 服务（37 个硬件调试工具）** 整合在一个轻量级原生应用中，并支持按需插拔自定义协议与侧边栏插件。

![EmbStation Wave Scope — GPU 加速 60 FPS 模拟与逻辑多流波形](docs/images/wave-scope.png)

---

## 界面预览

| 浅色模式 & 双工具分屏 | 协议计算器 | 加解密实验室 |
|---|---|---|
| ![浅色双屏分屏](docs/images/split-view-light.png) | ![协议计算器](docs/images/protocol-lab.png) | ![加解密实验室](docs/images/crypto-lab.png) |

---

## 快速上手（免安装直接运行）

不需要配置 Qt 或编译环境，已提供**单文件静态版**：

- 前往 [GitHub Releases](https://github.com/iuysyskkkk/EmbStation/releases/latest) 下载，或直接获取仓库内 [releases/static/EmbStation.exe](releases/static/EmbStation.exe)（约 37 MB，零 DLL 依赖，拷到任意 Windows 10/11 电脑双击即用）
- SHA-256 校验文件：[releases/static/SHA256SUMS.txt](releases/static/SHA256SUMS.txt)

---

## 核心功能一览

### 1. 蓝牙 BLE 调试
- **完整广播与扫描响应捕获**：Windows 平台直接调用原生 WinRT 主动扫描 + 定时 HCI 脉冲刷新，稳定捕获 `ADV_IND` 与 `SCAN_RSP` 合并报文（解决高密度蓝牙环境下扫描响应丢失问题）。
- **广播数据透视**：点击设备卡片即可展开完整 AD 结构表，自动解码 Flags、完整/缩短设备名、16/32/128-bit 服务 UUID、Tx Power、**厂商自定义数据（`0xFF`，含 Apple iBeacon 解析）**，支持绿色 `SCAN_RSP` 来源标记、`RAW` 原始字节视图与一键复制。
- **灵活筛选与置顶**：支持按名称/MAC/厂商、广播 HEX 数据、RSSI 信号阈值、仅可连接设备过滤，支持星标收藏置顶。
- **GATT 全功能调试、SMP 绑定与链路层参数管理**：支持服务/特征/描述符发现（内置 SIG 标准与 Nordic NUS/DFU、BluFi 等常见厂商 UUID 名称表）、Read / Write / WriteNoResp、CCCD Notify/Indicate 订阅、WinRT 原生 SMP 配对/删绑（独立 `Bonded` 页支持直接扫描在线状态与 `Refresh Bonds`，显示 `LESC` 状态）、实时链路参数观测（**ATT MTU**、**连接间隔**、**Latency**、**Supervision Timeout**、**TX/RX PHY**）与 Windows 间隔预设切换（`Default / Throughput / Balanced / Power`）、一键跳过缓存 **`Refresh GATT`**、断线自动重连及 CSV / JSON 异步导出。

### 2. 高速串口与原生 J-Link RTT 终端
- **串口 + 原生 SEGGER J-Link RTT 一体化**：独立后台收发线程，支持 UART / USB-CDC（实时显示 COM 硬件设备描述、1 s 常驻热插拔断链监测与自动重连）以及免 Telnet 的原生 J-Link RTT（运行时直接从本机 SEGGER `JLink_x64.dll` 动态读取完整 MCU 型号列表、单芯片多套 RTT 历史配置保存、自动扫描或指定控制块地址、连接后动态读取与切换 Up/Down 通道，并支持与 Ozone / JLinkGDBServer 双向共存及瞬时总线异常自动恢复）。
- **紧凑 ANSI 彩色日志与默认自动落盘**：完整支持 ANSI/VT100 彩色日志渲染、搜索关键字字符级高亮、默认自动保存日志文件、历史/收藏设备备注管理，以及单行输入框 `↑/↓` 历史回溯。
- **二进制协议与快捷指令**：支持 HEX / ASCII 收发、可配帧空闲断包时间、DTR / RTS 硬件流控、发送自动追加 `CRC16-Modbus` / `CRC16-CCITT` / `Sum8` / `XOR8`、分组快捷指令（`quick-send.json`）与 TXT / CSV / JSON 异步导出。

### 3. 独立 SSH 终端与 SFTP 文件浏览
- **交互式 OpenSSH 终端**：支持在终端区域直接键入命令、历史主机与别名备注管理、ANSI 彩色渲染与自动保存日志，可与串口/RTT 通过分屏同时使用。
- **内置 SFTP 文件浏览器**：支持路径栏与按钮目录切换、双击进入目录、文件拖拽上传以及直接拖出到 Windows 资源管理器任意位置下载。

### 4. 实时波形示波器（Wave Scope — GPU 加速多流示波器）
- **GPU 加速 60 FPS 高帧率绘图**：模拟曲线与数字逻辑全走 GPU 硬件加速，数万点高频采样同屏缩放依然稳定 **60 FPS 丝滑不掉帧**且 CPU 占用极低；支持**逐像素极值抽稀**（任意缩放比例 100% 保留窄脉冲尖峰）、**高频 RTT/串口大吞吐防卡顿缓冲**、每流 **50,000 点**深度缓存及**无抖动自适应 Y 轴**。
- **8 种数据源接入**：支持 **串口 (`Serial (COM / CDC)`)**、**原生 J-Link RTT（与串口/RTT 共享探针会话）**、**`TCP / RTT Bridge`**、**UDP**、**USB HID**、**USB Bulk (WinUSB)**、**本地管道/UDP 推流** 及内置 **电机 FOC 仿真源**（配置自动记忆）。
- **模拟 + 逻辑混合与自动录波回放**：模拟/逻辑区游标像素级对齐、轻量丢包刻度与事件标记、断开/退出默认自动保存 `.embcap` 录波，支持 `.embcap` / `.csv` 拖拽离线回放。
- **灵活布局、FFT 与游标**：支持 1/2 列网格、分组拖拽排序、浮动可缩放 `Groups` 面板与通道跨组拖拽、一键 `Auto Group`（MCU 重发 Schema 时保留自定义分组与配色）、右键 **Radix-2 FFT** 频谱分析、`滚轮 / Ctrl+滚轮 / Shift+滚轮` 缩放、`Shift+左键` 参考游标 **A**（测 `Δt` 与 `1/|Δt|`）、参数滑块下发及 `.json` 配置导入导出。

### 5. MCU 固件差异比对与修补（BIN / HEX / S19）
- **跨格式按地址精准比对**：直接拖入两个文件即可对比，支持 **BIN（可自定义基地址）**、**Intel HEX**、**Motorola S19 / S28 / S37** 任意两两跨格式按真实 Flash 地址对齐比对。
- **1B / 2B / 4B 与大小端切换**：工具栏一键切换 **1 字节 / 2 字节 / 4 字节** 显示宽度及 **LE（小端）/ BE（大端）** 模式，拼字查看 16/32 位指令或寄存器值的同时，仍保留**字内逐字节精准差异高亮**。
- **字节修补、差异同步与无损保存**：支持直接编辑单个十六进制字节，支持按 **单行 / 差异块 / 全部** 一键双向同步（`A → B` / `B → A`）与撤销（Undo），并可将修改后的镜像无损保存回 BIN、Intel HEX 或 Motorola S19/S28/S37。
- **高效定位与导出**：支持仅看差异行、上下跳转差异块、跳转到指定十六进制地址、点击行查看底部解析明细，并支持导出 TXT / CSV 差异报告。

### 6. 协议计算器（Protocol Lab）
- **即时转换**：HEX 与 ASCII 实时互转。
- **多校验同步计算**：输入一帧报文同时给出 `CRC16-Modbus`、`CRC16-CCITT`、`CRC32`、`Sum8`、`XOR8` 结果。
- **字节序解析器**：一键按小端 / 大端解析 `UInt16` / `Int16` / `UInt32` / `Int32` / `Float32`。

### 7. 加密与哈希实验室（Crypto Lab）
- 纯 C++17 零外部依赖实现，离线安全可用：
  - 对称加解密：**AES-128/192/256**（ECB / CBC / CTR）、**AES-CMAC**、**国密 SM4**、**XXTEA**；
  - 摘要与签名：**MD5 / SHA-1 / SHA-256 / SHA-512 / SHA3 / BLAKE2b** 及 **HMAC**，支持直接拖入固件文件并按指定字节区间计算校验值；
  - 编码转换：Base64 / Base64URL / HEX / UTF-8。

### 8. 工作台通用体验、多语言与 AI 自动化（内置 MCP）
- **任意双工具分屏**：按 `Ctrl+Tab` / `Ctrl+\` 或在左侧栏任意工具上右键即可并排双开，顶栏左右标题分别对齐对应分屏，点击左侧栏工具时自动切换焦点而不来回互换左右面板；窗口宽高重启自动记忆。
- **明暗主题（`Ctrl+D`）与中英文热切换（`EN` / `中`）**：内置浅色 / 深色主题（SSH 终端聚焦时自动让位给远端 `EOF`），顶栏一键切换 **English / 简体中文** 或在偏好设置中选择跟随系统，支持外置 JSON 语言包（`<exe目录>/i18n/*.json` 或 `%LOCALAPPDATA%\EmbStation\i18n\*.json`）免重启重载扩展。
- **按需插拔侧边栏工具**：点击左侧栏底部的 **`+ Tools & Plugins`**，可隐藏不常用的内置工具、调整顺序、休眠释放内存，或挂载外部插件（支持 `--verify-plugin <dir>` 命令行校验）。
- **AI 助手直连（内置本地 MCP Server，37 个工具）**：启动时默认以安全 **只读模式（`AI · RO`）** 自动监听本机回环（`127.0.0.1` + 随机 Bearer Token + 端口占用自动回退），内置 `EmbStation.exe --mcp-stdio` 桥接与 Agent Skill，支持 **只读 / 硬件读写** 权限分级与实时审计日志，一键复制配置即可让 Claude Code / Cursor / Antigravity / Codex 直接操作 BLE、串口/RTT、SSH/SFTP、波形示波器（统计/FFT/异常标记/录波）、固件比对、协议 CRC 与加解密（详细规范见 [docs/ai-mcp-interface.md](docs/ai-mcp-interface.md)）。

| 范围 | 快捷键 / 鼠标手势 | 功能 |
|---|---|---|
| **全局** | `Ctrl+1` ~ `Ctrl+9` | 快速切换侧边栏第 1–9 个工具 |
| **全局** | `Ctrl+Tab` / `Ctrl+\` | 开启 / 关闭任意双工具分屏（或右键侧边栏工具分屏） |
| **全局** | `Ctrl+D` | 切换浅色 / 深色主题（SSH 终端聚焦时发送远端 `EOF`） |
| **全局** | `Ctrl+,` | 打开工作台设置 |
| **串口 / RTT** | `Enter` / `↑` `↓` / `Esc` | 发送指令 / 回溯历史指令 / 清空发送栏 |
| **SSH 终端** | `Ctrl+Shift+C` / `Ctrl+V` / `右键` | 复制当前输出 / 粘贴到远端 PTY / 右键粘贴 |
| **波形图** | `滚轮` / `Ctrl+滚轮` / `Shift+滚轮` | 同时缩放 X+Y / 仅缩放时间轴 X / 仅缩放纵轴 Y |
| **波形图** | `左键拖拽` / `双击` / `右键` | 平移视图 / Fit（恢复 `Auto Y` + `Follow Live`）/ 单组恢复 `Auto Y` |
| **波形图** | `Shift+左键` / `Shift+右键` | 放置或取消参考游标 **A**（与悬停十字线测 `Δt` 和 `1/\|Δt\|`）/ 清除游标 **A** |

---

## 开发者与扩展指南

### 1. 自定义波形协议与固件 SDK（可插拔架构）
波形工具只定义标准绘图与数据注入接口，中间协议解析层完全解耦，提供三种接入方式：
1. **内置 `EmbPlot` 二进制协议**（推荐）：支持多采样流、模拟/逻辑位域/状态枚举、事件标记与 CRC 校验。
   - MCU 端 C99 单头文件 SDK：[sdk/embplot_c/embplot.h](sdk/embplot_c/embplot.h)
   - PC 端 Python 推流脚本 SDK：[sdk/embplot_py/embplot.py](sdk/embplot_py/embplot.py)
   - 同时内置兼容 `CSV / Key:Val` 与 `JustFloat`。
2. **声明式 JSON 解码器（免编译）**：用 JSON 描述帧头、字段类型与缩放系数即可解析自有私有帧，示例见 [sdk/examples/custom-codec-json/demo_frame_codec.json](sdk/examples/custom-codec-json/demo_frame_codec.json)。
3. **纯 C-ABI 动态库解码器（DLL 热加载）**：只需实现 [sdk/plugin_c/embstation_codec_api.h](sdk/plugin_c/embstation_codec_api.h)，**不依赖 Qt**，静态单文件版也可直接加载，示例见 [sdk/examples/sample-native-codec/sample_codec.c](sdk/examples/sample-native-codec/sample_codec.c)。

### 2. 侧边栏工具插件开发（模块化 C-ABI）
支持通过 `manifest.json` + QML UI + 可选零 Qt 依赖的纯 C-ABI 动态库后端扩展独立侧边栏工具：核心 ABI 保持稳定（[sdk/plugin_c/emb_plugin_core.h](sdk/plugin_c/emb_plugin_core.h)），按权限通过 `host->query_interface(...)` 动态获取独立版本化的宿主能力接口：
- `emb.scope`（[emb_scope_api.h](sdk/plugin_c/emb_scope_api.h)）、`emb.ble`（[emb_ble_api.h](sdk/plugin_c/emb_ble_api.h)）、`emb.serial`（[emb_serial_api.h](sdk/plugin_c/emb_serial_api.h)）、`emb.jlink`（[emb_jlink_api.h](sdk/plugin_c/emb_jlink_api.h)）、`emb.ssh`（[emb_ssh_api.h](sdk/plugin_c/emb_ssh_api.h)），以及宿主剪贴板、异步导出与持久化设置。
- 最小可运行 QML 插件示例：[sdk/examples/sample-qml-tool/](sdk/examples/sample-qml-tool/)

### 3. 架构文档与目录结构
- 整体架构概览：[docs/architecture.md](docs/architecture.md)
- 波形示波器与 `EmbPlot` 协议规范：[docs/embplot-protocol.md](docs/embplot-protocol.md)
- 侧边栏插件开发指南：[docs/plugin-development.md](docs/plugin-development.md)
- AI 自动化与内置 MCP 接口规范：[docs/ai-mcp-interface.md](docs/ai-mcp-interface.md)
- AI Agent Skill（开箱自动发现）：[.agents/skills/embstation/SKILL.md](.agents/skills/embstation/SKILL.md)

```text
EmbStation/
├── EmbStation/                 # 主程序工程 (Qt 6 + QML + C++17)
│   ├── EmbStation.pro
│   ├── src/
│   │   ├── app/                # 启动引导、AppVersion.h、ToolRegistry、plugin/、mcp/
│   │   ├── core/               # I18nManager 多语言、协议工具、异步导出、剪贴板、窗口外观
│   │   ├── transport/          # 公共传输层：UART/TCP/UDP/Pipe、JLinkSessionHub、USB、SSH/SFTP、拖拽下载、会话存储
│   │   └── tools/
│   │       ├── ble/            # BleService、WinRtBleAdvWatcher、WinRtBlePairingManager、WinRtBleLinkManager、BleAdvParser、GattUuidRegistry
│   │       ├── serial/         # SerialWorker、SerialLogModel、SerialViewModel (UART + 原生 RTT)
│   │       ├── ssh/            # SshViewModel (独立 SSH 终端 + SFTP 文件浏览)
│   │       ├── scope/          # ScopeDataStore、WavePlotItem、PluggableCodecs、ScopeFft、TelemetrySource
│   │       └── utility/        # protocol/、firmware_diff/、crypto/
│   ├── qml/                    # Apple 风格界面、EmbUI 组件库与各工具页面
│   └── resources/              # qml.qrc、应用图标与内置 JSON 语言包（en_US.json / zh_CN.json）
├── sdk/                        # 固件 C99 SDK、Python SDK、C-ABI 头文件与插件示例
├── scripts/                    # 通用自动检测编译、测试、便携打包、静态编译与发布脚本
├── releases/static/            # 预编译单文件静态版 EmbStation.exe + SHA256SUMS.txt
├── docs/                       # 架构、协议、插件与 MCP 设计文档
└── tests/unit/                 # Qt Test 自动化单元测试（29 项用例）
```

### 4. 从源码编译、测试与静态打包

> **Windows BLE 提示**：建议使用 **Qt 6.9+ MSVC 64-bit** 套件以启用原生 WinRT BLE 主动扫描与 GATT 支持（MinGW 套件下串口、波形、比对、加解密等均可用，仅 BLE 为占位后端）。

`scripts/` 下的所有 PowerShell 脚本均会自动探测本机 Qt 6、Visual Studio（VS 2019/2022/2026+）与 `jom`：

```powershell
# 1. 编译 Release（自动优先选择 MSVC，否则回退 MinGW）
.\scripts\build.ps1

# 2. 编译并运行全部 29 项单元测试
.\scripts\build.ps1 -Test

# 3. 仅运行测试 / 指定 MinGW / 编译并直接启动
.\scripts\build.ps1 -TestOnly
.\scripts\build.ps1 -Kit mingw -Config debug
.\scripts\build.ps1 -Run

# 4. 打包独立便携目录（dist/portable/，可加 -Zip）
.\scripts\package-win64.ps1 -Zip

# 5. 构建单文件静态 EXE（零 Qt/MSVC DLL 依赖，输出至 releases/static/）
.\scripts\build-qt-static.ps1             # 每台机器首次运行一次：自动拉取并编译静态 Qt 6
.\scripts\build-app-static.ps1            # 编译、校验零外部 DLL 依赖并生成 SHA256SUMS.txt
.\scripts\build.ps1 -Kit static -Test     # 使用静态 Qt 套件运行 29 项单元测试
```

如果本机存在多个 Qt 版本或自定义安装路径，可通过脚本参数（`-QtVersion`、`-QtBin`、`-VsVarsBat`、`-MirrorUrl`）或环境变量（`EMBSTATION_QT_ROOT`、`EMBSTATION_QT_MSVC_BIN`、`EMBSTATION_QT_STATIC_BIN`、`EMBSTATION_VSVARS_BAT`）覆盖。

---

## 开源协议

- **EmbStation 源码与嵌入式 SDK（`sdk/`）**：采用 **[MIT License](LICENSE)**。`sdk/` 目录零 Qt 依赖，可直接集成至公司内部或商业 MCU 固件中而无 Copyleft 传染顾虑。
- **第三方运行库（Qt 6 开源版）**：桌面端基于 Qt 6 开源版（`QtQuick / QtSerialPort / QtBluetooth / QtNetwork`）构建；动态链接版本遵循 **LGPL-3.0**，单文件静态编译发行版（`releases/static/EmbStation.exe`）遵循 **GPL-3.0** 分发。详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

