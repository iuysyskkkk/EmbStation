#ifndef TELEMETRYPROTOCOL_H
#define TELEMETRYPROTOCOL_H

#include "ScopeTypes.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>
#include <memory>

// Lightweight single-sample struct retained for convenience & CSV/Text interop
struct TelemetrySample {
    double timestampSec = 0.0;
    QVector<double> values;
    QStringList channelNames;
};

// ── EmbPlot Unified Binary Protocol Constants (V4, no v1 backward compat) ──
namespace EmbPlotProto {
constexpr uint8_t  kMagicByte0 = 0xAAu;
constexpr uint8_t  kMagicByte1 = 0x55u;
constexpr uint16_t kMagicLE    = 0x55AAu;
constexpr int      kHeaderSize = 8;
constexpr int      kMaxPayloadSize = 65535;

enum MsgType : uint8_t {
    MsgSync        = 0x00,
    MsgDataUniform = 0x01,
    MsgDataMixed   = 0x02,
    MsgSchema      = 0x03,
    MsgMarker      = 0x04,
    MsgCmd         = 0x05,
    MsgAck         = 0x06
};

enum Flags : uint8_t {
    FlagHasCrc      = 0x01,
    FlagHasTs       = 0x02,
    FlagTs64Bit     = 0x04,
    FlagPerSampleTs = 0x08
};

enum SyncAction : uint8_t {
    SyncRequestSchema = 0x01,
    SyncResetTimeBase = 0x02,
    SyncPing          = 0x03
};

int dtypeSize(EmbPlotDType dt);
EmbPlotDType parseDTypeString(const QString &s, bool *ok = nullptr);
ScopeChannelKind parseChannelKindString(const QString &s);
} // namespace EmbPlotProto

// ── 1. EmbPlot Unified Protocol Codec (Multi-Stream + Logic/State + Marker) ──
class EmbPlotCodec : public IProtocolCodec
{
public:
    EmbPlotCodec();

    QString id() const override { return QStringLiteral("embplot"); }
    QString displayName() const override { return QStringLiteral("EmbPlot (Standard)"); }
    QString specSummary() const override;

    void reset() override;
    void feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink) override;

    quint64 decodedFrames() const override { return m_decodedFrames; }
    quint64 crcErrors() const override { return m_crcErrors; }
    quint64 droppedFrames() const override { return m_droppedFrames; }

    // Reference encoders (used by unit tests, simulator, and command TX)
    static QByteArray wrapFrame(uint8_t msgType, uint8_t flags, uint16_t seq, const QByteArray &payload);
    static QByteArray encodeSync(uint8_t action, uint8_t streamId = 0xFF, uint16_t seq = 0, bool withCrc = true);
    static QByteArray encodeSchema(uint8_t streamId, const QByteArray &utf8Json, uint16_t seq = 0, bool withCrc = true);
    static QByteArray encodeUniformFloat32(uint8_t streamId,
                                           const QVector<float> &valuesRowMajor,
                                           uint8_t chCount,
                                           uint8_t sampleCount,
                                           bool hasTs = false,
                                           uint64_t t0Us = 0,
                                           uint32_t dtUs = 0,
                                           bool ts64 = false,
                                           uint16_t seq = 0,
                                           bool withCrc = true);
    static QByteArray encodeUniformInt16(uint8_t streamId,
                                         const QVector<int16_t> &valuesRowMajor,
                                         uint8_t chCount,
                                         uint8_t sampleCount,
                                         bool hasTs = false,
                                         uint64_t t0Us = 0,
                                         uint32_t dtUs = 0,
                                         uint16_t seq = 0,
                                         bool withCrc = true);
    static QByteArray encodeMixedPeriodic(uint8_t streamId,
                                          const QByteArray &recordsBytes,
                                          uint8_t sampleCount,
                                          uint16_t recordSize,
                                          bool hasTs,
                                          uint64_t t0Us,
                                          uint32_t dtUs,
                                          bool ts64 = false,
                                          uint16_t seq = 0,
                                          bool withCrc = true);
    static QByteArray encodeMixedEvent(uint8_t streamId,
                                       const QVector<uint64_t> &timestampsUs,
                                       const QVector<QByteArray> &records,
                                       uint16_t recordSize,
                                       bool ts64 = false,
                                       uint16_t seq = 0,
                                       bool withCrc = true);
    static QByteArray encodeMarker(const QString &label,
                                   uint8_t level,
                                   bool hasTs,
                                   uint64_t tsUs,
                                   bool ts64 = false,
                                   uint16_t seq = 0,
                                   bool withCrc = true);
    static QByteArray encodeCmdFloat32(uint16_t cmdId, float value, uint16_t seq = 0, bool withCrc = true);

private:
    struct StreamTimeState {
        bool initialized = false;
        uint32_t lastRaw32 = 0;
        uint64_t wrapOffset = 0;
        quint64 syntheticSampleIndex = 0;
    };

    double resolveTimestampSec(uint8_t streamId, bool hasTs, bool ts64, uint64_t rawUs, double hostNowSec);
    void handleSchemaFrame(const char *payload, int len, IScopeDataSink &sink);
    void handleUniformDataFrame(const char *payload, int len, uint8_t flags, double hostNowSec,
                                IScopeDataSink &sink, ScopeSampleBatch &pendingBatch);
    void handleMixedDataFrame(const char *payload, int len, uint8_t flags, double hostNowSec,
                              IScopeDataSink &sink, ScopeSampleBatch &pendingBatch);
    void handleMarkerFrame(const char *payload, int len, uint8_t flags, double hostNowSec, IScopeDataSink &sink);

    static double readTypedValue(const char *ptr, EmbPlotDType dt);
    static double extractChannelValue(const char *recordPtr, int recordSize, const ScopeChannelSpec &spec, bool *ok);

    QByteArray m_buffer;
    QHash<uint8_t, ScopeStreamSchema> m_schemas;
    QHash<uint8_t, StreamTimeState> m_streamTimes;
    bool m_hasGlobalBaseUs = false;
    uint64_t m_globalBaseUs = 0;
    bool m_hasGlobalLastRawUs = false;
    uint64_t m_globalLastRawUs = 0;
    bool m_hasGlobalLastRaw32 = false;
    uint32_t m_globalLastRaw32 = 0;
    uint64_t m_globalWrapOffset = 0;
    uint64_t m_epochOffsetUs = 0;
    uint64_t m_maxEmittedUs = 0;
    int m_rebootCandidateCount = 0;
    uint64_t m_rebootCandidateRawUs = 0;
    bool m_pendingRebootMarker = false;
    double m_pendingRebootMarkerSec = 0.0;

    bool m_hasLastSeq = false;
    uint16_t m_lastSeq = 0;

    quint64 m_decodedFrames = 0;
    quint64 m_crcErrors = 0;
    quint64 m_droppedFrames = 0;
};

// ── 2. Built-in CSV / Key:Value Text Codec ──────────────────────────────────
class CsvTextCodec : public IProtocolCodec
{
public:
    QString id() const override { return QStringLiteral("csv"); }
    QString displayName() const override { return QStringLiteral("CSV / Key:Val"); }
    QString specSummary() const override;

    void reset() override;
    void feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink) override;

    quint64 decodedFrames() const override { return m_decodedFrames; }
    quint64 crcErrors() const override { return 0; }
    quint64 droppedFrames() const override { return 0; }

private:
    QByteArray m_buffer;
    quint64 m_decodedFrames = 0;
};

// ── 3. Built-in JustFloat (VOFA+ Compatible) Codec ──────────────────────────
class JustFloatCodec : public IProtocolCodec
{
public:
    QString id() const override { return QStringLiteral("justfloat"); }
    QString displayName() const override { return QStringLiteral("JustFloat"); }
    QString specSummary() const override;

    void reset() override;
    void feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink) override;

    quint64 decodedFrames() const override { return m_decodedFrames; }
    quint64 crcErrors() const override { return 0; }
    quint64 droppedFrames() const override { return 0; }

    static QByteArray encodeJustFloat(const QVector<float> &values);

private:
    QByteArray m_buffer;
    quint64 m_decodedFrames = 0;
};

// ── 4. Pluggable Codec Registry ─────────────────────────────────────────────
class CodecRegistry
{
public:
    CodecRegistry();

    void registerCodec(std::shared_ptr<IProtocolCodec> codec);
    bool unregisterCodec(const QString &id);

    QStringList codecNames() const;
    QStringList codecIds() const;
    std::shared_ptr<IProtocolCodec> findById(const QString &id) const;
    std::shared_ptr<IProtocolCodec> findByName(const QString &nameOrId) const;

private:
    QVector<std::shared_ptr<IProtocolCodec>> m_codecs;
};

#endif // TELEMETRYPROTOCOL_H
