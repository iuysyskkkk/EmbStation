#include "TelemetryProtocol.h"

#include "core/ProtocolUtils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVarLengthArray>
#include <cmath>
#include <cstring>

namespace {
constexpr int kMaxBufferSize = 512 * 1024;

inline uint16_t readU16LE(const char *p)
{
    return static_cast<uint16_t>(static_cast<uint8_t>(p[0]))
         | (static_cast<uint16_t>(static_cast<uint8_t>(p[1])) << 8);
}

inline int16_t readI16LE(const char *p)
{
    return static_cast<int16_t>(readU16LE(p));
}

inline uint32_t readU32LE(const char *p)
{
    return static_cast<uint32_t>(static_cast<uint8_t>(p[0]))
         | (static_cast<uint32_t>(static_cast<uint8_t>(p[1])) << 8)
         | (static_cast<uint32_t>(static_cast<uint8_t>(p[2])) << 16)
         | (static_cast<uint32_t>(static_cast<uint8_t>(p[3])) << 24);
}

inline int32_t readI32LE(const char *p)
{
    return static_cast<int32_t>(readU32LE(p));
}

inline uint64_t readU64LE(const char *p)
{
    return static_cast<uint64_t>(readU32LE(p))
         | (static_cast<uint64_t>(readU32LE(p + 4)) << 32);
}

inline float readF32LE(const char *p)
{
    const uint32_t u = readU32LE(p);
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(float));
    return f;
}

inline double readF64LE(const char *p)
{
    const uint64_t u = readU64LE(p);
    double d = 0.0;
    std::memcpy(&d, &u, sizeof(double));
    return d;
}

inline void appendU16LE(QByteArray &out, uint16_t v)
{
    out.append(static_cast<char>(v & 0xFFu));
    out.append(static_cast<char>((v >> 8) & 0xFFu));
}

inline void appendU32LE(QByteArray &out, uint32_t v)
{
    out.append(static_cast<char>(v & 0xFFu));
    out.append(static_cast<char>((v >> 8) & 0xFFu));
    out.append(static_cast<char>((v >> 16) & 0xFFu));
    out.append(static_cast<char>((v >> 24) & 0xFFu));
}

inline void appendU64LE(QByteArray &out, uint64_t v)
{
    appendU32LE(out, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
    appendU32LE(out, static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFULL));
}

inline void appendF32LE(QByteArray &out, float f)
{
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(float));
    appendU32LE(out, u);
}
} // namespace

namespace EmbPlotProto {

int dtypeSize(EmbPlotDType dt)
{
    switch (dt) {
    case EmbPlotDType::I8:
    case EmbPlotDType::U8:  return 1;
    case EmbPlotDType::I16:
    case EmbPlotDType::U16: return 2;
    case EmbPlotDType::I32:
    case EmbPlotDType::U32:
    case EmbPlotDType::F32: return 4;
    case EmbPlotDType::F64: return 8;
    default: return 0;
    }
}

EmbPlotDType parseDTypeString(const QString &s, bool *ok)
{
    const QString k = s.trimmed().toLower();
    if (ok) *ok = true;
    if (k == QStringLiteral("i8")  || k == QStringLiteral("int8"))    return EmbPlotDType::I8;
    if (k == QStringLiteral("u8")  || k == QStringLiteral("uint8"))   return EmbPlotDType::U8;
    if (k == QStringLiteral("i16") || k == QStringLiteral("int16"))   return EmbPlotDType::I16;
    if (k == QStringLiteral("u16") || k == QStringLiteral("uint16"))  return EmbPlotDType::U16;
    if (k == QStringLiteral("i32") || k == QStringLiteral("int32"))   return EmbPlotDType::I32;
    if (k == QStringLiteral("u32") || k == QStringLiteral("uint32"))  return EmbPlotDType::U32;
    if (k == QStringLiteral("f32") || k == QStringLiteral("float") || k == QStringLiteral("float32")) return EmbPlotDType::F32;
    if (k == QStringLiteral("f64") || k == QStringLiteral("double") || k == QStringLiteral("float64")) return EmbPlotDType::F64;
    if (ok) *ok = false;
    return EmbPlotDType::F32;
}

ScopeChannelKind parseChannelKindString(const QString &s)
{
    const QString k = s.trimmed().toLower();
    if (k == QStringLiteral("logic") || k == QStringLiteral("digital") || k == QStringLiteral("bool"))
        return ScopeChannelKind::Logic;
    if (k == QStringLiteral("state") || k == QStringLiteral("enum"))
        return ScopeChannelKind::State;
    return ScopeChannelKind::Analog;
}

} // namespace EmbPlotProto

// ═════════════════════════════════════════════════════════════════════════════
// 1. EmbPlotCodec
// ═════════════════════════════════════════════════════════════════════════════
EmbPlotCodec::EmbPlotCodec() = default;

QString EmbPlotCodec::specSummary() const
{
    return QStringLiteral(
        "EmbPlot: [AA 55][Type][Flags][Seq:u16][Len:u16][Payload][CRC16?] — Multi-Stream Analog/Logic/State + Marker");
}

void EmbPlotCodec::reset()
{
    m_buffer.clear();
    m_schemas.clear();
    m_streamTimes.clear();
    m_hasGlobalBaseUs = false;
    m_globalBaseUs = 0;
    m_hasGlobalLastRawUs = false;
    m_globalLastRawUs = 0;
    m_hasGlobalLastRaw32 = false;
    m_globalLastRaw32 = 0;
    m_globalWrapOffset = 0;
    m_epochOffsetUs = 0;
    m_maxEmittedUs = 0;
    m_rebootCandidateCount = 0;
    m_rebootCandidateRawUs = 0;
    m_pendingRebootMarker = false;
    m_pendingRebootMarkerSec = 0.0;
    m_hasLastSeq = false;
    m_lastSeq = 0;
    m_decodedFrames = 0;
    m_crcErrors = 0;
    m_droppedFrames = 0;
}

double EmbPlotCodec::resolveTimestampSec(uint8_t streamId, bool hasTs, bool ts64, uint64_t rawUs, double hostNowSec)
{
    auto &st = m_streamTimes[streamId];
    if (!hasTs) {
        const auto it = m_schemas.constFind(streamId);
        if (it != m_schemas.constEnd() && it->sampleRateHz > 0.0) {
            const double t = static_cast<double>(st.syntheticSampleIndex) / it->sampleRateHz;
            ++st.syntheticSampleIndex;
            return t;
        }
        return hostNowSec;
    }

    const bool isMarkerStream = (streamId == 0xFFu);

    uint64_t fullUs = rawUs;
    if (!ts64) {
        const uint32_t raw32 = static_cast<uint32_t>(rawUs & 0xFFFFFFFFULL);
        if (!m_hasGlobalLastRaw32) {
            if (!isMarkerStream) {
                m_hasGlobalLastRaw32 = true;
                m_globalLastRaw32 = raw32;
                m_globalWrapOffset = 0;
            }
            fullUs = static_cast<uint64_t>(raw32);
        } else {
            uint64_t wrapOff = m_globalWrapOffset;
            // Genuine 32-bit microsecond rollover only occurs near 2^32 (~4294.96 s) -> 0
            if (!isMarkerStream && m_globalLastRaw32 > 0xE0000000u && raw32 < 0x20000000u) {
                m_globalWrapOffset += (1ULL << 32);
                wrapOff = m_globalWrapOffset;
                m_globalLastRaw32 = raw32;
            } else if (m_globalWrapOffset >= (1ULL << 32)
                       && m_globalLastRaw32 < 0x20000000u && raw32 > 0xE0000000u) {
                // Slightly lagging cross-stream sample from just before the 32-bit rollover boundary
                wrapOff = m_globalWrapOffset - (1ULL << 32);
            } else if (!isMarkerStream && raw32 > m_globalLastRaw32) {
                m_globalLastRaw32 = raw32;
            }
            fullUs = wrapOff + static_cast<uint64_t>(raw32);
        }
        st.initialized = true;
        st.lastRaw32 = raw32;
        st.wrapOffset = m_globalWrapOffset;
    }

    // Ignore marker frames (0xFF) for reboot detection so a ts=0 or delayed marker never
    // corrupts the shared MCU timebase; clamp out-of-range marker timestamps to current tip.
    if (isMarkerStream) {
        if (!m_hasGlobalBaseUs)
            return static_cast<double>(m_maxEmittedUs) * 1e-6;
        if (fullUs < m_globalBaseUs || (m_hasGlobalLastRawUs && fullUs + 500000ULL < m_globalLastRawUs))
            return static_cast<double>(m_maxEmittedUs) * 1e-6;
        const uint64_t emittedUs = m_epochOffsetUs + (fullUs - m_globalBaseUs);
        if (emittedUs > m_maxEmittedUs)
            m_maxEmittedUs = emittedUs;
        return static_cast<double>(emittedUs) * 1e-6;
    }

    // Detect genuine MCU reboot / firmware reflash with 2-frame confirmation:
    // - Must drop backward by > 0.5 s AND reset back toward zero (< half of last raw clock or < 5 s).
    // - Compare raw 32-bit counter (candUs vs m_globalLastRaw32) when !ts64 so reboot detection
    //   continues working accurately even after >1.19h (32-bit wrapOffset >= 2^32).
    if (m_hasGlobalBaseUs && m_hasGlobalLastRawUs && fullUs + 500000ULL < m_globalLastRawUs) {
        const uint64_t candUs = ts64 ? rawUs : static_cast<uint64_t>(rawUs & 0xFFFFFFFFULL);
        const uint64_t refRaw = ts64 ? m_globalLastRawUs : static_cast<uint64_t>(m_globalLastRaw32);
        const bool looksLikeReset = (candUs < refRaw / 2ULL) || (candUs < 5000000ULL);
        if (looksLikeReset) {
            if (m_rebootCandidateCount == 0) {
                m_rebootCandidateCount = 1;
                m_rebootCandidateRawUs = candUs;
                // Hold tentatively at current tip until the 2nd post-reboot frame confirms
                return static_cast<double>(m_maxEmittedUs) * 1e-6;
            }
            if (candUs >= m_rebootCandidateRawUs && (candUs - m_rebootCandidateRawUs) <= 30000000ULL) {
                // Confirmed genuine MCU reboot! Seamlessly continue timeline from m_maxEmittedUs + 10 ms.
                m_epochOffsetUs = m_maxEmittedUs + 10000ULL;
                m_globalBaseUs = candUs;
                m_globalLastRawUs = candUs;
                m_globalWrapOffset = 0;
                if (!ts64) {
                    m_hasGlobalLastRaw32 = true;
                    m_globalLastRaw32 = static_cast<uint32_t>(candUs & 0xFFFFFFFFULL);
                }
                m_streamTimes.clear();
                auto &reinit = m_streamTimes[streamId];
                reinit.initialized = true;
                reinit.lastRaw32 = static_cast<uint32_t>(candUs & 0xFFFFFFFFULL);
                reinit.wrapOffset = 0;
                m_rebootCandidateCount = 0;
                m_rebootCandidateRawUs = 0;
                m_pendingRebootMarker = true;
                m_pendingRebootMarkerSec = static_cast<double>(m_epochOffsetUs) * 1e-6;
                fullUs = candUs;
            } else {
                // Inconsistent candidate — restart confirmation from this sample without mutating epoch
                m_rebootCandidateCount = 1;
                m_rebootCandidateRawUs = candUs;
                return static_cast<double>(m_maxEmittedUs) * 1e-6;
            }
        }
    } else {
        // Normal monotonic sample arrived — cancel any pending single-frame false reset candidate
        m_rebootCandidateCount = 0;
    }

    if (!m_hasGlobalBaseUs) {
        m_hasGlobalBaseUs = true;
        m_globalBaseUs = fullUs;
        m_hasGlobalLastRawUs = true;
        m_globalLastRawUs = fullUs;
    } else if (fullUs > m_globalLastRawUs) {
        m_globalLastRawUs = fullUs;
    }

    const uint64_t relUs = (fullUs >= m_globalBaseUs) ? (fullUs - m_globalBaseUs) : 0ULL;
    const uint64_t emittedUs = m_epochOffsetUs + relUs;
    if (emittedUs > m_maxEmittedUs)
        m_maxEmittedUs = emittedUs;
    return static_cast<double>(emittedUs) * 1e-6;
}

double EmbPlotCodec::readTypedValue(const char *ptr, EmbPlotDType dt)
{
    switch (dt) {
    case EmbPlotDType::I8:  return static_cast<double>(static_cast<int8_t>(ptr[0]));
    case EmbPlotDType::U8:  return static_cast<double>(static_cast<uint8_t>(ptr[0]));
    case EmbPlotDType::I16: return static_cast<double>(readI16LE(ptr));
    case EmbPlotDType::U16: return static_cast<double>(readU16LE(ptr));
    case EmbPlotDType::I32: return static_cast<double>(readI32LE(ptr));
    case EmbPlotDType::U32: return static_cast<double>(readU32LE(ptr));
    case EmbPlotDType::F32: return static_cast<double>(readF32LE(ptr));
    case EmbPlotDType::F64: return readF64LE(ptr);
    default: return 0.0;
    }
}

double EmbPlotCodec::extractChannelValue(const char *recordPtr, int recordSize, const ScopeChannelSpec &spec, bool *ok)
{
    const int sz = EmbPlotProto::dtypeSize(spec.dtype);
    if (sz <= 0 || spec.byteOffset < 0 || spec.byteOffset + sz > recordSize) {
        if (ok) *ok = false;
        return 0.0;
    }

    if (spec.bitOffset >= 0) {
        uint64_t rawBits = 0;
        switch (spec.dtype) {
        case EmbPlotDType::I8:
        case EmbPlotDType::U8:  rawBits = static_cast<uint8_t>(recordPtr[spec.byteOffset]); break;
        case EmbPlotDType::I16:
        case EmbPlotDType::U16: rawBits = readU16LE(recordPtr + spec.byteOffset); break;
        case EmbPlotDType::I32:
        case EmbPlotDType::U32: rawBits = readU32LE(recordPtr + spec.byteOffset); break;
        default: rawBits = static_cast<uint8_t>(recordPtr[spec.byteOffset]); break;
        }
        const int width = qBound(1, spec.bitWidth, 32);
        const uint64_t mask = (width >= 32) ? 0xFFFFFFFFULL : ((1ULL << width) - 1ULL);
        const uint64_t val = (rawBits >> spec.bitOffset) & mask;
        if (ok) *ok = true;
        return static_cast<double>(val);
    }

    const double v = readTypedValue(recordPtr + spec.byteOffset, spec.dtype);
    if (!std::isfinite(v)) {
        if (ok) *ok = false;
        return 0.0;
    }
    if (ok) *ok = true;
    return v;
}

void EmbPlotCodec::feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink)
{
    if (chunk.isEmpty())
        return;

    m_buffer.append(chunk);
    if (m_buffer.size() > kMaxBufferSize)
        m_buffer.remove(0, m_buffer.size() - kMaxBufferSize);

    int pos = 0;
    const int n = m_buffer.size();
    ScopeSampleBatch pendingBatch;
    auto flushPendingBatch = [&]() {
        if (pendingBatch.frameCount > 0) {
            sink.pushBatch(std::move(pendingBatch));
            pendingBatch = ScopeSampleBatch{};
        }
    };

    while (pos + EmbPlotProto::kHeaderSize <= n) {
        if (static_cast<uint8_t>(m_buffer[pos]) != EmbPlotProto::kMagicByte0
            || static_cast<uint8_t>(m_buffer[pos + 1]) != EmbPlotProto::kMagicByte1) {
            ++pos;
            continue;
        }

        const uint8_t msgType = static_cast<uint8_t>(m_buffer[pos + 2]);
        const uint8_t flags   = static_cast<uint8_t>(m_buffer[pos + 3]);
        const uint16_t seq    = readU16LE(m_buffer.constData() + pos + 4);
        const uint16_t payLen = readU16LE(m_buffer.constData() + pos + 6);

        if (msgType > EmbPlotProto::MsgAck) {
            // Invalid message type; resync 1 byte
            ++pos;
            continue;
        }

        const bool hasCrc = (flags & EmbPlotProto::FlagHasCrc) != 0;
        const int crcBytes = hasCrc ? 2 : 0;
        const int totalFrameLen = EmbPlotProto::kHeaderSize + static_cast<int>(payLen) + crcBytes;

        if (pos + totalFrameLen > n)
            break; // Wait for more bytes

        if (hasCrc) {
            const uint16_t expectedCrc = ProtocolUtils::crc16Modbus(
                m_buffer.constData() + pos, EmbPlotProto::kHeaderSize + static_cast<int>(payLen));
            const uint16_t actualCrc = readU16LE(m_buffer.constData() + pos + EmbPlotProto::kHeaderSize + payLen);
            if (expectedCrc != actualCrc) {
                ++m_crcErrors;
                sink.reportCrcError(1);
                ++pos; // Resync
                continue;
            }
        }

        // Track sequence drops across data/schema/marker frames
        if (m_hasLastSeq) {
            const uint16_t delta = static_cast<uint16_t>(seq - m_lastSeq);
            if (delta > 1 && delta < 32768u) {
                flushPendingBatch();
                const uint32_t dropped = static_cast<uint32_t>(delta - 1u);
                m_droppedFrames += dropped;
                const uint8_t sid = (payLen > 0) ? static_cast<uint8_t>(m_buffer[pos + EmbPlotProto::kHeaderSize]) : 0;
                sink.reportDrop(sid, dropped);
            }
        }
        m_hasLastSeq = true;
        m_lastSeq = seq;

        const char *payloadPtr = m_buffer.constData() + pos + EmbPlotProto::kHeaderSize;
        switch (msgType) {
        case EmbPlotProto::MsgSchema:
            flushPendingBatch();
            handleSchemaFrame(payloadPtr, static_cast<int>(payLen), sink);
            break;
        case EmbPlotProto::MsgDataUniform:
            handleUniformDataFrame(payloadPtr, static_cast<int>(payLen), flags, hostNowSec, sink, pendingBatch);
            break;
        case EmbPlotProto::MsgDataMixed:
            handleMixedDataFrame(payloadPtr, static_cast<int>(payLen), flags, hostNowSec, sink, pendingBatch);
            break;
        case EmbPlotProto::MsgMarker:
            flushPendingBatch();
            handleMarkerFrame(payloadPtr, static_cast<int>(payLen), flags, hostNowSec, sink);
            break;
        case EmbPlotProto::MsgSync:
            flushPendingBatch();
            if (payLen >= 1 && static_cast<uint8_t>(payloadPtr[0]) == EmbPlotProto::SyncResetTimeBase) {
                m_epochOffsetUs = m_maxEmittedUs + 10000ULL;
                m_hasGlobalBaseUs = false;
                m_globalBaseUs = 0;
                m_hasGlobalLastRawUs = false;
                m_globalLastRawUs = 0;
                m_hasGlobalLastRaw32 = false;
                m_globalLastRaw32 = 0;
                m_globalWrapOffset = 0;
                m_rebootCandidateCount = 0;
                m_rebootCandidateRawUs = 0;
                m_streamTimes.clear();
            }
            break;
        default:
            break;
        }

        if (m_pendingRebootMarker) {
            m_pendingRebootMarker = false;
            ScopeEventMarker mk;
            mk.timestampSec = m_pendingRebootMarkerSec;
            mk.level = 0;
            mk.label = QStringLiteral("MCU Reset");
            sink.pushMarker(mk);
        }

        pos += totalFrameLen;
    }

    flushPendingBatch();

    if (pos > 0)
        m_buffer.remove(0, pos);
}

void EmbPlotCodec::handleSchemaFrame(const char *payload, int len, IScopeDataSink &sink)
{
    if (len < 4)
        return;

    const uint8_t streamId = static_cast<uint8_t>(payload[0]);
    const uint16_t jsonLen = readU16LE(payload + 2);
    if (4 + static_cast<int>(jsonLen) > len)
        return;

    const QByteArray jsonBytes(payload + 4, static_cast<int>(jsonLen));
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
        return;

    const QJsonObject root = doc.object();
    ScopeStreamSchema schema;
    schema.streamId = streamId;
    schema.streamName = root.value(QStringLiteral("name")).toString(QStringLiteral("Stream %1").arg(streamId));
    schema.isEventMode = (root.value(QStringLiteral("mode")).toString().trimmed().toLower() == QStringLiteral("event"));
    schema.sampleRateHz = root.value(QStringLiteral("fs")).toDouble(0.0);

    const QJsonArray chArr = root.value(QStringLiteral("ch")).toArray();
    int autoByteOffset = 0;
    for (int i = 0; i < chArr.size() && i < 64; ++i) {
        const QJsonObject co = chArr.at(i).toObject();
        ScopeChannelSpec spec;
        spec.name = co.value(QStringLiteral("n")).toString(QStringLiteral("S%1_CH%2").arg(streamId).arg(i));
        spec.kind = EmbPlotProto::parseChannelKindString(co.value(QStringLiteral("kind")).toString(QStringLiteral("analog")));
        spec.dtype = EmbPlotProto::parseDTypeString(co.value(QStringLiteral("t")).toString(QStringLiteral("f32")));
        spec.unit = co.value(QStringLiteral("u")).toString();
        spec.groupName = co.value(QStringLiteral("g")).toString();

        const QString colorStr = co.value(QStringLiteral("c")).toString();
        if (!colorStr.isEmpty()) {
            const QColor c(colorStr);
            if (c.isValid())
                spec.color = c;
        }

        if (co.contains(QStringLiteral("byte"))) {
            spec.byteOffset = co.value(QStringLiteral("byte")).toInt(autoByteOffset);
        } else {
            spec.byteOffset = autoByteOffset;
            autoByteOffset += EmbPlotProto::dtypeSize(spec.dtype);
        }

        if (co.contains(QStringLiteral("bit"))) {
            spec.bitOffset = co.value(QStringLiteral("bit")).toInt(-1);
            spec.bitWidth = qBound(1, co.value(QStringLiteral("bits")).toInt(1), 32);
        }

        spec.scale = co.value(QStringLiteral("k")).toDouble(1.0);
        spec.offset = co.value(QStringLiteral("b")).toDouble(0.0);

        if (co.value(QStringLiteral("map")).isObject()) {
            const QJsonObject mapObj = co.value(QStringLiteral("map")).toObject();
            for (auto it = mapObj.constBegin(); it != mapObj.constEnd(); ++it) {
                bool okKey = false;
                const int keyVal = it.key().toInt(&okKey);
                if (okKey)
                    spec.stateMap.insert(keyVal, it.value().toString());
            }
        }

        schema.channels.push_back(std::move(spec));
    }

    if (!schema.channels.isEmpty()) {
        m_schemas.insert(streamId, schema);
        sink.configureStream(schema);
    }
}

void EmbPlotCodec::handleUniformDataFrame(const char *payload, int len, uint8_t flags, double hostNowSec,
                                          IScopeDataSink &sink, ScopeSampleBatch &batch)
{
    if (len < 4)
        return;

    const uint8_t streamId    = static_cast<uint8_t>(payload[0]);
    const auto dtype          = static_cast<EmbPlotDType>(static_cast<uint8_t>(payload[1]));
    const uint8_t chCount     = static_cast<uint8_t>(payload[2]);
    const uint8_t sampleCount = static_cast<uint8_t>(payload[3]);

    const int elemSize = EmbPlotProto::dtypeSize(dtype);
    if (elemSize <= 0 || chCount == 0 || chCount > 64 || sampleCount == 0)
        return;

    const bool hasTs       = (flags & EmbPlotProto::FlagHasTs) != 0;
    const bool ts64        = (flags & EmbPlotProto::FlagTs64Bit) != 0;
    const bool perSampleTs = (flags & EmbPlotProto::FlagPerSampleTs) != 0;
    const int tsBytes      = hasTs ? (ts64 ? 8 : 4) : 0;

    int offset = 4;
    const int rowBytes = static_cast<int>(chCount) * elemSize;

    // Coalesce consecutive frames for the same (streamId, channelCount) within feed()
    if (batch.frameCount > 0 && (batch.streamId != streamId || batch.channelCount != chCount)) {
        sink.pushBatch(std::move(batch));
        batch = ScopeSampleBatch{};
    }
    if (batch.frameCount == 0) {
        batch.streamId = streamId;
        batch.channelCount = chCount;
    }
    batch.timestampsSec.reserve(batch.timestampsSec.size() + sampleCount);
    batch.values.reserve(batch.values.size() + static_cast<int>(sampleCount) * static_cast<int>(chCount));

    if (!perSampleTs) {
        uint64_t t0Us = 0;
        uint32_t dtUs = 0;
        if (hasTs) {
            if (offset + tsBytes > len)
                return;
            t0Us = ts64 ? readU64LE(payload + offset) : static_cast<uint64_t>(readU32LE(payload + offset));
            offset += tsBytes;
            if (sampleCount > 1) {
                if (offset + 4 > len)
                    return;
                dtUs = readU32LE(payload + offset);
                offset += 4;
            }
        }

        if (offset + static_cast<int>(sampleCount) * rowBytes > len)
            return;

        double baseT = 0.0;
        if (hasTs)
            baseT = resolveTimestampSec(streamId, true, ts64, t0Us, hostNowSec);

        for (int s = 0; s < sampleCount; ++s) {
            double tSec = 0.0;
            if (hasTs) {
                tSec = baseT + static_cast<double>(dtUs) * static_cast<double>(s) * 1e-6;
                // Keep 32-bit wrap tracker aligned to last sample in batch
                if (s == sampleCount - 1 && sampleCount > 1 && dtUs > 0) {
                    const uint64_t lastRaw = t0Us + static_cast<uint64_t>(dtUs) * static_cast<uint64_t>(s);
                    tSec = resolveTimestampSec(streamId, true, ts64, lastRaw, hostNowSec);
                }
            } else {
                const auto it = m_schemas.constFind(streamId);
                if (it != m_schemas.constEnd() && it->sampleRateHz > 0.0) {
                    tSec = resolveTimestampSec(streamId, false, false, 0, hostNowSec);
                } else {
                    const double step = 0.0005;
                    const double start = hostNowSec - step * static_cast<double>(sampleCount - 1);
                    tSec = start + step * static_cast<double>(s);
                }
            }

            const char *rowPtr = payload + offset + s * rowBytes;
            bool rowValid = true;
            double rowVals[64];
            for (int c = 0; c < chCount; ++c) {
                const double v = readTypedValue(rowPtr + c * elemSize, dtype);
                if (!std::isfinite(v)) {
                    rowValid = false;
                    break;
                }
                rowVals[c] = v;
            }
            if (rowValid) {
                batch.timestampsSec.push_back(tSec);
                for (int c = 0; c < chCount; ++c)
                    batch.values.push_back(rowVals[c]);
                ++batch.frameCount;
                ++m_decodedFrames;
            }
        }
    } else {
        // Per-sample timestamp event mode
        const int entryBytes = tsBytes + rowBytes;
        if (offset + static_cast<int>(sampleCount) * entryBytes > len)
            return;

        for (int s = 0; s < sampleCount; ++s) {
            const char *entryPtr = payload + offset + s * entryBytes;
            uint64_t tsUs = 0;
            if (hasTs)
                tsUs = ts64 ? readU64LE(entryPtr) : static_cast<uint64_t>(readU32LE(entryPtr));
            const double tSec = resolveTimestampSec(streamId, hasTs, ts64, tsUs, hostNowSec);

            const char *rowPtr = entryPtr + tsBytes;
            bool rowValid = true;
            double rowVals[64];
            for (int c = 0; c < chCount; ++c) {
                const double v = readTypedValue(rowPtr + c * elemSize, dtype);
                if (!std::isfinite(v)) {
                    rowValid = false;
                    break;
                }
                rowVals[c] = v;
            }
            if (rowValid) {
                batch.timestampsSec.push_back(tSec);
                for (int c = 0; c < chCount; ++c)
                    batch.values.push_back(rowVals[c]);
                ++batch.frameCount;
                ++m_decodedFrames;
            }
        }
    }
}

void EmbPlotCodec::handleMixedDataFrame(const char *payload, int len, uint8_t flags, double hostNowSec,
                                        IScopeDataSink &sink, ScopeSampleBatch &batch)
{
    if (len < 4)
        return;

    const uint8_t streamId    = static_cast<uint8_t>(payload[0]);
    const uint8_t sampleCount = static_cast<uint8_t>(payload[1]);
    const uint16_t recordSize = readU16LE(payload + 2);
    if (sampleCount == 0 || recordSize == 0)
        return;

    const auto it = m_schemas.constFind(streamId);
    if (it == m_schemas.constEnd() || it->channels.isEmpty())
        return; // Cannot unpack mixed struct without schema

    const ScopeStreamSchema &schema = it.value();
    const int chCount = schema.channels.size();

    const bool hasTs       = (flags & EmbPlotProto::FlagHasTs) != 0;
    const bool ts64        = (flags & EmbPlotProto::FlagTs64Bit) != 0;
    const bool perSampleTs = (flags & EmbPlotProto::FlagPerSampleTs) != 0;
    const int tsBytes      = hasTs ? (ts64 ? 8 : 4) : 0;

    int offset = 4;

    if (batch.frameCount > 0 && (batch.streamId != streamId || batch.channelCount != static_cast<uint16_t>(chCount))) {
        sink.pushBatch(std::move(batch));
        batch = ScopeSampleBatch{};
    }
    if (batch.frameCount == 0) {
        batch.streamId = streamId;
        batch.channelCount = static_cast<uint16_t>(chCount);
    }
    batch.timestampsSec.reserve(batch.timestampsSec.size() + sampleCount);
    batch.values.reserve(batch.values.size() + static_cast<int>(sampleCount) * chCount);

    if (!perSampleTs) {
        uint64_t t0Us = 0;
        uint32_t dtUs = 0;
        if (hasTs) {
            if (offset + tsBytes > len)
                return;
            t0Us = ts64 ? readU64LE(payload + offset) : static_cast<uint64_t>(readU32LE(payload + offset));
            offset += tsBytes;
            if (sampleCount > 1) {
                if (offset + 4 > len)
                    return;
                dtUs = readU32LE(payload + offset);
                offset += 4;
            }
        }
        if (offset + static_cast<int>(sampleCount) * static_cast<int>(recordSize) > len)
            return;

        const double baseT = hasTs ? resolveTimestampSec(streamId, true, ts64, t0Us, hostNowSec) : 0.0;
        for (int s = 0; s < sampleCount; ++s) {
            double tSec = 0.0;
            if (hasTs) {
                tSec = baseT + static_cast<double>(dtUs) * static_cast<double>(s) * 1e-6;
                if (s == sampleCount - 1 && sampleCount > 1 && dtUs > 0) {
                    const uint64_t lastRaw = t0Us + static_cast<uint64_t>(dtUs) * static_cast<uint64_t>(s);
                    tSec = resolveTimestampSec(streamId, true, ts64, lastRaw, hostNowSec);
                }
            } else if (schema.sampleRateHz > 0.0) {
                tSec = resolveTimestampSec(streamId, false, false, 0, hostNowSec);
            } else {
                const double step = 0.0005;
                tSec = (hostNowSec - step * static_cast<double>(sampleCount - 1)) + step * static_cast<double>(s);
            }

            const char *recPtr = payload + offset + s * static_cast<int>(recordSize);
            bool rowValid = true;
            QVarLengthArray<double, 64> rowVals;
            rowVals.resize(chCount);
            for (int c = 0; c < chCount; ++c) {
                bool ok = false;
                const double v = extractChannelValue(recPtr, static_cast<int>(recordSize), schema.channels.at(c), &ok);
                if (!ok) {
                    rowValid = false;
                    break;
                }
                rowVals[c] = v;
            }
            if (rowValid) {
                batch.timestampsSec.push_back(tSec);
                for (int c = 0; c < chCount; ++c)
                    batch.values.push_back(rowVals[c]);
                ++batch.frameCount;
                ++m_decodedFrames;
            }
        }
    } else {
        const int entryBytes = tsBytes + static_cast<int>(recordSize);
        if (offset + static_cast<int>(sampleCount) * entryBytes > len)
            return;

        for (int s = 0; s < sampleCount; ++s) {
            const char *entryPtr = payload + offset + s * entryBytes;
            uint64_t tsUs = 0;
            if (hasTs)
                tsUs = ts64 ? readU64LE(entryPtr) : static_cast<uint64_t>(readU32LE(entryPtr));
            const double tSec = resolveTimestampSec(streamId, hasTs, ts64, tsUs, hostNowSec);

            const char *recPtr = entryPtr + tsBytes;
            bool rowValid = true;
            QVarLengthArray<double, 64> rowVals;
            rowVals.resize(chCount);
            for (int c = 0; c < chCount; ++c) {
                bool ok = false;
                const double v = extractChannelValue(recPtr, static_cast<int>(recordSize), schema.channels.at(c), &ok);
                if (!ok) {
                    rowValid = false;
                    break;
                }
                rowVals[c] = v;
            }
            if (rowValid) {
                batch.timestampsSec.push_back(tSec);
                for (int c = 0; c < chCount; ++c)
                    batch.values.push_back(rowVals[c]);
                ++batch.frameCount;
                ++m_decodedFrames;
            }
        }
    }
}

void EmbPlotCodec::handleMarkerFrame(const char *payload, int len, uint8_t flags, double hostNowSec, IScopeDataSink &sink)
{
    const bool hasTs = (flags & EmbPlotProto::FlagHasTs) != 0;
    const bool ts64  = (flags & EmbPlotProto::FlagTs64Bit) != 0;
    const int tsBytes = hasTs ? (ts64 ? 8 : 4) : 0;

    if (len < tsBytes + 3)
        return;

    uint64_t tsUs = 0;
    if (hasTs)
        tsUs = ts64 ? readU64LE(payload) : static_cast<uint64_t>(readU32LE(payload));

    const uint8_t level = static_cast<uint8_t>(payload[tsBytes]);
    const uint16_t textLen = readU16LE(payload + tsBytes + 1);
    if (tsBytes + 3 + static_cast<int>(textLen) > len)
        return;

    ScopeEventMarker marker;
    marker.timestampSec = resolveTimestampSec(0xFFu, hasTs, ts64, tsUs, hostNowSec);
    marker.level = qMin<uint8_t>(level, 2u);
    marker.label = QString::fromUtf8(payload + tsBytes + 3, static_cast<int>(textLen));
    sink.pushMarker(marker);
}

// ── Static Reference Encoders ───────────────────────────────────────────────
QByteArray EmbPlotCodec::wrapFrame(uint8_t msgType, uint8_t flags, uint16_t seq, const QByteArray &payload)
{
    const bool hasCrc = (flags & EmbPlotProto::FlagHasCrc) != 0;
    QByteArray frame;
    frame.reserve(EmbPlotProto::kHeaderSize + payload.size() + (hasCrc ? 2 : 0));
    frame.append(static_cast<char>(EmbPlotProto::kMagicByte0));
    frame.append(static_cast<char>(EmbPlotProto::kMagicByte1));
    frame.append(static_cast<char>(msgType));
    frame.append(static_cast<char>(flags));
    appendU16LE(frame, seq);
    appendU16LE(frame, static_cast<uint16_t>(payload.size()));
    frame.append(payload);
    if (hasCrc) {
        const uint16_t crc = ProtocolUtils::crc16Modbus(frame);
        appendU16LE(frame, crc);
    }
    return frame;
}

QByteArray EmbPlotCodec::encodeSync(uint8_t action, uint8_t streamId, uint16_t seq, bool withCrc)
{
    QByteArray payload;
    payload.append(static_cast<char>(action));
    payload.append(static_cast<char>(streamId));
    appendU16LE(payload, 0);
    const uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    return wrapFrame(EmbPlotProto::MsgSync, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeSchema(uint8_t streamId, const QByteArray &utf8Json, uint16_t seq, bool withCrc)
{
    QByteArray payload;
    payload.reserve(4 + utf8Json.size());
    payload.append(static_cast<char>(streamId));
    payload.append(static_cast<char>(0));
    appendU16LE(payload, static_cast<uint16_t>(utf8Json.size()));
    payload.append(utf8Json);
    const uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    return wrapFrame(EmbPlotProto::MsgSchema, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeUniformFloat32(uint8_t streamId,
                                              const QVector<float> &valuesRowMajor,
                                              uint8_t chCount,
                                              uint8_t sampleCount,
                                              bool hasTs,
                                              uint64_t t0Us,
                                              uint32_t dtUs,
                                              bool ts64,
                                              uint16_t seq,
                                              bool withCrc)
{
    QByteArray payload;
    payload.append(static_cast<char>(streamId));
    payload.append(static_cast<char>(EmbPlotDType::F32));
    payload.append(static_cast<char>(chCount));
    payload.append(static_cast<char>(sampleCount));

    uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    if (hasTs) {
        flags |= EmbPlotProto::FlagHasTs;
        if (ts64) {
            flags |= EmbPlotProto::FlagTs64Bit;
            appendU64LE(payload, t0Us);
        } else {
            appendU32LE(payload, static_cast<uint32_t>(t0Us & 0xFFFFFFFFULL));
        }
        if (sampleCount > 1)
            appendU32LE(payload, dtUs);
    }

    const int expected = static_cast<int>(chCount) * static_cast<int>(sampleCount);
    for (int i = 0; i < expected; ++i)
        appendF32LE(payload, (i < valuesRowMajor.size()) ? valuesRowMajor.at(i) : 0.0f);

    return wrapFrame(EmbPlotProto::MsgDataUniform, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeUniformInt16(uint8_t streamId,
                                            const QVector<int16_t> &valuesRowMajor,
                                            uint8_t chCount,
                                            uint8_t sampleCount,
                                            bool hasTs,
                                            uint64_t t0Us,
                                            uint32_t dtUs,
                                            uint16_t seq,
                                            bool withCrc)
{
    QByteArray payload;
    payload.append(static_cast<char>(streamId));
    payload.append(static_cast<char>(EmbPlotDType::I16));
    payload.append(static_cast<char>(chCount));
    payload.append(static_cast<char>(sampleCount));

    uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    if (hasTs) {
        flags |= EmbPlotProto::FlagHasTs;
        appendU32LE(payload, static_cast<uint32_t>(t0Us & 0xFFFFFFFFULL));
        if (sampleCount > 1)
            appendU32LE(payload, dtUs);
    }

    const int expected = static_cast<int>(chCount) * static_cast<int>(sampleCount);
    for (int i = 0; i < expected; ++i) {
        const uint16_t u = static_cast<uint16_t>((i < valuesRowMajor.size()) ? valuesRowMajor.at(i) : 0);
        appendU16LE(payload, u);
    }

    return wrapFrame(EmbPlotProto::MsgDataUniform, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeMixedPeriodic(uint8_t streamId,
                                             const QByteArray &recordsBytes,
                                             uint8_t sampleCount,
                                             uint16_t recordSize,
                                             bool hasTs,
                                             uint64_t t0Us,
                                             uint32_t dtUs,
                                             bool ts64,
                                             uint16_t seq,
                                             bool withCrc)
{
    QByteArray payload;
    payload.append(static_cast<char>(streamId));
    payload.append(static_cast<char>(sampleCount));
    appendU16LE(payload, recordSize);

    uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    if (hasTs) {
        flags |= EmbPlotProto::FlagHasTs;
        if (ts64) {
            flags |= EmbPlotProto::FlagTs64Bit;
            appendU64LE(payload, t0Us);
        } else {
            appendU32LE(payload, static_cast<uint32_t>(t0Us & 0xFFFFFFFFULL));
        }
        if (sampleCount > 1)
            appendU32LE(payload, dtUs);
    }
    payload.append(recordsBytes);
    return wrapFrame(EmbPlotProto::MsgDataMixed, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeMixedEvent(uint8_t streamId,
                                          const QVector<uint64_t> &timestampsUs,
                                          const QVector<QByteArray> &records,
                                          uint16_t recordSize,
                                          bool ts64,
                                          uint16_t seq,
                                          bool withCrc)
{
    const int count = qMin(timestampsUs.size(), records.size());
    QByteArray payload;
    payload.append(static_cast<char>(streamId));
    payload.append(static_cast<char>(count));
    appendU16LE(payload, recordSize);

    uint8_t flags = (withCrc ? EmbPlotProto::FlagHasCrc : 0)
                  | EmbPlotProto::FlagHasTs
                  | EmbPlotProto::FlagPerSampleTs;
    if (ts64)
        flags |= EmbPlotProto::FlagTs64Bit;

    for (int i = 0; i < count; ++i) {
        if (ts64)
            appendU64LE(payload, timestampsUs.at(i));
        else
            appendU32LE(payload, static_cast<uint32_t>(timestampsUs.at(i) & 0xFFFFFFFFULL));

        QByteArray rec = records.at(i);
        if (rec.size() < recordSize)
            rec.append(QByteArray(recordSize - rec.size(), '\0'));
        payload.append(rec.left(recordSize));
    }

    return wrapFrame(EmbPlotProto::MsgDataMixed, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeMarker(const QString &label,
                                      uint8_t level,
                                      bool hasTs,
                                      uint64_t tsUs,
                                      bool ts64,
                                      uint16_t seq,
                                      bool withCrc)
{
    const QByteArray utf8 = label.toUtf8();
    QByteArray payload;
    uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    if (hasTs) {
        flags |= EmbPlotProto::FlagHasTs;
        if (ts64) {
            flags |= EmbPlotProto::FlagTs64Bit;
            appendU64LE(payload, tsUs);
        } else {
            appendU32LE(payload, static_cast<uint32_t>(tsUs & 0xFFFFFFFFULL));
        }
    }
    payload.append(static_cast<char>(level));
    appendU16LE(payload, static_cast<uint16_t>(utf8.size()));
    payload.append(utf8);
    return wrapFrame(EmbPlotProto::MsgMarker, flags, seq, payload);
}

QByteArray EmbPlotCodec::encodeCmdFloat32(uint16_t cmdId, float value, uint16_t seq, bool withCrc)
{
    QByteArray payload;
    appendU16LE(payload, cmdId);
    payload.append(static_cast<char>(EmbPlotDType::F32));
    payload.append(static_cast<char>(4));
    appendF32LE(payload, value);
    const uint8_t flags = withCrc ? EmbPlotProto::FlagHasCrc : 0;
    return wrapFrame(EmbPlotProto::MsgCmd, flags, seq, payload);
}

// ═════════════════════════════════════════════════════════════════════════════
// 2. CsvTextCodec
// ═════════════════════════════════════════════════════════════════════════════
QString CsvTextCodec::specSummary() const
{
    return QStringLiteral("Text Line: \"1.25, 3.40, 1500\\n\" or \"Id:1.25, Iq:3.40, Speed:1500\\n\"");
}

void CsvTextCodec::reset()
{
    m_buffer.clear();
    m_decodedFrames = 0;
}

void CsvTextCodec::feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink)
{
    if (chunk.isEmpty())
        return;

    m_buffer.append(chunk);
    if (m_buffer.size() > kMaxBufferSize)
        m_buffer.remove(0, m_buffer.size() - kMaxBufferSize);

    QVector<TelemetrySample> decoded;
    int searchFrom = 0;
    while (true) {
        const int nl = m_buffer.indexOf('\n', searchFrom);
        if (nl < 0)
            break;

        const QByteArray rawLine = m_buffer.mid(searchFrom, nl - searchFrom).trimmed();
        searchFrom = nl + 1;
        if (rawLine.isEmpty())
            continue;

        const QString line = QString::fromUtf8(rawLine);
        const QStringList tokens = line.split(QLatin1Char(','), Qt::SkipEmptyParts);
        TelemetrySample sample;
        sample.timestampSec = hostNowSec;
        bool hasAnyNames = false;

        for (int i = 0; i < tokens.size(); ++i) {
            const QString tok = tokens.at(i).trimmed();
            if (tok.isEmpty())
                continue;

            const int sepIdx = tok.indexOf(QLatin1Char(':'));
            const int eqIdx  = tok.indexOf(QLatin1Char('='));
            const int keySep = (sepIdx >= 0 && eqIdx >= 0) ? qMin(sepIdx, eqIdx) : qMax(sepIdx, eqIdx);

            if (keySep > 0) {
                const QString maybeKey = tok.left(keySep).trimmed();
                const QString maybeVal = tok.mid(keySep + 1).trimmed();
                bool okVal = false;
                const double v = maybeVal.toDouble(&okVal);
                if (okVal && std::isfinite(v)) {
                    if (i == 0 && tokens.size() > 1
                        && !tokens.at(1).contains(QLatin1Char(':'))
                        && !tokens.at(1).contains(QLatin1Char('='))) {
                        sample.values.push_back(v);
                        sample.channelNames.push_back(QString());
                    } else {
                        hasAnyNames = true;
                        sample.values.push_back(v);
                        sample.channelNames.push_back(maybeKey);
                    }
                    continue;
                }
            }

            if (tokens.size() == 1 && (tok.contains(QLatin1Char(' ')) || tok.contains(QLatin1Char('\t')))) {
                const QStringList wsTokens = tok.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString &wt : wsTokens) {
                    bool okNum = false;
                    const double v = wt.trimmed().toDouble(&okNum);
                    if (okNum && std::isfinite(v))
                        sample.values.push_back(v);
                }
                break;
            }

            bool okNum = false;
            const double v = tok.toDouble(&okNum);
            if (okNum && std::isfinite(v)) {
                sample.values.push_back(v);
                sample.channelNames.push_back(QString());
            }
        }

        if (!hasAnyNames)
            sample.channelNames.clear();

        if (!sample.values.isEmpty()) {
            ++m_decodedFrames;
            decoded.push_back(std::move(sample));
        }
    }

    if (searchFrom > 0)
        m_buffer.remove(0, searchFrom);

    if (decoded.isEmpty())
        return;

    const int nFrames = decoded.size();
    const double step = 0.0005;
    const double start = hostNowSec - step * static_cast<double>(nFrames - 1);

    int maxCh = 0;
    QStringList names;
    for (const auto &s : decoded) {
        maxCh = qMax(maxCh, s.values.size());
        if (names.isEmpty() && !s.channelNames.isEmpty())
            names = s.channelNames;
    }

    ScopeSampleBatch batch;
    batch.streamId = 0;
    batch.frameCount = static_cast<uint32_t>(nFrames);
    batch.channelCount = static_cast<uint16_t>(maxCh);
    batch.channelNames = names;
    batch.timestampsSec.reserve(nFrames);
    batch.values.reserve(nFrames * maxCh);

    for (int i = 0; i < nFrames; ++i) {
        batch.timestampsSec.push_back(start + step * static_cast<double>(i));
        const auto &vals = decoded.at(i).values;
        for (int c = 0; c < maxCh; ++c)
            batch.values.push_back((c < vals.size()) ? vals.at(c) : 0.0);
    }

    sink.pushBatch(std::move(batch));
}

// ═════════════════════════════════════════════════════════════════════════════
// 3. JustFloatCodec
// ═════════════════════════════════════════════════════════════════════════════
QString JustFloatCodec::specSummary() const
{
    return QStringLiteral("JustFloat: float32[N] LE + tail [00 00 80 7F] (VOFA+ compatible)");
}

void JustFloatCodec::reset()
{
    m_buffer.clear();
    m_decodedFrames = 0;
}

void JustFloatCodec::feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink)
{
    if (chunk.isEmpty())
        return;

    m_buffer.append(chunk);
    if (m_buffer.size() > kMaxBufferSize)
        m_buffer.remove(0, m_buffer.size() - kMaxBufferSize);

    static const QByteArray kTail = QByteArray::fromHex("0000807F");
    QVector<QVector<double>> frames;
    int maxCh = 0;
    int pos = 0;

    while (true) {
        const int tailIdx = m_buffer.indexOf(kTail, pos);
        if (tailIdx < 0)
            break;

        const int frameBytes = tailIdx - pos;
        if (frameBytes > 0 && (frameBytes % 4) == 0 && frameBytes <= 64 * 4) {
            const int chCount = frameBytes / 4;
            QVector<double> vals;
            vals.reserve(chCount);
            bool allFinite = true;
            for (int c = 0; c < chCount; ++c) {
                const float f = readF32LE(m_buffer.constData() + pos + c * 4);
                if (!std::isfinite(f)) {
                    allFinite = false;
                    break;
                }
                vals.push_back(static_cast<double>(f));
            }
            if (allFinite && !vals.isEmpty()) {
                maxCh = qMax(maxCh, chCount);
                ++m_decodedFrames;
                frames.push_back(std::move(vals));
            }
        }
        pos = tailIdx + 4;
    }

    if (pos > 0)
        m_buffer.remove(0, pos);

    if (frames.isEmpty())
        return;

    const int nFrames = frames.size();
    const double step = 0.0005;
    const double start = hostNowSec - step * static_cast<double>(nFrames - 1);

    ScopeSampleBatch batch;
    batch.streamId = 0;
    batch.frameCount = static_cast<uint32_t>(nFrames);
    batch.channelCount = static_cast<uint16_t>(maxCh);
    batch.timestampsSec.reserve(nFrames);
    batch.values.reserve(nFrames * maxCh);

    for (int i = 0; i < nFrames; ++i) {
        batch.timestampsSec.push_back(start + step * static_cast<double>(i));
        const auto &vals = frames.at(i);
        for (int c = 0; c < maxCh; ++c)
            batch.values.push_back((c < vals.size()) ? vals.at(c) : 0.0);
    }

    sink.pushBatch(std::move(batch));
}

QByteArray JustFloatCodec::encodeJustFloat(const QVector<float> &values)
{
    QByteArray frame;
    frame.reserve(values.size() * 4 + 4);
    for (float f : values)
        appendF32LE(frame, f);
    frame.append(static_cast<char>(0x00));
    frame.append(static_cast<char>(0x00));
    frame.append(static_cast<char>(0x80));
    frame.append(static_cast<char>(0x7F));
    return frame;
}

// ═════════════════════════════════════════════════════════════════════════════
// 4. CodecRegistry
// ═════════════════════════════════════════════════════════════════════════════
CodecRegistry::CodecRegistry()
{
    registerCodec(std::make_shared<EmbPlotCodec>());
    registerCodec(std::make_shared<CsvTextCodec>());
    registerCodec(std::make_shared<JustFloatCodec>());
}

void CodecRegistry::registerCodec(std::shared_ptr<IProtocolCodec> codec)
{
    if (!codec || codec->id().trimmed().isEmpty())
        return;
    for (int i = 0; i < m_codecs.size(); ++i) {
        if (m_codecs.at(i)->id() == codec->id()) {
            m_codecs[i] = std::move(codec);
            return;
        }
    }
    m_codecs.push_back(std::move(codec));
}

bool CodecRegistry::unregisterCodec(const QString &id)
{
    for (int i = 0; i < m_codecs.size(); ++i) {
        if (m_codecs.at(i)->id() == id) {
            m_codecs.removeAt(i);
            return true;
        }
    }
    return false;
}

QStringList CodecRegistry::codecNames() const
{
    QStringList names;
    for (const auto &c : m_codecs)
        names << c->displayName();
    return names;
}

QStringList CodecRegistry::codecIds() const
{
    QStringList ids;
    for (const auto &c : m_codecs)
        ids << c->id();
    return ids;
}

std::shared_ptr<IProtocolCodec> CodecRegistry::findById(const QString &id) const
{
    for (const auto &c : m_codecs) {
        if (c->id().compare(id, Qt::CaseInsensitive) == 0)
            return c;
    }
    return nullptr;
}

std::shared_ptr<IProtocolCodec> CodecRegistry::findByName(const QString &nameOrId) const
{
    const QString q = nameOrId.trimmed();
    for (const auto &c : m_codecs) {
        if (c->displayName().compare(q, Qt::CaseInsensitive) == 0
            || c->id().compare(q, Qt::CaseInsensitive) == 0) {
            return c;
        }
    }
    const QString u = q.toUpper();
    if (u.contains(QStringLiteral("JUSTFLOAT")) || u.contains(QStringLiteral("FLOAT")))
        return findById(QStringLiteral("justfloat"));
    if (u.contains(QStringLiteral("CSV")) || u.contains(QStringLiteral("TEXT")))
        return findById(QStringLiteral("csv"));
    return findById(QStringLiteral("embplot"));
}
