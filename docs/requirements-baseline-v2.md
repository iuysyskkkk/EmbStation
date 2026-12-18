# BLE 串口工具需求基线（V2 已确认）

- 项目：ble-win-tools（Windows）
- 日期：2026-04-28
- 状态：需求已确认，可进入架构落地与开发阶段

## 1. 目标与边界

### 1.1 总体目标
- BLE 能力对齐 Android nRF Connect 核心闭环。
- 串口能力对齐 SSCOM 主要高频能力。
- 高吞吐下保持界面流畅，避免 UI 卡顿与长时间阻塞。

### 1.2 首期边界
- 实现 BLE 完整闭环（扫描、连接、GATT 浏览、GATT 操作、日志）。
- 串口实现 SSCOM 主要功能（不包含文件发送）。
- BLE-串口桥接：首期只做架构规划，不实现功能。
- 深浅色主题：二期实现，首期非阻塞项。

## 2. 已确认决策（冻结）

1. BLE 首期范围：完整闭环（是）。
2. Descriptor：要求全量读写（不仅 CCCD）。
3. 串口文件发送：首期不支持。
4. 串口性能：验收覆盖 921600。
5. 日志导出：CSV 与 JSON 都支持。
6. 快捷发送项：数量不限制（需支持可扩展与滚动/分组）。
7. 深浅色主题：二期。
8. BLE-串口桥接：只做架构设计，暂不实现。
9. BLE UI 设计：首期直接参考 Android nRF Connect 的信息架构与交互流程。

## 3. 功能需求：BLE（对齐 nRF Connect）

### 3.1 设备扫描
- 开始/停止扫描。
- 列表字段：设备名、MAC、RSSI、可连接标识、更新时间。
- 名称/MAC 过滤、RSSI 排序。
- 重复设备合并与增量刷新。
- 导出扫描结果：CSV、JSON。

### 3.2 连接管理
- 连接/断开。
- 状态机：Connecting/Connected/Disconnected/Timeout。
- 自动重连（开关、间隔、次数）。
- 断连原因记录（错误码与描述）。

### 3.3 GATT 浏览
- 自动发现 Services/Characteristics/Descriptors。
- 树形展示 UUID、属性、句柄信息（可得则展示）。
- 标准 UUID 友好名称映射。

### 3.4 GATT 操作
- Characteristic Read。
- Characteristic Write Request/Write Command。
- Notify/Indicate 订阅与取消。
- Descriptor 全量 Read/Write。
- 数据格式：HEX、ASCII、UTF-8（最少保证 HEX+ASCII）。

### 3.5 BLE 日志
- 字段：时间戳、方向（RX/TX/Event）、模块、结果码。
- 能力：清空、暂停、过滤、导出 CSV/JSON。
- 大日志环形缓冲，内存上限可配置。

### 3.6 BLE UI 对标（Android nRF Connect）
- 首期 BLE 页面布局、操作路径、信息层级直接参考 Android nRF Connect。
- 对标页面最小集合：扫描页、已连接设备页、GATT 服务树页、特征详情操作区、日志区。
- 对标交互最小集合：
  - 扫描启动/停止与过滤。
  - 连接后服务树展开/收起。
  - Characteristic Read/Write/Notify 入口与结果反馈。
  - Descriptor Read/Write 入口与结果反馈。
- 平台适配说明：
  - 仅参考交互与结构，不复制其品牌资产、图标与文案。
  - 在 Windows 桌面端按鼠标/键盘习惯做等价映射（如右键菜单、快捷键、可调整面板）。

## 4. 功能需求：串口（对齐 SSCOM 主要功能）

### 4.1 串口基础
- 枚举、刷新、打开、关闭。
- 参数：波特率、数据位、停止位、校验位、流控。
- 状态：当前配置、连接状态、收发计数。

### 4.2 发送能力
- 手动发送。
- HEX/ASCII 发送模式。
- 周期发送（间隔 ms 可配）。
- 换行策略可配（无/CR/LF/CRLF）。
- 不包含文件发送（首期明确排除）。

### 4.3 接收能力
- HEX/ASCII 显示切换。
- 时间戳开关。
- 自动滚动、暂停显示、清空。
- 导出 CSV/JSON。
- 当前实现补充：接收区支持 HEX/ASCII/BOTH 三种显示模式，并提供关键字过滤。

### 4.4 快捷发送
- 快捷项数量不设上限。
- 支持新增、编辑、删除、排序、分组（至少支持滚动列表）。
- 支持一键发送与命中统计。
- 持久化策略：默认本地持久化（Windows 平台使用 Qt Settings/注册表），用于当前机器快速恢复。
- 配置共享能力（新增，待校核后开发）：
  - 支持“导出配置”与“导入配置”，文件格式固定为 JSON。
  - 导出交互：点击导出后直接弹出“另存为”对话框，默认文件名为 `quick-send.json`，用户确认保存路径。
  - 导入交互：点击导入后直接弹出“选择文件”对话框，用户选择 JSON 配置文件。
  - UI 约束：不提供路径输入框，不要求用户手动输入文件路径。
  - 导入规则：导入成功后覆盖当前快捷发送列表，并给出成功/失败提示。
  - 异常处理：文件不存在、格式非法、JSON 结构不合法时，需给出明确错误信息且不破坏当前列表。

## 5. 性能与流畅度要求（强约束）

### 5.1 UI 与线程
- UI 主线程仅负责渲染与交互。
- BLE I/O、串口 I/O、解析、日志落盘全部在工作线程执行。
- 跨线程通信统一使用 Qt 队列信号槽，禁止直接跨线程对象访问。

### 5.2 刷新策略
- 高频数据进入内存队列后批量刷新 UI（16~50ms 可配置）。
- 日志视图增量渲染，禁止逐包触发重排。
- 视图层支持分页或窗口化，避免一次性挂载全部历史数据。

### 5.3 性能验收
- 串口 115200：30 分钟稳定收发（必达）。
- 串口 921600：覆盖验收并达到可用标准（必达）。
- BLE Notify 高频流：连续 10 分钟稳定。
- 大日志场景下 UI 可继续切页、点击与操作，不得卡死。

## 6. 架构设计（首期落地）

### 6.1 分层架构
- UI Layer（QML）：页面展示、用户交互、轻量格式化。
- ViewModel Layer（QObject/QAbstractListModel）：状态聚合、命令调度、节流刷新。
- Service Layer：BleService、SerialService、LogService、ExportService。
- Infrastructure Layer：平台 API 适配、文件系统、时间源、配置存储。

### 6.2 模块边界
- BLE 域：扫描、连接、GATT、通知订阅、错误恢复。
- 串口域：端口管理、参数配置、收发队列、周期发送。
- 日志域：统一事件模型、环形缓存、导出。
- 配置域：用户偏好、最近连接、快捷发送项持久化。

### 6.3 并发模型
- 线程建议：
  - UIThread
  - BleWorkerThread
  - SerialWorkerThread
  - LogWriterThread
- 数据流：I/O 线程 -> 无锁/低锁队列 -> 聚合器 -> UI 批量刷新。
- 背压策略：当 UI 消费慢时优先保留最新数据并记录丢帧计数（仅显示层可丢，底层计数不丢）。

### 6.4 错误与恢复
- 所有错误统一映射：错误码、模块、简述、建议动作。
- 自动重连策略具备最大重试与退避间隔。
- I/O 异常不允许传播阻塞 UI 事件循环。

### 6.5 可观测性
- 指标：RX/TX 速率、队列长度、UI 刷新耗时、掉帧计数、导出耗时。
- 提供 Debug 面板（可隐藏）用于性能定位。

### 6.6 BLE 页面结构基线（对标约束）
- 扫描页：设备列表 + 过滤栏 + 扫描控制区 + 连接动作。
- 连接页：设备状态卡片 + 基本链路信息（连接状态、MTU、RSSI 可得项）。
- GATT 页：Service/Characteristic/Descriptor 三层树结构，支持快速定位。
- 操作面板：Read/Write/Notify/Indicate/Descriptor 操作区统一布局。
- 日志面板：固定字段列（时间、方向、对象、结果、摘要），支持筛选与导出。

## 7. 工程文件标准化设计

### 7.1 目录规范（目标形态）

```text
ble-win-tools/
  src/
    app/
      AppBootstrap.cpp
      AppBootstrap.h
    ble/
      BleController.cpp
      BleController.h
      BleService.cpp
      BleService.h
      gatt/
        GattTreeModel.cpp
        GattTreeModel.h
    serial/
      SerialController.cpp
      SerialController.h
      SerialService.cpp
      SerialService.h
    logging/
      LogService.cpp
      LogService.h
      LogRingBuffer.h
      LogExporter.cpp
      LogExporter.h
    shared/
      EventTypes.h
      ErrorCodes.h
      ThreadUtils.h
      SettingsStore.cpp
      SettingsStore.h
  qml/
    pages/
      Ble/
      Serial/
    components/
    themes/
  resources/
    qml.qrc
  docs/
    requirements-baseline-v2.md
    architecture-notes.md
    performance-benchmark-plan.md
  tests/
    unit/
    integration/
```

### 7.2 命名与职责规范
- C++ 类命名：PascalCase，文件名与类名一致。
- QML 文件命名：PascalCase，页面放 pages，复用组件放 components。
- Model 与 Controller 职责分离，不在 QML 中执行复杂解析。
- 禁止一个类同时承担 I/O、业务聚合、UI 适配三种职责。

### 7.3 配置与构建规范
- 首期维持 qmake 可构建。
- 后续允许迁移 CMake，但需单独评审。
- build 输出目录不纳入源码目录版本控制。
- docs 与 tests 目录纳入项目标准结构。

### 7.4 代码质量规范
- 新增模块必须带最小可测接口。
- 关键路径（BLE 收发、串口收发、日志导出）需有集成测试方案。
- 大改动必须附性能对比数据（改前/改后）。

## 8. 验收标准（首期）

### 8.1 BLE 验收
- 完整闭环可用：扫描、连接、服务发现、Characteristic/Descriptor 读写、Notify/Indicate。
- 异常路径可见：失败有明确错误信息与日志。
- BLE UI 页面和主流程与 Android nRF Connect 对标一致（桌面端可做等价交互映射）。

### 8.2 串口验收
- 参数配置完整，手动发送、周期发送、接收显示、快捷发送可用。
- 在 921600 条件下可稳定操作并保持界面可交互。

### 8.3 导出验收
- BLE 与串口日志均支持 CSV、JSON 导出。
- 导出过程异步，导出时 UI 不冻结。

### 8.4 稳定性验收
- 30 分钟压力场景稳定运行，无崩溃。
- 大日志下仍可进行切页、筛选、停止/开始等关键操作。

## 9. 里程碑（开发顺序）

- M1：性能底座与架构落地
  - 线程模型、事件总线、环形日志缓存、批量 UI 刷新。
- M2：BLE 全闭环能力
  - 扫描/连接/GATT 浏览/Characteristic+Descriptor 全量读写/订阅。
- M3：串口核心能力与 921600 优化
  - 串口完整配置、周期发送、快捷发送、收发稳定性优化。
- M4：导出与稳定性收敛
  - CSV/JSON 导出、错误恢复、压测和缺陷修复。
- M5：二期预研项
  - 深浅色主题、BLE-串口桥接功能实现（当前仅保留架构位）。

## 10. 开发前置输出（下一步）

评审通过后立即输出并执行：
- 模块级任务拆解（按文件与职责）。
- 关键接口定义（BleService/SerialService/LogService）。
- 性能基准测试脚本与测量口径。
- 首批重构清单（保持现有工程可编译）。

已输出：
- BLE 页面线框与文件改造映射：docs/ble-ui-wireframe-taskmap-v1.md。

## 11. 实现同步（2026-04-29）

### 11.1 BLE 页面交互同步
- 会话页已改为“属性区统一操作”模式：
  - GATT 树仅选中节点。
  - 操作集中于 Properties 区（Read/Write/Notify/Indicate/Descriptor Write）。
  - Write 采用弹窗输入，保持与 Android nRF Connect 操作习惯一致。
  - Readback 显示在属性区下方，按 UUID 维护最近读值/通知值。

### 11.2 串口工具实现状态
- 已实现：
  - 基于 QSerialPort 的真实后端。
  - 端口刷新、打开/关闭、参数配置。
  - 发送模式（HEX/ASCII）、换行策略、周期发送。
  - 接收日志、收发字节计数、快捷发送列表。
- 当前待补（后续迭代）：
  - 快捷发送项持久化（配置落盘）。
  - 导出 CSV/JSON 与大流量压测数据回填。

## 12. 校核版设计更新（2026-05-07）

### 12.1 Quick Send 导入导出交互修订
- 目的：降低操作门槛，避免手工输入路径带来的误操作。
- 修订点：
  - 移除 Quick Send 区域中的“配置路径输入框”。
  - 保留两个按钮：`Export Quick`、`Import Quick`。
  - `Export Quick` 必须拉起系统“另存为”对话框，默认文件名 `quick-send.json`。
  - `Import Quick` 必须拉起系统“打开文件”对话框，过滤 `*.json`。
- 验收口径：
  - 用户在不输入任何路径的情况下可完成导出与导入。
  - 导出文件可在另一台机器导入并复现快捷发送项。
  - 导入失败时 UI 给出原因提示，原列表保持不变。

### 12.2 执行约束
- 本节修订作为后续开发基线。
- 先完成校核评审，再进入对应代码实现与联调。

### 12.3 串口需求分文档（查阅入口）
- 为提升查阅效率，串口需求已按功能块拆分：
  - 总索引：docs/serial-requirements/README.md
  - 布局：docs/serial-requirements/01-layout.md
  - Port 栏：docs/serial-requirements/02-port-bar.md
  - Receive：docs/serial-requirements/03-receive.md
  - Send（含 Quick Send）：docs/serial-requirements/04-send.md
  - Options 与状态：docs/serial-requirements/05-options-status.md
