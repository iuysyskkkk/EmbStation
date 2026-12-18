# Wave Scope V4 架构与 EmbPlot 统一协议设计规范

- 项目：`EmbStation`（Embedded Workstation）
- 版本：V4.0 Design Spec
- 状态：设计定稿（不向下兼容旧 `EmbFrame v1`）
- 适用范围：波形绘图内核、多采样流存储、逻辑/状态通道、可插拔协议解码器、本机外部标准投喂通道、MCU/PC SDK

---

## 1. 设计目标与核心解耦思路

现有 Wave Scope 已具备多源输入（UART / TCP / UDP / Motor Sim）、多组堆叠画布、Min-Max 抽稀与指令下发能力，但存在三个核心瓶颈：
1. **协议写死**：`TelemetryProtocolParser` 以 `enum + switch` 硬编码，无法接入用户私有协议。
2. **单流单频率**：`ScopeDataStore` 仅有一条全局时间戳数组，无法同时高效承载 20 kHz 模拟流、10 Hz 慢速传感流与微秒级跳变沿逻辑流。
3. **缺少标准“只画图”接口**：当用户已有自己的硬件驱动或脚本（如 CAN 盒、Python 解析器、私有加密协议）时，无法把解码后的数据直接喂给 Wave Scope 显示。

**V4 核心原则**：将 Wave Scope 彻底拆分为 **标准绘图内核（Plot Engine）** 与 **可插拔数据接入管线（Source / Codec / External Feeder）**。工具本身只定义并暴露**标准数据注入接口（`IScopeDataSink`）**，中间的采集与协议解析完全允许用户替换。

```mermaid
flowchart LR
    subgraph PathA["路径 A：内置传输源 + 可插拔协议解码器 (IO/Decode Worker 线程)"]
        Src["ITelemetrySource\nUART / RTT-TCP / UDP / BLE / Custom"]
        Codec["IProtocolCodec\n内置: EmbPlot / CSV / JustFloat\n插件: 声明式 JSON / 纯 C-ABI DLL"]
        Src -->|"raw bytes"| Codec
    end

    subgraph PathB["路径 B：外部程序自带采集与解析，直喂标准绘图接口"]
        Ext["用户程序 / 脚本 / 侧边栏其他插件\nPython / C++ / Rust / CAN / GDB"]
        IPC["Local Ingestion Server\nNamed Pipe + Local UDP (+ SharedMem)"]
        Ext -->|"EmbPlot 帧 (HAS_CRC=0)"| IPC
    end

    subgraph Core["Wave Scope 标准绘图内核"]
        Sink["IScopeDataSink\nconfigureSchema / pushBatch / pushMarker / onCommand"]
        Queue["Lock-Free SPSC 批量队列"]
        Store["ScopeDataStore V4\n按 streamId 独立时间轴与环缓\n支持 analog / logic / state"]
        Plot["WavePlotItem (60 FPS 节流)\n模拟 Min-Max 抽稀 + 逻辑紧凑多轨 + 事件 Marker"]
        Sink --> Queue --> Store --> Plot
    end

    Codec -->|"TelemetryBatch"| Sink
    IPC -->|"TelemetryBatch"| Sink
```

---

## 2. EmbPlot 统一标准协议规范（替代旧 EmbFrame）

`EmbPlot` 同时承担两个角色：
1. **MCU 固件直连上位机的标准二进制遥测协议**（UART / USB-CDC / J-Link RTT / UDP）。
2. **外部脚本/本机进程往 Wave Scope 喂数的标准传输协议**（支持 `HAS_CRC=0` 免校验高速模式）。

> 协议不向下兼容旧 `EmbFrame v1`；文本辅助协议 `CSV / Key:Val` 与 `JustFloat` 作为独立内置 Codec 保留。

### 2.1 通用帧封装（8 字节自然对齐帧头，小端序）

```c
#pragma pack(push, 1)
typedef struct {
    uint16_t magic;   // 固定 0x55AA（线上字节序为 0xAA, 0x55）
    uint8_t  type;    // 帧类型 MsgType（0x00 ~ 0x06）
    uint8_t  flags;   // 标志位（见 2.2）
    uint16_t seq;     // 单调递增帧序号（上位机自动统计丢帧数与丢包区间）
    uint16_t len;     // Payload 字节长度（0 ~ 65535）
} ep_header_t;        // 严格 8 字节，Payload 起始于 8 字节对齐地址
#pragma pack(pop)
```

完整帧布局：
```text
+------------+------+-------+-----+-----+-------------------+---------------+
| MAGIC (2B) | TYPE | FLAGS | SEQ | LEN | PAYLOAD (LEN B)   | CRC16 (0/2B)  |
|  0xAA 0x55 | (1B) | (1B)  |(2B) |(2B) | 4/8 字节自然对齐   | Modbus LE     |
+------------+------+-------+-----+-----+-------------------+---------------+
```

- **CRC16 规则**：当 `flags.HAS_CRC == 1` 时，尾部附加 2 字节 `CRC16-Modbus`（小端序），校验范围覆盖 `header[0..7] + payload[0..len-1]`。当 `flags.HAS_CRC == 0` 时省略尾部 2 字节（适合本机 Named Pipe / 共享内存 / 可靠 TCP RTT）。
- **流重同步**：解码器在字节流中扫描 `0xAA 0x55`，若 `type` 非法、`len` 超过上限（默认 64 KB）或 CRC 校验失败，记录 `crcErrors++` 并前进 1 字节重同步。

### 2.2 `flags` 位定义

| Bit | 名称 | 说明 |
| :--- | :--- | :--- |
| `bit0` | `HAS_CRC` | `1` = 含尾部 2 字节 CRC16-Modbus；`0` = 无 CRC |
| `bit1` | `HAS_TS` | `1` = Payload 携带硬件时间戳；`0` = 无时间戳（按 Schema `fs` 推导或使用上位机到达时间） |
| `bit2` | `TS_64B` | `0` = 时间戳为 `uint32_t` 微秒（上位机自动展开 71.5 min 回绕）；`1` = `uint64_t` 微秒 |
| `bit3` | `PER_SAMPLE_TS` | `0` = 等间隔周期流（`periodic`，整批仅带 `t0_us` + `dt_us`）；`1` = 变间隔事件流（`event`，每条样本自带 `ts_us`，专为逻辑跳变沿/异步事件设计） |
| `bit4..7` | `RESERVED` | 置 `0` |

### 2.3 基础数据类型枚举（`dtype`）

| 值 | 名称 | 大小 | 说明 |
| :--- | :--- | :--- | :--- |
| `0x00` | `I8` | 1 B | `int8_t` |
| `0x01` | `U8` | 1 B | `uint8_t`（常用于 8 路逻辑位域打包） |
| `0x02` | `I16` | 2 B | `int16_t` LE |
| `0x03` | `U16` | 2 B | `uint16_t` LE（16 路逻辑位域） |
| `0x04` | `I32` | 4 B | `int32_t` LE |
| `0x05` | `U32` | 4 B | `uint32_t` LE（32 路逻辑位域） |
| `0x06` | `F32` | 4 B | IEEE-754 `float` LE |
| `0x07` | `F64` | 8 B | IEEE-754 `double` LE |

### 2.4 `MsgType` 帧类型详解

#### (1) `0x00` — `SYNC`（握手、重发 Schema 与时间基准同步）
- Payload：`[action: u8][streamId: u8][reserved: u16]`
  - `action = 0x01`：请求 MCU 重发所有（或指定 `streamId`，`0xFF` 表示全部）`SCHEMA` 帧，支持上位机中途热插拔接入。
  - `action = 0x02`：重置时间零点（`t = 0`）。
  - `action = 0x03`：心跳 `PING`（对端可回 `ACK`）。

#### (2) `0x01` — `DATA_UNIFORM`（均匀类型高频/批量数据帧）
适用于所有通道为同一基础类型的高频模拟流或固定周期逻辑字流。

- **4 字节固定子头**：`[streamId: u8][dtype: u8][chCount: u8][sampleCount: u8]`
  - `chCount`: `1..64`；`sampleCount`: `1..255`。
- **模式 A：`PER_SAMPLE_TS == 0`（等间隔周期批打包）**
  ```text
  [SubHeader: 4B]
  [t0_us: 0B / 4B / 8B]              (HAS_TS=1 时存在)
  [dt_us: 0B / 4B]                   (HAS_TS=1 且 sampleCount > 1 时存在，uint32_t)
  [values: sampleCount * chCount * sizeof(dtype)]   (行优先：sample0[ch0..chN-1], sample1[...])
  ```
  > 带宽测算：20 kHz 采 4 路 `float`，每 10 点打包 1 帧（每 0.5 ms 发 1 帧）= 8B 头 + 4B 子头 + 4B `t0` + 4B `dt` + 160B 数据 + 2B CRC = 182B，协议开销仅 **12%**，较单点发帧降低带宽占用 **40%+**。
- **模式 B：`PER_SAMPLE_TS == 1`（变间隔事件流）**
  ```text
  [SubHeader: 4B]
  重复 sampleCount 次:
      [ts_us: 4B / 8B]               (每条样本独立微秒时间戳)
      [values: chCount * sizeof(dtype)]
  ```

#### (3) `0x02` — `DATA_MIXED`（混合类型结构体零拷贝直发帧）
适用于 MCU 直接 `memcpy` 打包发送混合类型结构体（例如 `float Id, float Iq, int16_t rpm, uint8_t dio_bits, uint8_t fsm_state`），上位机根据该 `streamId` 对应的 `SCHEMA` 字节偏移与位域定义直接解包。

- **4 字节固定子头**：`[streamId: u8][sampleCount: u8][recordSize: u16]`
  - `recordSize` 为单条结构体字节大小，用于防御性校验 `len` 一致性。
- **模式 A（`PER_SAMPLE_TS == 0`）**：`[SubHeader: 4B] + [t0_us?] + [dt_us?] + [record[0..sampleCount-1]]`
- **模式 B（`PER_SAMPLE_TS == 1`）**：`[SubHeader: 4B] + 重复 sampleCount 次([ts_us] + [record])`

#### (4) `0x03` — `SCHEMA`（多采样流 + 逻辑/状态通道自描述帧）
仅在连接建立或收到 `SYNC(0x01)` 时低频发送。热路径用纯二进制，元数据用精简 UTF-8 JSON，MCU 端一条 `static const char` 放 Flash 即可零成本维护。

- Payload：`[streamId: u8][reserved: u8][jsonLen: u16][utf8_json_bytes]`
- JSON 规范示例：
  - **示例 1：Stream 0 — 20 kHz 电机电流与转速混合流（`periodic`）**
    ```json
    {
      "name": "FOC_Fast",
      "mode": "periodic",
      "fs": 20000,
      "ch": [
        {"n": "Id",    "kind": "analog", "t": "f32", "byte": 0, "u": "A",   "g": "Current", "c": "#0071E3"},
        {"n": "Iq",    "kind": "analog", "t": "f32", "byte": 4, "u": "A",   "g": "Current", "c": "#30D158"},
        {"n": "Speed", "kind": "analog", "t": "i16", "byte": 8, "u": "rpm", "g": "Speed",   "k": 0.1, "b": 0.0}
      ]
    }
    ```
  - **示例 2：Stream 1 — 变间隔逻辑与状态位域流（`event`，1 字节拆 8 路逻辑 + 1 字节状态枚举）**
    ```json
    {
      "name": "DIO_Logic",
      "mode": "event",
      "ch": [
        {"n": "Hall_A",  "kind": "logic", "t": "u8", "byte": 0, "bit": 0, "g": "Logic"},
        {"n": "Hall_B",  "kind": "logic", "t": "u8", "byte": 0, "bit": 1, "g": "Logic"},
        {"n": "PWM_EN",  "kind": "logic", "t": "u8", "byte": 0, "bit": 2, "g": "Logic"},
        {"n": "OCP_Pin", "kind": "logic", "t": "u8", "byte": 0, "bit": 3, "g": "Logic", "c": "#FF453A"},
        {"n": "FSM",     "kind": "state", "t": "u8", "byte": 1, "g": "Logic",
         "map": {"0": "IDLE", "1": "ALIGN", "2": "RUN", "3": "FAULT"}}
      ]
    }
    ```
- 字段说明：
  - `mode`：`"periodic"`（默认）或 `"event"`。
  - `fs`：可选固定采样率（Hz）。当数据帧 `HAS_TS=0` 且声明了 `fs` 时，上位机按 `t = sampleIndex / fs` 生成精确时间轴，零时间戳字节开销。
  - `ch[]`：
    - `n`（必填）：通道名。
    - `kind`：`"analog"`（默认）、`"logic"`（1-bit 逻辑阶梯轨）、`"state"`（离散状态阶梯轨）。
    - `t`：`"i8"|"u8"|"i16"|"u16"|"i32"|"u32"|"f32"|"f64"`。
    - `byte`：在 `DATA_MIXED` 记录中的字节偏移（`DATA_UNIFORM` 中可省略，按顺序紧密排列）。
    - `bit` / `bits`：仅 `logic` / 位域提取使用；`bit: 3` 表示取 `(raw >> 3) & 1`，可选 `bits: 2` 表示取 2 位位域。
    - `k` / `b`：线性换算 `y = raw * k + b`（默认 `k=1, b=0`）。
    - `u`：工程单位；`g`：默认画布分组名；`c`：十六进制颜色；`map`：`state` 通道的枚举文本映射。

#### (5) `0x04` — `MARKER`（时间轴事件标记帧）
- Payload：`[ts_us: 0B/4B/8B (受 HAS_TS/TS_64B 控制)][level: u8][textLen: u16][utf8_text]`
  - `level`：`0 = Info`（蓝）、`1 = Warn`（橙）、`2 = Fault`（红）。
- 效果：在所有波形与逻辑画布的 `ts_us` 时刻绘制贯通垂直虚线与顶部悬浮标签。

#### (6) `0x05` — `CMD` 与 `0x06` — `ACK`（双向调参/控制）
- `CMD` Payload：`[cmdId: u16][dtype: u8][valLen: u8][value_bytes]`
- `ACK` Payload：`[cmdId: u16][status: u8 (0=OK, 非0错误码)][msgLen: u8][optional_utf8_msg]`

### 2.5 32-bit 微秒时间戳回绕展开算法
为节省 MCU 端字节数（4 字节替代 8 字节），上位机按 `streamId` 维护状态 `(lastRawUs: uint32_t, wrapCount: uint64_t, baseUs: uint64_t)`：
```cpp
uint64_t unwrapTimestampUs(StreamTimeState &st, uint32_t rawUs) {
    if (!st.initialized) {
        st.initialized = true;
        st.lastRawUs = rawUs;
        st.baseUs = rawUs;
        return 0;
    }
    // 无符号差值超过 2^31 视作回绕（正常递增最大允许单次间隔 < 2147 秒）
    if (rawUs < st.lastRawUs && (st.lastRawUs - rawUs) > 0x80000000u) {
        st.wrapCount += (1ULL << 32);
    }
    st.lastRawUs = rawUs;
    return (st.wrapCount + rawUs) - st.baseUs;
}
```
转换到全局秒轴：`timestampSec = static_cast<double>(unwrappedUs) * 1e-6`。当同一设备多个 `streamId` 共享同一个 MCU 硬件定时器时，共享同一个 `baseUs` 即可实现**跨流微秒级严格同步对齐**。

---

## 3. 标准绘图接口（`IScopeDataSink`）与可插拔协议架构

### 3.1 C++ 内部标准绘图接口（`IScopeDataSink`）

```cpp
enum class ChannelKind : uint8_t { Analog = 0, Logic = 1, State = 2 };

struct ScopeChannelSpec {
    QString name;
    QString unit;
    QString groupName;
    QColor  color;
    ChannelKind kind = ChannelKind::Analog;
    double scale = 1.0;
    double offset = 0.0;
    QHash<int, QString> stateMap;
};

struct ScopeStreamSchema {
    uint8_t streamId = 0;
    QString streamName;
    bool isEventMode = false; // false=periodic, true=event
    double sampleRateHz = 0.0;
    QVector<ScopeChannelSpec> channels;
};

struct ScopeSampleBatch {
    uint8_t streamId = 0;
    uint32_t frameCount = 0;
    uint16_t channelCount = 0;
    QVector<double> timestampsSec; // size == frameCount
    QVector<double> values;        // size == frameCount * channelCount (行优先)
};

struct ScopeEventMarker {
    double timestampSec = 0.0;
    uint8_t level = 0; // 0=Info, 1=Warn, 2=Fault
    QString label;
};

class IScopeDataSink {
public:
    virtual ~IScopeDataSink() = default;
    virtual void configureStream(const ScopeStreamSchema &schema) = 0;
    virtual void pushBatch(ScopeSampleBatch &&batch) = 0;
    virtual void pushMarker(const ScopeEventMarker &marker) = 0;
    virtual void reportDrop(uint8_t streamId, uint32_t droppedFrames) = 0;
    virtual void reportCrcError(uint32_t count) = 0;
};
```

### 3.2 三档用户协议插拔能力

| 档位 | 形态 | 依赖 | 吞吐能力 | 典型场景 |
| :--- | :--- | :--- | :--- | :--- |
| **L1 声明式协议** | `.json` 帧模板文件（放入 `plugins/codecs/`） | 零代码、零编译 | ~50 kHz | 常见私有串口帧（自定义帧头/长度/字段偏移/CRC） |
| **L2 纯 C-ABI 解码器** | 独立编译的 `.dll`（`LoadLibraryW` 加载） | 仅单头文件 `embstation_codec_api.h`，**零 Qt 依赖**，完全兼容静态单文件 EXE | **100 kHz+** | 加密/压缩/变长复杂私有二进制协议 |
| **L3 本地高速喂数口** | 本机 Named Pipe (`\\.\pipe\EmbStation.Scope`) + Local UDP (`127.0.0.1:19520`) | 任意语言发送 `EmbPlot` 帧（`HAS_CRC=0`） | 20–100 kHz（未来可扩 SharedMem 至 1 MHz） | 用户用 Python/C++/CAN 盒/J-Link 脚本自主采数解析，只用 EmbStation 画图 |

### 3.3 纯 C-ABI 协议解码器头文件设计（`sdk/embstation_codec_api.h`）

```c
#pragma once
#include <stdint.h>
#include <stddef.h>

#define EMB_CODEC_API_VERSION 1

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *id;            // 唯一 ID，如 "acme.can_motor_v2"
    const char *display_name;  // UI 下拉框名称
    const char *summary;       // 简短协议说明
    uint32_t api_version;      // 必须填 EMB_CODEC_API_VERSION
} emb_codec_info_t;

typedef struct {
    void (*configure_schema_json)(void *host_ctx, uint8_t stream_id, const char *json_utf8);
    void (*push_batch)(void *host_ctx, uint8_t stream_id,
                       const double *timestamps_sec,
                       const double *values_row_major,
                       uint32_t frame_count,
                       uint16_t channel_count);
    void (*push_marker)(void *host_ctx, double timestamp_sec, uint8_t level, const char *label_utf8);
    void (*report_error)(void *host_ctx, uint32_t crc_errors, uint32_t dropped_frames);
} emb_scope_sink_vtable_t;

typedef void* emb_codec_handle_t;

// 插件 DLL 仅需导出这 1 个入口函数即可返回函数表
typedef struct {
    emb_codec_info_t info;
    emb_codec_handle_t (*create)(const emb_scope_sink_vtable_t *sink, void *host_ctx);
    void (*reset)(emb_codec_handle_t handle);
    void (*feed)(emb_codec_handle_t handle, const uint8_t *bytes, size_t len, double host_now_sec);
    // 可选：将 UI 滑块/命令编码成下发字节（返回写入长度，<0 表示不支持）
    int32_t (*encode_command)(emb_codec_handle_t handle, uint16_t cmd_id,
                              double value, uint8_t *out_buf, size_t out_cap);
    void (*destroy)(emb_codec_handle_t handle);
} emb_codec_plugin_t;

// 导出符号：__declspec(dllexport) const emb_codec_plugin_t* embstation_get_codec_plugin(void);
typedef const emb_codec_plugin_t* (*emb_get_codec_plugin_fn)(void);

#ifdef __cplusplus
}
#endif
```

---

## 4. 多采样流存储模型与高性能渲染架构

### 4.1 `ScopeDataStore` V4：按 `streamId` 分流存储

将现有单一全局 `m_timestamps` 升级为 **多流容器 `QHash<uint8_t, ScopeStreamBuffer>`**：

```text
ScopeDataStore V4
├── m_streams[streamId] : ScopeStreamBuffer
│     ├── capacity (默认 100,000 点，可按流配置)
│     ├── head, count
│     ├── timestamps : QVector<double>       // 该流独立时间轴（秒）
│     └── channels[] : QVector<ScopeChannel> // 每个通道含 kind(Analog/Logic/State) + ring buffer
├── m_groups[] : ScopeGroup
│     ├── id, name, groupKind (AnalogPlot | LogicTracks)
│     ├── autoY, yMin, yMax, collapsed
│     └── (通道通过 (streamId, localChIdx) 绑定到任意 Group)
└── m_markers[] : RingBuffer<ScopeEventMarker> (全局时间轴事件标记)
```

**优势**：
- **零内存浪费**：20 kHz 电流流存满 10 万点时，10 Hz 温度流或仅跳变 50 次的逻辑流只存实际样本点，不会被迫冗余复制 10 万份。
- **跨流无损对齐**：每个通道自带指向所属 `streamId` 的索引；渲染同一画布时，各通道各自用所属流的时间轴二分定位 `[xMin, xMax]` 区间，共享同一个像素 X 坐标系与同步十字准星。

### 4.2 线程与渲染性能保障
1. **IO + 解码迁出 UI 线程**：新增 `ScopeAcquisitionWorker`（独立 `QThread`），串口/TCP/UDP/Local Pipe 字节读取与 `IProtocolCodec::feed()` 全部在工作线程完成。
2. **批量提交 + 60 FPS 节流**：
   - Worker 每积累满 256 帧或间隔 8 ms，将 `ScopeSampleBatch` 推入无锁 SPSC 队列（或轻量 `QMutex` 双缓冲 swap）。
   - UI 线程用单个 16 ms（60 FPS）`QTimer` 批量排空队列写入 `ScopeDataStore`，并仅对脏画布调用一次 `WavePlotItem::update()`。
   - 结果：即使后台以 50 kHz 持续采样，UI 线程恒定 60 FPS，CPU 占用可控且无卡顿。
3. **三种渲染模式统一进 `WavePlotItem`**：
   - **Analog 曲线**：沿用并优化像素列 Min-Max 抽稀（每像素列至多输出 2 个极值点，保证 10 万点绘制耗时 < 1 ms 且绝不丢失毛刺）。
   - **Logic 数字轨**：当分组为 `LogicTracks`（或通道 `kind == Logic`）时，画布自动按等高轨道垂直均分（每轨 22–28 px），采用 **阶梯折线（Step-After Hold）+ 高电平半透明填充**，高密度密集翻转时自动绘制实心抖动块（与 Saleae Logic 一致）。
   - **State 状态轨**：在阶梯跳变区间内绘制圆角胶囊色块并居中显示状态名（如 `IDLE` / `RUN` / `FAULT`），宽度不足时自动省略文字，十字准星悬停时完整显示当前状态名与持续时间。
   - **Marker 贯通线**：所有分组画布同步绘制垂直虚线与顶部气泡标签。

---

## 5. Wave Scope UI 界面演进方案

在保持现有 Apple.com / macOS 视觉语言（[ScopeToolPage.qml](file:///d:/Github/EmbStation/EmbStation/qml/tools/scope/ScopeToolPage.qml)）基础上做克制升级：
1. **顶部 `ScopeSourceBar`**：
   - 数据源下拉新增：`Local Pipe / UDP Feeder`（一键开启本机监听，弹窗直接展示 `\\.\pipe\EmbStation.Scope`、`127.0.0.1:19520` 与 Python/C 复制代码片段）。
   - 协议下拉由 `CodecRegistry` 动态驱动：`EmbPlot (Standard)`、`CSV / Key:Val`、`JustFloat` + 所有已加载的外部 JSON/DLL 解码器，底部附 `+ Load Codec...` 按钮直接导入自定义协议。
   - 状态徽标新增 **丢帧计数（`Drop: 0`）** 与 **活跃流数量（`2 Streams`）**。
2. **中部画布区**：
   - 支持两种画布卡片：`Analog Plot Card`（连续曲线）与 `Logic Analyzer Card`（紧凑多轨逻辑/状态视图），二者共享 X 轴缩放平移、同步十字准星和 `Marker` 竖线。
   - 收到 `SCHEMA` 帧时自动创建对应分组并应用通道颜色/单位/缩放，仍保留拖拽任意通道跨组叠图。
3. **右侧通道栏**：
   - 按 `Stream` 折叠展示各流采样率（例如 `FOC_Fast · 20.0 kHz`、`DIO_Logic · Event`）及通道类型角标（`A` / `L` / `S`）。

---

## 6. 配套 SDK 规划

在仓库根目录新增 `sdk/`（不参与主程序编译，供嵌入式工程师与插件作者直接引用）：
- `sdk/embplot_c/embplot.h`：单头文件纯 C99 固件库（零 `malloc`、零浮点可选），提供 `ep_send_schema`、`ep_send_uniform`、`ep_send_mixed`、`ep_send_marker`、`ep_poll_cmd`。
- `sdk/embplot_py/embplot.py`：零第三方依赖单文件 Python 3 库，支持串口 / Local UDP / Windows Named Pipe 一行喂数：`scope.plot(ts, [id, iq])`、`scope.logic(ts, dio_byte)`、`scope.marker(ts, "OCP")`。
- `sdk/plugin_c/embstation_codec_api.h`：纯 C-ABI 协议解码器插件头文件与最小 CMake 示例工程。
