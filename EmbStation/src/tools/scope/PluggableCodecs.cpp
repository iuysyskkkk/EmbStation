#include "PluggableCodecs.h"

#include "core/ProtocolUtils.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <cstring>

namespace {
constexpr int kMaxCodecBuffer = 512 * 1024;

inline uint16_t rdU16(const char *p, bool be)
{
    const auto b0 = static_cast<uint8_t>(p[0]);
    const auto b1 = static_cast<uint8_t>(p[1]);
    return be ? static_cast<uint16_t>((b0 << 8) | b1) : static_cast<uint16_t>(b0 | (b1 << 8));
}

inline uint32_t rdU32(const char *p, bool be)
{
    const auto b0 = static_cast<uint8_t>(p[0]);
    const auto b1 = static_cast<uint8_t>(p[1]);
    const auto b2 = static_cast<uint8_t>(p[2]);
    const auto b3 = static_cast<uint8_t>(p[3]);
    if (be)
        return (static_cast<uint32_t>(b0) << 24) | (static_cast<uint32_t>(b1) << 16)
             | (static_cast<uint32_t>(b2) << 8) | b3;
    return b0 | (static_cast<uint32_t>(b1) << 8)
         | (static_cast<uint32_t>(b2) << 16) | (static_cast<uint32_t>(b3) << 24);
}

inline uint64_t rdU64(const char *p, bool be)
{
    if (be)
        return (static_cast<uint64_t>(rdU32(p, true)) << 32) | rdU32(p + 4, true);
    return rdU32(p, false) | (static_cast<uint64_t>(rdU32(p + 4, false)) << 32);
}

inline double rdTyped(const char *p, EmbPlotDType dt, bool be)
{
    switch (dt) {
    case EmbPlotDType::I8:  return static_cast<double>(static_cast<int8_t>(p[0]));
    case EmbPlotDType::U8:  return static_cast<double>(static_cast<uint8_t>(p[0]));
    case EmbPlotDType::I16: return static_cast<double>(static_cast<int16_t>(rdU16(p, be)));
    case EmbPlotDType::U16: return static_cast<double>(rdU16(p, be));
    case EmbPlotDType::I32: return static_cast<double>(static_cast<int32_t>(rdU32(p, be)));
    case EmbPlotDType::U32: return static_cast<double>(rdU32(p, be));
    case EmbPlotDType::F32: {
        const uint32_t u = rdU32(p, be);
        float f = 0.0f;
        std::memcpy(&f, &u, sizeof(float));
        return static_cast<double>(f);
    }
    case EmbPlotDType::F64: {
        const uint64_t u = rdU64(p, be);
        double d = 0.0;
        std::memcpy(&d, &u, sizeof(double));
        return d;
    }
    default:
        return 0.0;
    }
}

inline int resolveSignedIndex(int idx, int frameLen)
{
    return (idx < 0) ? (frameLen + idx) : idx;
}
} // namespace

bool parseScopeSchemaJson(uint8_t streamId, const QByteArray &jsonBytes, ScopeStreamSchema *outSchema, QString *errorOut)
{
    if (!outSchema)
        return false;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid schema JSON: %1").arg(err.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    ScopeStreamSchema schema;
    schema.streamId = streamId;
    schema.streamName = root.value(QStringLiteral("name")).toString(QStringLiteral("Stream %1").arg(streamId));
    schema.isEventMode = (root.value(QStringLiteral("mode")).toString().trimmed().toLower() == QStringLiteral("event"));
    schema.sampleRateHz = root.value(QStringLiteral("fs")).toDouble(0.0);

    const QJsonArray chArr = root.contains(QStringLiteral("ch"))
                                 ? root.value(QStringLiteral("ch")).toArray()
                                 : root.value(QStringLiteral("channels")).toArray();

    int autoByteOffset = 0;
    for (int i = 0; i < chArr.size() && i < 64; ++i) {
        const QJsonObject co = chArr.at(i).toObject();
        ScopeChannelSpec spec;
        spec.name = co.value(QStringLiteral("n")).toString(
            co.value(QStringLiteral("name")).toString(QStringLiteral("S%1_CH%2").arg(streamId).arg(i)));
        spec.kind = EmbPlotProto::parseChannelKindString(co.value(QStringLiteral("kind")).toString(QStringLiteral("analog")));
        spec.dtype = EmbPlotProto::parseDTypeString(
            co.value(QStringLiteral("t")).toString(co.value(QStringLiteral("type")).toString(QStringLiteral("f32"))));
        spec.unit = co.value(QStringLiteral("u")).toString(co.value(QStringLiteral("unit")).toString());
        spec.groupName = co.value(QStringLiteral("g")).toString(co.value(QStringLiteral("group")).toString());

        const QString colorStr = co.value(QStringLiteral("c")).toString(co.value(QStringLiteral("color")).toString());
        if (!colorStr.isEmpty()) {
            const QColor c(colorStr);
            if (c.isValid())
                spec.color = c;
        }

        if (co.contains(QStringLiteral("byte"))) {
            spec.byteOffset = co.value(QStringLiteral("byte")).toInt(autoByteOffset);
        } else if (co.contains(QStringLiteral("offset"))) {
            spec.byteOffset = co.value(QStringLiteral("offset")).toInt(autoByteOffset);
        } else {
            spec.byteOffset = autoByteOffset;
            autoByteOffset += EmbPlotProto::dtypeSize(spec.dtype);
        }

        if (co.contains(QStringLiteral("bit"))) {
            spec.bitOffset = co.value(QStringLiteral("bit")).toInt(-1);
            spec.bitWidth = qBound(1, co.value(QStringLiteral("bits")).toInt(1), 32);
        }

        spec.scale = co.value(QStringLiteral("k")).toDouble(co.value(QStringLiteral("scale")).toDouble(1.0));
        spec.offset = co.value(QStringLiteral("b")).toDouble(co.value(QStringLiteral("offsetVal")).toDouble(0.0));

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

    if (schema.channels.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Schema JSON has no channels");
        return false;
    }

    *outSchema = std::move(schema);
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
// 1. DeclarativeJsonCodec
// ═════════════════════════════════════════════════════════════════════════════
std::shared_ptr<DeclarativeJsonCodec> DeclarativeJsonCodec::loadFromFile(const QString &filePath, QString *errorOut)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open codec JSON '%1': %2").arg(filePath, f.errorString());
        return nullptr;
    }
    return loadFromJson(f.readAll(), filePath, errorOut);
}

std::shared_ptr<DeclarativeJsonCodec> DeclarativeJsonCodec::loadFromJson(const QByteArray &jsonBytes,
                                                                         const QString &sourcePath,
                                                                         QString *errorOut)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid codec JSON: %1").arg(err.errorString());
        return nullptr;
    }

    const QJsonObject root = doc.object();
    auto codec = std::make_shared<DeclarativeJsonCodec>();
    codec->m_sourcePath = sourcePath;
    codec->m_id = root.value(QStringLiteral("id")).toString().trimmed();
    if (codec->m_id.isEmpty())
        codec->m_id = QFileInfo(sourcePath).completeBaseName();
    if (codec->m_id.isEmpty())
        codec->m_id = QStringLiteral("custom.json");

    codec->m_displayName = root.value(QStringLiteral("name")).toString(codec->m_id).trimmed();
    codec->m_summary = root.value(QStringLiteral("summary")).toString(
        QStringLiteral("Declarative JSON Codec (%1)").arg(codec->m_displayName));
    codec->m_streamId = static_cast<uint8_t>(qBound(0, root.value(QStringLiteral("streamId")).toInt(0), 255));

    const QString syncHex = root.value(QStringLiteral("syncHex")).toString().trimmed();
    if (!syncHex.isEmpty()) {
        bool okHex = false;
        codec->m_syncBytes = ProtocolUtils::parseHexPayload(syncHex, &okHex);
        if (!okHex || codec->m_syncBytes.isEmpty()) {
            if (errorOut) *errorOut = QStringLiteral("Invalid syncHex in codec JSON: %1").arg(syncHex);
            return nullptr;
        }
    }

    codec->m_fixedFrameSize = root.value(QStringLiteral("frameSize")).toInt(0);
    codec->m_lengthOffset = root.value(QStringLiteral("lengthOffset")).toInt(-1);
    codec->m_lengthSize = qBound(1, root.value(QStringLiteral("lengthSize")).toInt(1), 2);
    codec->m_lengthBigEndian = (root.value(QStringLiteral("lengthEndian")).toString().toLower() == QStringLiteral("big"));
    codec->m_lengthAdjust = root.value(QStringLiteral("lengthAdjust")).toInt(0);

    if (codec->m_fixedFrameSize <= 0 && codec->m_lengthOffset < 0) {
        if (errorOut) *errorOut = QStringLiteral("Codec JSON must specify either 'frameSize' > 0 or 'lengthOffset' >= 0");
        return nullptr;
    }

    if (root.value(QStringLiteral("checksum")).isObject()) {
        const QJsonObject ck = root.value(QStringLiteral("checksum")).toObject();
        const QString ctype = ck.value(QStringLiteral("type")).toString(QStringLiteral("none")).trimmed().toLower();
        if (ctype == QStringLiteral("crc16_modbus") || ctype == QStringLiteral("crc16"))
            codec->m_checksumType = ChecksumType::Crc16Modbus;
        else if (ctype == QStringLiteral("crc16_ccitt"))
            codec->m_checksumType = ChecksumType::Crc16Ccitt;
        else if (ctype == QStringLiteral("sum8"))
            codec->m_checksumType = ChecksumType::Sum8;
        else if (ctype == QStringLiteral("xor8"))
            codec->m_checksumType = ChecksumType::Xor8;
        else
            codec->m_checksumType = ChecksumType::None;

        const int defaultCkOff = (codec->m_checksumType == ChecksumType::Sum8 || codec->m_checksumType == ChecksumType::Xor8) ? -1 : -2;
        codec->m_checksumOffset = ck.value(QStringLiteral("offset")).toInt(defaultCkOff);
        codec->m_checksumBigEndian = ck.value(QStringLiteral("bigEndian")).toBool(false);
        codec->m_checksumStart = ck.value(QStringLiteral("start")).toInt(0);
        codec->m_checksumEnd = ck.value(QStringLiteral("end")).toInt(codec->m_checksumOffset);
    }

    if (!parseScopeSchemaJson(codec->m_streamId, jsonBytes, &codec->m_schema, errorOut))
        return nullptr;

    const bool defaultBigEndian = (root.value(QStringLiteral("endian")).toString().trimmed().toLower() == QStringLiteral("big"));
    const QJsonArray chArr = root.contains(QStringLiteral("ch"))
                                 ? root.value(QStringLiteral("ch")).toArray()
                                 : root.value(QStringLiteral("channels")).toArray();

    for (int i = 0; i < codec->m_schema.channels.size(); ++i) {
        FieldSpec fs;
        fs.spec = codec->m_schema.channels.at(i);
        fs.bigEndian = defaultBigEndian;
        if (i < chArr.size()) {
            const QJsonObject co = chArr.at(i).toObject();
            if (co.contains(QStringLiteral("endian")))
                fs.bigEndian = (co.value(QStringLiteral("endian")).toString().trimmed().toLower() == QStringLiteral("big"));
        }
        codec->m_fields.push_back(std::move(fs));
    }

    return codec;
}

void DeclarativeJsonCodec::reset()
{
    m_buffer.clear();
    m_schemaEmitted = false;
    m_sampleIndex = 0;
    m_decodedFrames = 0;
    m_crcErrors = 0;
}

bool DeclarativeJsonCodec::verifyChecksum(const char *frame, int frameLen) const
{
    if (m_checksumType == ChecksumType::None)
        return true;

    const int ckPos = resolveSignedIndex(m_checksumOffset, frameLen);
    const int ckStart = resolveSignedIndex(m_checksumStart, frameLen);
    const int ckEnd = resolveSignedIndex(m_checksumEnd, frameLen);
    const int ckSize = (m_checksumType == ChecksumType::Sum8 || m_checksumType == ChecksumType::Xor8) ? 1 : 2;

    if (ckPos < 0 || ckPos + ckSize > frameLen || ckStart < 0 || ckEnd < ckStart || ckEnd > frameLen)
        return false;

    const QByteArray region(frame + ckStart, ckEnd - ckStart);
    switch (m_checksumType) {
    case ChecksumType::Crc16Modbus:
        return ProtocolUtils::crc16Modbus(region) == rdU16(frame + ckPos, m_checksumBigEndian);
    case ChecksumType::Crc16Ccitt:
        return ProtocolUtils::crc16Ccitt(region) == rdU16(frame + ckPos, m_checksumBigEndian);
    case ChecksumType::Sum8:
        return ProtocolUtils::checksumSum8(region) == static_cast<uint8_t>(frame[ckPos]);
    case ChecksumType::Xor8:
        return ProtocolUtils::checksumXor8(region) == static_cast<uint8_t>(frame[ckPos]);
    default:
        return true;
    }
}

double DeclarativeJsonCodec::extractField(const char *frame, int frameLen, const FieldSpec &fs, bool *ok) const
{
    const int sz = EmbPlotProto::dtypeSize(fs.spec.dtype);
    const int off = fs.spec.byteOffset;
    if (sz <= 0 || off < 0 || off + sz > frameLen) {
        if (ok) *ok = false;
        return 0.0;
    }

    if (fs.spec.bitOffset >= 0) {
        uint64_t bits = 0;
        switch (fs.spec.dtype) {
        case EmbPlotDType::I8:
        case EmbPlotDType::U8:  bits = static_cast<uint8_t>(frame[off]); break;
        case EmbPlotDType::I16:
        case EmbPlotDType::U16: bits = rdU16(frame + off, fs.bigEndian); break;
        case EmbPlotDType::I32:
        case EmbPlotDType::U32: bits = rdU32(frame + off, fs.bigEndian); break;
        default: bits = static_cast<uint8_t>(frame[off]); break;
        }
        const int width = qBound(1, fs.spec.bitWidth, 32);
        const uint64_t mask = (width >= 32) ? 0xFFFFFFFFULL : ((1ULL << width) - 1ULL);
        if (ok) *ok = true;
        return static_cast<double>((bits >> fs.spec.bitOffset) & mask);
    }

    const double v = rdTyped(frame + off, fs.spec.dtype, fs.bigEndian);
    if (!std::isfinite(v)) {
        if (ok) *ok = false;
        return 0.0;
    }
    if (ok) *ok = true;
    return v;
}

void DeclarativeJsonCodec::feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink)
{
    if (chunk.isEmpty() || m_fields.isEmpty())
        return;

    m_buffer.append(chunk);
    if (m_buffer.size() > kMaxCodecBuffer)
        m_buffer.remove(0, m_buffer.size() - kMaxCodecBuffer);

    ScopeSampleBatch batch;
    batch.streamId = m_streamId;
    batch.channelCount = static_cast<uint16_t>(m_fields.size());

    int pos = 0;
    const int n = m_buffer.size();
    const int syncLen = m_syncBytes.size();
    const int minHeader = qMax(syncLen, (m_lengthOffset >= 0) ? (m_lengthOffset + m_lengthSize) : m_fixedFrameSize);

    while (pos + minHeader <= n) {
        if (syncLen > 0) {
            if (std::memcmp(m_buffer.constData() + pos, m_syncBytes.constData(), static_cast<size_t>(syncLen)) != 0) {
                ++pos;
                continue;
            }
        }

        int frameLen = m_fixedFrameSize;
        if (m_lengthOffset >= 0) {
            const int rawLen = (m_lengthSize == 2)
                                   ? static_cast<int>(rdU16(m_buffer.constData() + pos + m_lengthOffset, m_lengthBigEndian))
                                   : static_cast<int>(static_cast<uint8_t>(m_buffer[pos + m_lengthOffset]));
            frameLen = rawLen + m_lengthAdjust;
        }

        if (frameLen < minHeader || frameLen > 65535) {
            ++pos;
            continue;
        }
        if (pos + frameLen > n)
            break;

        const char *framePtr = m_buffer.constData() + pos;
        if (!verifyChecksum(framePtr, frameLen)) {
            ++m_crcErrors;
            sink.reportCrcError(1);
            ++pos;
            continue;
        }

        if (!m_schemaEmitted) {
            m_schemaEmitted = true;
            sink.configureStream(m_schema);
        }

        QVector<double> row;
        row.reserve(m_fields.size());
        bool rowOk = true;
        for (const FieldSpec &fs : m_fields) {
            bool ok = false;
            const double v = extractField(framePtr, frameLen, fs, &ok);
            if (!ok) {
                rowOk = false;
                break;
            }
            row.push_back(v);
        }

        if (rowOk) {
            const double tSec = (m_schema.sampleRateHz > 0.0)
                                    ? (static_cast<double>(m_sampleIndex++) / m_schema.sampleRateHz)
                                    : hostNowSec;
            batch.timestampsSec.push_back(tSec);
            for (double v : row)
                batch.values.push_back(v);
            ++batch.frameCount;
            ++m_decodedFrames;
        }

        pos += frameLen;
    }

    if (pos > 0)
        m_buffer.remove(0, pos);

    if (batch.frameCount > 0) {
        if (m_schema.sampleRateHz <= 0.0 && batch.frameCount > 1) {
            const double step = 0.0005;
            const double start = hostNowSec - step * static_cast<double>(batch.frameCount - 1);
            for (uint32_t i = 0; i < batch.frameCount; ++i)
                batch.timestampsSec[static_cast<int>(i)] = start + step * static_cast<double>(i);
        }
        sink.pushBatch(std::move(batch));
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// 2. NativeDllCodec (Pure C-ABI DLL)
// ═════════════════════════════════════════════════════════════════════════════
std::shared_ptr<NativeDllCodec> NativeDllCodec::loadFromFile(const QString &dllPath, QString *errorOut)
{
    auto codec = std::make_shared<NativeDllCodec>();
    codec->m_dllPath = dllPath;
    codec->m_lib = std::make_unique<QLibrary>(dllPath);
    if (!codec->m_lib->load()) {
        if (errorOut) *errorOut = QStringLiteral("Failed to load codec DLL '%1': %2").arg(dllPath, codec->m_lib->errorString());
        return nullptr;
    }

    auto getPlugin = reinterpret_cast<emb_get_codec_plugin_fn>(codec->m_lib->resolve("embstation_get_codec_plugin"));
    if (!getPlugin) {
        if (errorOut) *errorOut = QStringLiteral("DLL '%1' missing export 'embstation_get_codec_plugin'").arg(QFileInfo(dllPath).fileName());
        codec->m_lib->unload();
        return nullptr;
    }

    const emb_codec_plugin_t *plugin = getPlugin();
    if (!plugin || plugin->info.api_version != EMB_CODEC_API_VERSION
        || !plugin->create || !plugin->feed || !plugin->destroy) {
        if (errorOut) *errorOut = QStringLiteral("Incompatible or incomplete codec plugin ABI (expected v%1)").arg(EMB_CODEC_API_VERSION);
        codec->m_lib->unload();
        return nullptr;
    }

    codec->m_plugin = plugin;
    codec->m_id = plugin->info.id ? QString::fromUtf8(plugin->info.id).trimmed() : QFileInfo(dllPath).completeBaseName();
    codec->m_displayName = plugin->info.display_name ? QString::fromUtf8(plugin->info.display_name).trimmed() : codec->m_id;
    codec->m_summary = plugin->info.summary ? QString::fromUtf8(plugin->info.summary).trimmed()
                                            : QStringLiteral("Native C-ABI Codec (%1)").arg(QFileInfo(dllPath).fileName());

    codec->m_vtable.configure_schema_json = &NativeDllCodec::cbConfigureSchemaJson;
    codec->m_vtable.push_batch            = &NativeDllCodec::cbPushBatch;
    codec->m_vtable.push_marker           = &NativeDllCodec::cbPushMarker;
    codec->m_vtable.report_error          = &NativeDllCodec::cbReportError;

    codec->m_handle = codec->m_plugin->create(&codec->m_vtable, codec.get());
    if (!codec->m_handle) {
        if (errorOut) *errorOut = QStringLiteral("Codec plugin '%1' create() returned null").arg(codec->m_displayName);
        codec->m_lib->unload();
        return nullptr;
    }

    return codec;
}

NativeDllCodec::~NativeDllCodec()
{
    if (m_plugin && m_handle && m_plugin->destroy) {
        m_plugin->destroy(m_handle);
        m_handle = nullptr;
    }
    if (m_lib && m_lib->isLoaded())
        m_lib->unload();
}

void NativeDllCodec::reset()
{
    m_decodedFrames = 0;
    m_crcErrors = 0;
    m_droppedFrames = 0;
    if (m_plugin && m_handle && m_plugin->reset)
        m_plugin->reset(m_handle);
}

void NativeDllCodec::feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink)
{
    if (!m_plugin || !m_handle || chunk.isEmpty())
        return;
    m_activeSink = &sink;
    m_plugin->feed(m_handle,
                   reinterpret_cast<const uint8_t *>(chunk.constData()),
                   static_cast<size_t>(chunk.size()),
                   hostNowSec);
    m_activeSink = nullptr;
}

QByteArray NativeDllCodec::encodeCommand(uint16_t cmdId, double value, bool *supported)
{
    if (!m_plugin || !m_handle || !m_plugin->encode_command) {
        if (supported) *supported = false;
        return {};
    }
    QByteArray out(256, '\0');
    const int32_t written = m_plugin->encode_command(
        m_handle, cmdId, value, reinterpret_cast<uint8_t *>(out.data()), static_cast<size_t>(out.size()));
    if (written < 0) {
        if (supported) *supported = false;
        return {};
    }
    if (supported) *supported = true;
    out.resize(written);
    return out;
}

void NativeDllCodec::cbConfigureSchemaJson(void *hostCtx, uint8_t streamId, const char *jsonUtf8)
{
    auto *self = static_cast<NativeDllCodec *>(hostCtx);
    if (!self || !self->m_activeSink || !jsonUtf8)
        return;
    ScopeStreamSchema schema;
    if (parseScopeSchemaJson(streamId, QByteArray(jsonUtf8), &schema))
        self->m_activeSink->configureStream(schema);
}

void NativeDllCodec::cbPushBatch(void *hostCtx, uint8_t streamId,
                                 const double *timestampsSec, const double *valuesRowMajor,
                                 uint32_t frameCount, uint16_t channelCount)
{
    auto *self = static_cast<NativeDllCodec *>(hostCtx);
    if (!self || !self->m_activeSink || !timestampsSec || !valuesRowMajor || frameCount == 0 || channelCount == 0)
        return;

    ScopeSampleBatch batch;
    batch.streamId = streamId;
    batch.frameCount = frameCount;
    batch.channelCount = channelCount;
    batch.timestampsSec.resize(static_cast<int>(frameCount));
    std::memcpy(batch.timestampsSec.data(), timestampsSec, sizeof(double) * frameCount);

    const size_t totalVals = static_cast<size_t>(frameCount) * static_cast<size_t>(channelCount);
    batch.values.resize(static_cast<int>(totalVals));
    std::memcpy(batch.values.data(), valuesRowMajor, sizeof(double) * totalVals);

    self->m_decodedFrames += frameCount;
    self->m_activeSink->pushBatch(std::move(batch));
}

void NativeDllCodec::cbPushMarker(void *hostCtx, double timestampSec, uint8_t level, const char *labelUtf8)
{
    auto *self = static_cast<NativeDllCodec *>(hostCtx);
    if (!self || !self->m_activeSink)
        return;
    ScopeEventMarker m;
    m.timestampSec = timestampSec;
    m.level = qMin<uint8_t>(level, 2u);
    m.label = labelUtf8 ? QString::fromUtf8(labelUtf8) : QString();
    self->m_activeSink->pushMarker(m);
}

void NativeDllCodec::cbReportError(void *hostCtx, uint32_t crcErrors, uint32_t droppedFrames)
{
    auto *self = static_cast<NativeDllCodec *>(hostCtx);
    if (!self || !self->m_activeSink)
        return;
    if (crcErrors > 0) {
        self->m_crcErrors += crcErrors;
        self->m_activeSink->reportCrcError(crcErrors);
    }
    if (droppedFrames > 0) {
        self->m_droppedFrames += droppedFrames;
        self->m_activeSink->reportDrop(0, droppedFrames);
    }
}
