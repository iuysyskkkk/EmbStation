# EmbStation — 嵌入式工程师桌面工作台

> [简体中文](README.zh-CN.md) | [English](README.md)

**EmbStation** 是一款面向嵌入式 / MCU / 物联网工程师的一体化 Windows 桌面调试工具箱。采用简洁清爽的 Apple 风格界面（支持浅色 / 深色模式与任意双工具分屏），把日常高频用到的 **BLE 蓝牙调试、高速串口助手、实时波形示波器、固件差异比对、协议计算器、加解密实验室** 整合在一个轻量级软件中，并支持按需插拔自定义协议和侧边栏插件。

---

## 快速上手（免安装直接运行）

不需要配置 Qt 或编译环境，仓库内已提供**单文件静态版**：

- 直接下载运行：[releases/static/EmbStation.exe](releases/static/EmbStation.exe)（约 36 MB，零 DLL 依赖，拷到任意 Windows 10/11 电脑双击即用）
- 校验文件：[releases/static/SHA256SUMS.txt](releases/static/SHA256SUMS.txt)

---

## 核心功能一览

### 1. 蓝牙 BLE 调试（参考安卓 nRF Connect 风格）
- **完整广播与扫描响应捕获**：Windows 平台直接调用原生 WinRT 主动扫描 + 定时 HCI 脉冲刷新，稳定捕获 `ADV_IND` 与 `SCAN_RSP` 合并报文（解决高密度蓝牙环境下扫描响应丢失问题）。
- **广播数据透视**：点击设备卡片即可展开完整 AD 结构表，自动解码 Flags、完整/缩短设备名、16/32/128-bit 服务 UUID、Tx Power、**厂商自定义数据（`0xFF`，含 Apple iBeacon 解析）**，支持绿色 `SCAN_RSP` 来源标记、`RAW` 原始字节视图与一键复制。
- **灵活筛选与置顶**：支持按名称/MAC/厂商、广播 HEX 数据、RSSI 信号阈值、仅可连接设备过滤，支持星标收藏置顶。
- **GATT 全功能调试**：支持服务/特征/描述符发现（内置 SIG 标准与 Nordic NUS/DFU、BluFi 等常见厂商 UUID 名称表）、Read / Write / WriteNoResp、CCCD Notify/Indicate 订阅、实时 ATT MTU 显示、断线自动重连、以及 CSV / JSON 异步导出。

### 2. 高速串口助手（921600+ 波特率不卡顿）
- **独立后台收发线程**：大数据量高速刷屏下界面依然流畅，内置环形缓冲日志视图。
- **二进制协议友好**：支持 HEX / ASCII 收发、可配帧空闲断包时间、DTR / RTS 硬件流控开关。
- **自动校验与快捷指令**：发送时可自动追加 `CRC16-Modbus` / `CRC16-CCITT` / `Sum8` / `XOR8`；支持分组快捷发送指令（`quick-send.json`）、实时数据落盘与 TXT / CSV / JSON 导出。

### 3. 实时波形示波器（Wave Scope）
- **多数据源接入**：同时支持 **串口 (UART / USB-CDC)**、**J-Link RTT / OpenOCD (TCP)**、**UDP**、**本地管道/UDP 推流**，以及内置 **电机 FOC 多通道仿真源**（无硬件也能直接体验）。
- **模拟 + 逻辑混合显示**：支持多采样流、60 FPS 流畅绘图、模拟曲线与数字逻辑/状态轨同屏时间对齐、以及故障/事件标记线（Marker）。
- **分组与交互顺手**：
  - 支持直接拖拽通道跨分组调整；即使当前只有 1 个分组，拖到新增落点也能自动创建新分组；
  - 支持 **`Auto Group`** 一键按数值量级自动分组（例如电流、电压、转速自动分到独立 Y 轴），并提供自动分组模式开关；
  - 支持 `Ctrl + 滚轮` 缩放时间轴、`Shift + 滚轮` 缩放纵轴、同步十字游标读数、下发自定义参数滑块指令、以及波形配置 `.json` 导入导出与 CSV 导出。

### 4. MCU 固件差异比对（BIN / HEX / S19）
- **跨格式按地址精准比对**：直接拖入两个文件即可对比，支持 **BIN（可自定义基地址）**、**Intel HEX**、**Motorola S19 / S28 / S37** 任意两两跨格式按真实 Flash 地址对齐比对。
- **1B / 2B / 4B 与大小端切换**：工具栏一键切换 **1 字节 / 2 字节 / 4 字节** 显示宽度及 **LE（小端）/ BE（大端）** 模式，拼字查看 16/32 位指令或寄存器值的同时，仍保留**字内逐字节精准差异高亮**。
- **高效定位与导出**：支持仅看差异行、上下跳转差异块、跳转到指定十六进制地址、点击行查看底部解析明细，并支持导出 TXT / CSV 差异报告。

### 5. 协议计算器（Protocol Lab）
- **即时转换**：HEX 与 ASCII 实时互转。
- **多校验同步计算**：输入一帧报文同时给出 `CRC16-Modbus`、`CRC16-CCITT`、`CRC32`、`Sum8`、`XOR8` 结果。
- **字节序解析器**：一键按小端 / 大端解析 `UInt16` / `Int16` / `UInt32` / `Int32` / `Float32`。

### 6. 加密与哈希实验室（Crypto Lab）
- 纯 C++17 零外部依赖实现，离线安全可用：
  - 对称加解密：**AES-128/192/256**（ECB / CBC / CTR）、**AES-CMAC**、**国密 SM4**、**XXTEA**；
  - 摘要与签名：**MD5 / SHA-1 / SHA-256 / SHA-512 / SHA3 / BLAKE2b** 及 **HMAC**，支持直接拖入固件文件并按指定字节区间计算校验值；
  - 编码转换：Base64 / Base64URL / HEX / UTF-8。

### 7. 工作台通用体验与 AI 自动化（内置 MCP）
- **任意双工具分屏**：按 `Ctrl + \` 或在左侧栏任意工具上右键，即可把两个工具并排同时使用（例如一边看串口/BLE，一边看波形或算校验）。
- **明暗主题切换**：按 `Ctrl + D` 一键切换浅色 / 深色模式。
- **按需插拔侧边栏工具**：点击左侧栏底部的 **`+ Tools & Plugins`**，可隐藏不常用的内置工具、调整顺序、休眠释放内存，或导入自己的外部插件。
- **AI 助手直连（内置本地 MCP Server）**：点击顶部栏 **`AI · OFF`** 按钮即可开启仅本机回环（`127.0.0.1` + 随机 Bearer Token）的 MCP 服务，支持 **只读安全模式 / 读写模式** 分级与实时审计日志，一键复制配置即可让 Claude Code / Cursor / Antigravity 直接读串口、扫 BLE、分析波形统计、打波形异常标记或比对固件（详细规范见 [docs/ai-mcp-interface.md](docs/ai-mcp-interface.md)）。

| 快捷键 | 功能 |
|---|---|
| `Ctrl + D` | 切换浅色 / 深色主题 |
| `Ctrl + \` | 开启 / 关闭任意双工具分屏 |
| `Ctrl + 滚轮` | 波形图 X 轴（时间）缩放 |
| `Shift + 滚轮` | 波形图 Y 轴（幅值）缩放 |

---

## 开发者与扩展指南

### 1. 自定义波形协议与固件 SDK（可插拔架构）
波形工具只定义标准绘图与数据注入接口，中间协议解析层完全解耦，提供三种接入方式：
1. **内置 `EmbPlot` 二进制协议**（推荐）：支持多采样流、模拟/逻辑位域/状态枚举、事件标记与 CRC 校验。
   - MCU 端 C99 单头文件 SDK：[sdk/embplot_c/embplot.h](sdk/embplot_c/embplot.h)
   - PC 端 Python 推流脚本 SDK：[sdk/embplot_py/embplot.py](sdk/embplot_py/embplot.py)
   - 同时内置兼容 `CSV / Key:Val` 与 `JustFloat (VOFA+)`。
2. **声明式 JSON 解码器（免编译）**：用 JSON 描述帧头、字段类型与缩放系数即可解析自有私有帧，示例见 [sdk/examples/custom-codec-json/demo_frame_codec.json](sdk/examples/custom-codec-json/demo_frame_codec.json)。
3. **纯 C-ABI 动态库解码器（DLL 热加载）**：只需实现 [sdk/plugin_c/embstation_codec_api.h](sdk/plugin_c/embstation_codec_api.h)，**不依赖 Qt**，静态单文件版也可直接加载，示例见 [sdk/examples/sample-native-codec/sample_codec.c](sdk/examples/sample-native-codec/sample_codec.c)。

### 2. 侧边栏工具插件开发
支持通过 `manifest.json` + QML UI + 可选纯 C-ABI 后端（[sdk/plugin_c/embstation_plugin_api.h](sdk/plugin_c/embstation_plugin_api.h)）扩展独立侧边栏工具，可调用宿主剪贴板、文件导出与跨工具波形推送接口。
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
│   │   ├── app/                # 启动引导、ToolRegistry、plugin/PluginManager
│   │   ├── core/               # 协议工具、异步导出、剪贴板、窗口外观
│   │   └── tools/
│   │       ├── ble/            # BleService、WinRtBleAdvWatcher、BleAdvParser、GattUuidRegistry
│   │       ├── serial/         # SerialWorker、SerialLogModel、SerialViewModel
│   │       ├── scope/          # ScopeDataStore、WavePlotItem、PluggableCodecs、TelemetrySource
│   │       └── utility/        # protocol/、firmware_diff/、crypto/
│   ├── qml/                    # Apple 风格界面与各工具页面
│   └── resources/              # qml.qrc 与应用图标
├── sdk/                        # 固件 C99 SDK、Python SDK、C-ABI 头文件与插件示例
├── scripts/                    # 通用自动检测编译、测试、便携打包与静态编译脚本
├── releases/static/            # 预编译单文件静态版 EmbStation.exe + SHA256SUMS.txt
├── docs/                       # 架构与协议设计文档
└── tests/unit/                 # Qt Test 自动化单元测试（20 项用例）
```

### 4. 从源码编译、测试与静态打包

> **Windows BLE 提示**：建议使用 **Qt 6.9+ MSVC 64-bit** 套件以启用原生 WinRT BLE 主动扫描与 GATT 支持（MinGW 套件下串口、波形、比对、加解密等均可用，仅 BLE 为占位后端）。

`scripts/` 下的所有 PowerShell 脚本均会自动探测本机 Qt 6、Visual Studio（VS 2019/2022/2026+）与 `jom`：

```powershell
# 1. 编译 Release（自动优先选择 MSVC，否则回退 MinGW）
.\scripts\build.ps1

# 2. 编译并运行全部 21 项单元测试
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
.\scripts\build.ps1 -Kit static -Test     # 使用静态 Qt 套件运行 21 项单元测试
```

如果本机存在多个 Qt 版本或自定义安装路径，可通过脚本参数（`-QtVersion`、`-QtBin`、`-VsVarsBat`、`-MirrorUrl`）或环境变量（`EMBSTATION_QT_ROOT`、`EMBSTATION_QT_MSVC_BIN`、`EMBSTATION_QT_STATIC_BIN`、`EMBSTATION_VSVARS_BAT`）覆盖。

---

## 开源协议

- **EmbStation 源码与嵌入式 SDK（`sdk/`）**：采用 **[MIT License](LICENSE)**。`sdk/` 目录零 Qt 依赖，可直接集成至公司内部或商业 MCU 固件中而无 Copyleft 传染顾虑。
- **第三方运行库（Qt 6 开源版）**：桌面端基于 Qt 6 开源版（`QtQuick / QtSerialPort / QtBluetooth / QtNetwork`）构建；动态链接版本遵循 **LGPL-3.0**，单文件静态编译发行版（`releases/static/EmbStation.exe`）遵循 **GPL-3.0** 分发。详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

