# EmbPlot Protocol & Wave Scope Pluggable Codecs

Wave Scope separates plotting (`IScopeDataSink` / `ScopeDataStore` / `WavePlotItem`) from data acquisition and protocol decoding (`ITransportSource` / `IProtocolCodec` / Local Feeder).

## 1. Data Ingestion Paths

1. **Built-in Sources + Pluggable Codecs**:
   - **UART / USB-CDC**
   - **J-Link RTT (Native DLL)** — shares `JLinkSessionHub` with Serial/RTT Console so logs (e.g. Ch0) and waveform telemetry (e.g. Ch1/Ch2) run concurrently over a single J-Link probe
   - **TCP Client** (OpenOCD / RTT Telnet), **UDP**, **USB HID**, **USB Raw (WinUSB)**
   - **Built-in Motor FOC Multi-Stream Simulator**
   - Decoded via `IProtocolCodec` (`EmbPlot`, `CSV / Key:Val`, `JustFloat`, Declarative JSON, or pure C-ABI DLL) → `IScopeDataSink`.
2. **Local Feeder (External Script / App)**: Any Python/C++/Rust process pushes `EmbPlot` frames directly into Windows Named Pipe (`\\.\pipe\EmbStation.Scope`) or Local UDP (`127.0.0.1:28765`) with `HAS_CRC=0`.
3. **Offline Capture & CSV Replay**: Load or save native `.embcap` multi-stream captures and standard `.csv` waveform files (auto-grouped by value range on import).

## 2. EmbPlot Binary Wire Format (Little-Endian)

### 2.1 8-Byte Header + Optional CRC16

```text
+------------+------+-------+-----+-----+-------------------+---------------+
| MAGIC (2B) | TYPE | FLAGS | SEQ | LEN | PAYLOAD (LEN B)   | CRC16 (0/2B)  |
|  0xAA 0x55 | (1B) | (1B)  |(2B) |(2B) |                   | Modbus LE     |
+------------+------+-------+-----+-----+-------------------+---------------+
```

- `magic`: `0x55AA` (wire bytes `0xAA, 0x55`).
- `seq`: Monotonic `uint16_t` sequence number for drop detection.
- `crc16`: Appended when `flags & 0x01` (`HAS_CRC`); CRC16-Modbus over `header[0..7] + payload[0..len-1]`.

### 2.2 `flags` Bitmask

| Bit | Name | Meaning |
| :--- | :--- | :--- |
| `bit0` | `HAS_CRC` | `1` = 2-byte CRC16-Modbus trailer; `0` = no CRC (for local pipe/TCP) |
| `bit1` | `HAS_TS` | `1` = hardware timestamp included in payload |
| `bit2` | `TS_64B` | `0` = `uint32_t` us (auto-unwrapped on wrap); `1` = `uint64_t` us |
| `bit3` | `PER_SAMPLE_TS` | `0` = periodic batch (`t0_us` + `dt_us`); `1` = event stream (per-sample `ts_us`) |

### 2.3 `dtype` Enum

`0=I8`, `1=U8`, `2=I16`, `3=U16`, `4=I32`, `5=U32`, `6=F32`, `7=F64` (all Little-Endian).

### 2.4 `MsgType` Opcodes

| Type | Name | Payload Layout |
| :--- | :--- | :--- |
| `0x00` | `SYNC` | `[action:u8][streamId:u8][reserved:u16]` (`action=1` request schema resend) |
| `0x01` | `DATA_UNIFORM` | `[streamId:u8][dtype:u8][chCount:u8][sampleCount:u8]` + optional `t0_us`/`dt_us` (or per-sample `ts_us`) + row-major samples |
| `0x02` | `DATA_MIXED` | `[streamId:u8][recordBytes:u8][sampleCount:u8][reserved:u8]` + optional timestamps + packed records (supports bitfields & state enums defined in `SCHEMA`) |
| `0x03` | `SCHEMA` | `[streamId:u8][reserved:u8]` + UTF-8 JSON schema defining stream `name`, `mode` (`periodic`/`event`), `fs`, and `ch[]` (`n`, `u`, `kind`: `analog`/`logic`/`state`, `t`, `byte`, `bit`, `g`, `map`) |
| `0x04` | `MARKER` | `[ts_us:4B/8B][level:u8 (0=Info,1=Warn,2=Fault)][labelLen:u8]` + UTF-8 label |
| `0x05` | `CMD` | Host-to-target parameter/control command payload |
| `0x06` | `ACK` | Target acknowledgement payload |

## 3. Pluggable Codecs & SDKs

- **MCU C99 single-header SDK**: [sdk/embplot_c/embplot.h](../sdk/embplot_c/embplot.h)
- **Python local feeder SDK**: [sdk/embplot_py/embplot.py](../sdk/embplot_py/embplot.py)
- **Declarative JSON codec (zero compile)**: Load via Wave Scope `Load Codec...` — see [sdk/examples/custom-codec-json/demo_frame_codec.json](../sdk/examples/custom-codec-json/demo_frame_codec.json)
- **Pure C-ABI DLL codec (zero Qt dependency, works in static EXE)**: Implement [sdk/plugin_c/embstation_codec_api.h](../sdk/plugin_c/embstation_codec_api.h) — see [sdk/examples/sample-native-codec/sample_codec.c](../sdk/examples/sample-native-codec/sample_codec.c)

## 4. Built-in Wave Scope Analysis Tools

- **Radix-2 FFT Spectrum (`ScopeFft`)**: Right-click any analog channel inside the floating **`Groups`** drawer to open a lazy-loaded floating FFT panel (`ScopeFftPanel.qml`) computing Hann-windowed magnitude/dB spectrum and top peaks over the visible window or full buffer.
- **Lightweight Reference Cursor `A`**: `Shift+Click` places (or clicks near existing `A` to clear) an orange reference cursor **A**, measuring `Δt` and `1/|Δt|` dynamically against the hover crosshair; `Shift+Right-Click` clears `A`, plain `Right-Click` resets `Auto Y`, and `Double-Click` fits (`Auto Y` + `Follow Live`).
