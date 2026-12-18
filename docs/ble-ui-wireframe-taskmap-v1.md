# BLE UI 线框与改造任务映射（对标 Android nRF Connect）

- 项目：ble-win-tools
- 日期：2026-04-28
- 目标：在 Windows 桌面端实现与 Android nRF Connect 一致的信息架构与核心交互流程（等价映射）。

## 0. 实现同步（2026-04-29）

- BLE 会话页已按 nRF Connect 习惯调整：
  - 树区仅负责选中与浏览，不再承载操作按钮。
  - 读/写/订阅操作统一放在属性区（Properties）。
  - 写操作统一改为弹窗输入（支持 HEX/ASCII/UTF-8）。
  - 读回值/通知值按 UUID 缓存并显示在属性区下方 Readback 区。
  - 会话页主分栏与日志栏支持拖拽改宽/改高，避免小窗口遮挡。
  - Readback 区新增显示格式切换（HEX / STRING）。
- 串口工具已从占位态升级为可用工具页：
  - 端口枚举/刷新、打开/关闭。
  - 参数配置（波特率/数据位/停止位/校验位/流控）。
  - HEX/ASCII 发送、换行策略、周期发送。
  - 快捷发送列表（新增/删除/一键发送）。
  - 收发日志与 RX/TX 计数显示。
  - 串口页布局已按 SSCOM 主操作区先行对齐：参数栏 + 接收区 + 发送区 + 快捷发送区。
  - 接收区支持显示模式（HEX/ASCII/BOTH）、时间戳开关、暂停、过滤、清空。
  - 新增计数清零（RX/TX reset）与日志导出（CSV/JSON）。
  - 快捷命令支持本地持久化（重启后保留）。
  - 接收区新增日志标签过滤（RX/TX/ERR/INFO）。
  - 快捷命令支持编辑与上移/下移重排。
  - 导出支持自定义文件名（可输入带路径的目标文件名）。
  - 主界面工具栏右上角已移除独立 Scan 按钮，扫描入口统一保留在 BLE 页面内部。

## 1. 设计范围与原则

### 1.1 对标范围
- 对标 Android nRF Connect 的 BLE 主流程：扫描 -> 连接 -> GATT 浏览 -> Characteristic/Descriptor 操作 -> 日志查看与导出。
- 仅对标信息结构、交互路径、关键操作入口。
- 不复制品牌元素（Logo、图标资产、文案表述）。

### 1.2 桌面端等价映射
- 手机上的菜单入口映射为桌面的工具栏按钮、右键菜单、快捷键。
- 手机上的下拉刷新映射为桌面的刷新按钮与自动刷新开关。
- 手机上的底部操作栏映射为桌面的右侧操作面板。

## 2. 页面级线框（首期实现）

## 2.1 BLE 扫描页（Scanner）

```text
+----------------------------------------------------------------------------------+
| BLE | [Scan Start/Stop] [Filter] [Sort RSSI] [Export CSV] [Export JSON]         |
+----------------------------------------------------------------------------------+
| Filter Bar: Name contains [____]  MAC [____]  RSSI [-90 .. -30]  Connectable [x]|
+----------------------------------------------------------------------------------+
| Device List (virtualized)                                                        |
| -------------------------------------------------------------------------------- |
| [icon] DeviceName A                MAC A                RSSI -45   LastSeen 10ms|
|       Flags: Connectable, Bonded?                       [CONNECT]                |
| -------------------------------------------------------------------------------- |
| [icon] DeviceName B                MAC B                RSSI -78   LastSeen 80ms|
|       Flags: Non-connectable                               [DETAIL]              |
| -------------------------------------------------------------------------------- |
| ...                                                                              |
+----------------------------------------------------------------------------------+
| Status: scanning=ON, deviceCount=xx, updateRate=xx/s                             |
+----------------------------------------------------------------------------------+
```

交互要求：
- Scan 按钮状态与扫描状态双向绑定。
- 过滤与排序不阻塞扫描流；过滤更新采用节流刷新。
- 列表仅增量刷新变化项，避免全量重绘。

## 2.2 连接设备页（Device Session）

```text
+----------------------------------------------------------------------------------+
| < Back | DeviceName (MAC) | State: Connected | RSSI | MTU | PHY | [Disconnect]  |
+-------------------------------+-----------------------------------------------+
| Service/GATT Tree             | Operation Panel                                |
|-------------------------------|-----------------------------------------------|
| Service 1800                  | Target: Characteristic/Descriptor UUID        |
|  - Char 2A00 [R]              | Data Format: [HEX|ASCII|UTF-8]               |
|  - Char 2A01 [R]              | Input: [.................................]    |
| Service xxxx                  | [READ] [WRITE_REQ] [WRITE_CMD]               |
|  - Char yyyy [R/W/N/I]        | [SUB_NOTIFY] [SUB_INDICATE] [UNSUB]          |
|    - Desc 2901 [R]            | [DESC_READ] [DESC_WRITE]                      |
|    - Desc 2902 [R/W]          | Result: code/msg/value/time                   |
+-------------------------------+-----------------------------------------------+
| Realtime Log (pausable, filterable, ring-buffer)                                |
| [Pause] [Clear] [Keyword] [Export CSV] [Export JSON]                            |
| time | dir | object | op | status | payload                                     |
+----------------------------------------------------------------------------------+
```

交互要求：
- 左侧树与右侧操作目标联动，选中即更新操作上下文。
- 操作结果即时写入日志区并带时间戳和结果码。
- 高频通知时日志区批量刷新，不逐条触发布局。

## 2.3 BLE 日志导出页（可并入会话页）

```text
+----------------------------------------------------------------------------------+
| Export Scope: [Current Device | All BLE]    Format: [CSV|JSON]                  |
| Time Range: [From] - [To]     Include Fields: [x]payload [x]code [x]meta        |
| Path: [.................................................] [Browse]               |
| [Export Async]                                                                    |
+----------------------------------------------------------------------------------+
| Export Progress: 65%   Throughput: xxx lines/s   [Cancel]                        |
+----------------------------------------------------------------------------------+
```

交互要求：
- 导出任务异步执行，不锁主界面。
- 导出完成/失败提供文件路径与错误信息。

## 3. 组件清单（QML）

### 3.1 复用并改造的现有文件
- main.qml：主入口，保留 BLE/Serial 入口结构。
- BLEToolsMain.qml：从三标签原型升级为 Scanner + DeviceSession 主流程容器。
- ScannerPage.qml：升级为扫描主页面，补足过滤、排序、导出入口。
- ScanDeviceDelegate.qml：升级为高密度设备卡片，字段对齐 nRF Connect 关键信息。
- BLEToolsManager.qml：从模拟数据管理升级为状态聚合与命令路由层。

### 3.2 拆分新增组件（建议）
- BleTopBar.qml：扫描与导出快捷动作。
- BleFilterPanel.qml：名称/MAC/RSSI/连接性过滤器。
- BleDeviceListView.qml：虚拟化设备列表与增量刷新。
- BleGattTreeView.qml：服务树与快速定位。
- BleOperationPanel.qml：Read/Write/Notify/Descriptor 操作。
- BleSessionLogPanel.qml：会话日志、暂停、过滤、导出。
- BleExportDialog.qml：导出参数配置和进度。

### 3.3 首期不实现但保留接口的组件
- BleBridgePanel.qml：BLE-串口桥接配置面板（占位，不提供实际透传）。

## 4. 现有文件改造映射

## 4.1 页面级映射
- ScannerPage.qml：保留并重做布局逻辑，作为首屏。
- ConnectPage.qml：改造成 DeviceSessionPage（可新建后逐步替换）。
- BondedPage.qml：并入 Scanner 过滤维度（Bonded = true），后续可保留入口但共用列表。
- AdvertiserPage.qml：首期可降级为占位说明，避免与核心闭环抢开发资源。

## 4.2 管理层映射
- BLEToolsManager.qml：
  - 增加状态域：scanState、connectState、selectedDevice、selectedGattNode。
  - 增加命令域：scan/connect/disconnect/read/write/subscribe/descriptorReadWrite/export。
  - 增加事件域：operationResult、errorEvent、metricsUpdate。

## 4.3 资源与构建映射
- qml.qrc：新增组件与页面资源路径。
- ble-win-tools.pro：确认新增 QML 资源文件被打包。

## 5. 实施顺序（按文件可执行）

## 阶段 A：页面骨架与状态线
1. 改造 BLEToolsMain.qml：切为 Scanner + DeviceSession 双页流。
2. 改造 ScannerPage.qml：建立过滤栏、工具栏、设备列表容器。
3. 扩展 BLEToolsManager.qml：补全状态机字段与信号。

## 阶段 B：GATT 会话页
1. 新建/改造 DeviceSessionPage（可基于 ConnectPage.qml 演进）。
2. 新建 BleGattTreeView.qml 与 BleOperationPanel.qml。
3. 接入 Characteristic/Descriptor 全量操作入口。

## 阶段 C：日志与导出
1. 新建 BleSessionLogPanel.qml（支持暂停、过滤、清空）。
2. 新建 BleExportDialog.qml，接入 CSV/JSON 双导出。
3. 导出异步化并提供进度反馈。

## 阶段 D：性能收敛
1. 设备列表增量刷新与节流。
2. 日志环形缓存与批量刷新。
3. 高频 Notify 与串口 921600 并行压力回归。

## 6. 验收口径（UI 对标）

- 主流程一致：扫描 -> 连接 -> GATT -> 操作 -> 日志。
- 操作可达一致：Characteristic 与 Descriptor 均可读写。
- 信息密度一致：设备/服务/操作/日志关键字段完整可见。
- 桌面等价交互成立：键鼠操作效率不低于移动端流程。
- 高负载下可交互：列表滚动、按钮点击、页面切换无明显卡顿。

## 7. 风险与规避

- 风险：当前 QML 原型中存在未定义变量引用（如 filter）。
- 规避：先完成 Manager 状态收敛与组件契约，再切 UI 绑定。
- 风险：高频日志导致 ListView 重排卡顿。
- 规避：日志面板采用批量提交 + 固定窗口渲染 + 环形缓存。

## 8. 交付物清单（本轮）

- BLE 页面线框说明（本文件）。
- 组件拆分与现有文件映射。
- 文件级实施顺序与验收口径。
