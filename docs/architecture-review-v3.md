# 软件架构评审与工程重构设计（V3）

- 项目：`EmbStation`（Embedded Workstation 可扩展嵌入式工作站）
- 日期：2026-12-17
- 适用范围：C++ 后端分层、多工具扩展框架、工程目录规范、Apple 风格 UI 设计体系

---

## 1. 现状架构评审（发现的核心问题）

| 维度 | 现状问题 | 影响 | 优化方案 |
| :--- | :--- | :--- | :--- |
| **多工具扩展性** | `main.qml` 硬编码 `ble` / `serial` / `split` 三态切换，无法平滑接入新工具 | 后续增加 TCP/UDP、MQTT、CAN、OTA、协议解析、桥接等工具需大改主框架 | 引入数据驱动的 **`ToolRegistry`** + 左侧可折叠导航栏 + 泛型双栏对比容器 |
| **工程文件组织** | 所有 `.h/.cpp/.qml` 平铺在 `ble-win-tools/` 根目录，且残留 `AdvertiserPage.qml`、`BondedPage.qml`、`ConnectPage.qml` 等死文件 | 随着工具增多，目录迅速失控，模块边界模糊 | 落地标准分层目录：`src/{app,core,tools/<tool>}`、`qml/{theme,components,tools/<tool>}`、`resources/` |
| **分层冗余与重复** | `BleApp -> BleAppModel -> BleController` 存在无意义三层 1:1 透传；BLE 与 Serial 各自重复实现异步导出 `QThread::create` 和剪贴板逻辑 | 维护成本高、改一个接口要改三处 | 精简为 **View -> ViewModel -> Service/Worker** 清晰三层；抽离 `core/ExportService`、`core/ProtocolUtils`、`core/ClipboardHelper` |
| **UI 视觉语言** | 偏传统紧凑表格工具风，线条边框密集、控件圆角与色彩层级不统一 | 视觉噪音高，多工具场景下缺乏统一产品感 | 全面对齐 **Apple 官网 / macOS** 设计体系：大留白、无冗余边框的层次底色、胶囊主按钮、`AppleSwitch` / `AppleSegmentedControl`、克制字重层级 |

---

## 2. 目标分层架构

```mermaid
flowchart TD
    subgraph UI["QML Presentation Layer (qml/)"]
        Shell["Workbench Shell (main.qml + SidebarNav)"]
        Comp["Apple Design System (theme/ + components/)"]
        ToolPages["Tool Views (tools/ble, tools/serial, tools/utility, ...)"]
    end

    subgraph App["Application Layer (src/app/)"]
        Boot["AppBootstrap"]
        Reg["ToolRegistry (QAbstractListModel)"]
    end

    subgraph Tools["Tool Modules (src/tools/)"]
        BleVM["BleViewModel"] --> BleSvc["BleService + GattUuidRegistry"]
        SerVM["SerialViewModel"] --> SerWkr["SerialWorker (QThread) + SerialLogModel"]
        CalcVM["ProtocolCalcViewModel"]
    end

    subgraph Core["Shared Core Services (src/core/)"]
        Proto["ProtocolUtils (HEX/ASCII/CRC/Rate)"]
        Export["ExportService (Async TXT/CSV/JSON)"]
        Clip["ClipboardHelper"]
    end

    Shell --> Reg
    Shell --> ToolPages
    ToolPages --> Comp
    Boot --> Reg
    Boot --> BleVM
    Boot --> SerVM
    Boot --> CalcVM
    BleSvc --> Core
    SerVM --> Core
    CalcVM --> Proto
```

### 依赖规则（强约束）
1. **单向依赖**：`qml` -> `ViewModel` -> `Service/Worker` -> `core`，禁止反向依赖。
2. **工具隔离**：`src/tools/ble`、`src/tools/serial`、`src/tools/utility` 之间**禁止直接 `#include`**；未来如需“BLE-串口桥接”，应作为独立桥接工具模块通过 `AppBootstrap` 注入信号槽完成协作。
3. **线程边界**：串口 I/O (`SerialWorker`) 与文件导出 (`ExportService`) 均在工作线程执行，跨线程通信一律使用 `Qt::QueuedConnection`。
4. **UI 与业务解耦**：QML 只负责布局、交互与轻量状态；HEX 校验、CRC 计算、日志环形缓冲、UUID 映射、异步导出全部收敛在 C++。

---

## 3. 标准化工程目录规范

```text
EmbStation/
├── README.md
├── docs/
│   ├── architecture-review-v3.md
│   ├── requirements-baseline-v2.md
│   ├── ble-ui-wireframe-taskmap-v1.md
│   └── serial-requirements/
├── EmbStation/
│   ├── EmbStation.pro
│   ├── src/
│   │   ├── app/
│   │   │   ├── main.cpp
│   │   │   ├── AppBootstrap.h/.cpp
│   │   │   ├── ToolDescriptor.h
│   │   │   └── ToolRegistry.h/.cpp
│   │   ├── core/
│   │   │   ├── ProtocolUtils.h/.cpp
│   │   │   ├── ExportService.h/.cpp
│   │   │   └── ClipboardHelper.h/.cpp
│   │   └── tools/
│   │       ├── ble/
│   │       │   ├── BleService.h/.cpp
│   │       │   ├── BleViewModel.h/.cpp
│   │       │   └── GattUuidRegistry.h/.cpp
│   │       ├── serial/
│   │       │   ├── SerialWorker.h/.cpp
│   │       │   ├── SerialLogModel.h/.cpp
│   │       │   └── SerialViewModel.h/.cpp
│   │       └── utility/
│   │           ├── protocol/
│   │           │   └── ProtocolCalcViewModel.h/.cpp
│   │           ├── firmware_diff/
│   │           │   ├── FirmwareImage.h/.cpp
│   │           │   ├── FirmwareDiffModel.h/.cpp
│   │           │   └── FirmwareDiffViewModel.h/.cpp
│   │           └── crypto/
│   │               ├── CryptoEngine.h/.cpp
│   │               └── CryptoCalcViewModel.h/.cpp
│   ├── qml/
│   │   ├── main.qml
│   │   ├── theme/
│   │   │   └── AppleTheme.qml
│   │   ├── components/
│   │   │   ├── AppleBadge.qml
│   │   │   ├── AppleButton.qml
│   │   │   ├── AppleCard.qml
│   │   │   ├── AppleCheckBox.qml
│   │   │   ├── AppleComboBox.qml
│   │   │   ├── AppleSegmentedControl.qml
│   │   │   ├── AppleSlider.qml
│   │   │   ├── AppleSwitch.qml
│   │   │   ├── AppleTextField.qml
│   │   │   └── SidebarNav.qml
│   │   └── tools/
│   │       ├── ble/
│   │       ├── serial/
│   │       └── utility/
│   │           ├── protocol/       # ProtocolCalcPage.qml
│   │           ├── firmware_diff/  # FirmwareDiffPage.qml
│   │           └── crypto/         # CryptoCalcPage.qml
│   └── resources/
│       ├── qml.qrc
│       └── icons/
└── tests/
    └── unit/
        ├── unit_tests.pro
        └── tst_workbench.cpp
```

---

## 4. 如何新增一个工具（3 步即插即用）

以新增 `TCP / UDP 调试工具` 为例，**无需修改 `main.qml` 或 `SidebarNav.qml`**：

1. **后端模块**：在 `src/tools/network/` 下新增 `SocketViewModel.h/.cpp`，将其加入 `EmbStation.pro`。
2. **前端页面**：在 `qml/tools/network/` 下新增 `SocketToolPage.qml`，将其加入 `resources/qml.qrc`。
3. **注册工具**：在 `AppBootstrap.cpp` 中暴露上下文属性并调用一行 `m_toolRegistry.registerTool(...)`：
   ```cpp
   m_toolRegistry.registerTool({
       "network", "Network", "TCP / UDP Socket Debugger",
       "Connect", "NET", "qrc:/tools/network/SocketToolPage.qml",
       "Idle", false
   });
   ```
侧边栏导航、快捷键（`Ctrl+1..9`）、工具保活缓存、任意双栏分屏对比（Split View）以及顶栏实时状态会自动生效。

---

## 5. Apple 官网风格 UI 设计规范

- **色彩系统**：
  - Light：`#FFFFFF` 主画布、`#F5F5F7` 标志性浅灰二级表面、`#1D1D1F` 主文字、`#6E6E73` 次级文字、`#0071E3` Apple Blue 主操作色、`#D2D2D7` 发丝分隔线。
  - Dark：`#000000` / `#161617` / `#1D1D1F` 阶梯深色层次、`#F5F5F7` 主文字、`#86868B` 次级文字、`#2997FF` 亮蓝主操作色。
- **视觉层次**：优先通过表面明度差与慷慨留白（`12px~20px`）区分卡片与分区，减少生硬的 1px 网格线框。
- **标志控件**：主操作采用胶囊按钮（`radius: height / 2`）、开关采用 `AppleSwitch`、模式切换采用 `AppleSegmentedControl`、侧边栏采用 macOS 风格可折叠导航与圆角选中态。
