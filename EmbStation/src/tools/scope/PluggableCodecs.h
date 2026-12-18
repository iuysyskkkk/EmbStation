#ifndef PLUGGABLECODECS_H
#define PLUGGABLECODECS_H

#include "ScopeTypes.h"
#include "TelemetryProtocol.h"
#include "plugin_c/embstation_codec_api.h"

#include <QLibrary>
#include <QString>
#include <QVector>
#include <memory>

// ── 1. Declarative JSON Binary Frame Codec (Zero-Code User Protocols) ────────
class DeclarativeJsonCodec : public IProtocolCodec
{
public:
    struct FieldSpec {
        ScopeChannelSpec spec;
        bool bigEndian = false;
    };

    enum class ChecksumType : uint8_t {
        None = 0,
        Crc16Modbus,
        Crc16Ccitt,
        Sum8,
        Xor8
    };

    static std::shared_ptr<DeclarativeJsonCodec> loadFromFile(const QString &filePath, QString *errorOut = nullptr);
    static std::shared_ptr<DeclarativeJsonCodec> loadFromJson(const QByteArray &jsonBytes,
                                                              const QString &sourcePath = QString(),
                                                              QString *errorOut = nullptr);

    QString id() const override { return m_id; }
    QString displayName() const override { return m_displayName; }
    QString specSummary() const override { return m_summary; }
    QString sourcePath() const { return m_sourcePath; }

    void reset() override;
    void feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink) override;

    quint64 decodedFrames() const override { return m_decodedFrames; }
    quint64 crcErrors() const override { return m_crcErrors; }
    quint64 droppedFrames() const override { return 0; }

private:
    bool verifyChecksum(const char *frame, int frameLen) const;
    double extractField(const char *frame, int frameLen, const FieldSpec &fs, bool *ok) const;

    QString m_id;
    QString m_displayName;
    QString m_summary;
    QString m_sourcePath;

    uint8_t m_streamId = 0;
    QByteArray m_syncBytes;
    int m_fixedFrameSize = 0;   // > 0 means fixed-length frame
    int m_lengthOffset = -1;    // >= 0 means variable-length frame
    int m_lengthSize = 1;       // 1 or 2 bytes
    bool m_lengthBigEndian = false;
    int m_lengthAdjust = 0;     // totalFrameLen = lengthFieldValue + lengthAdjust

    ChecksumType m_checksumType = ChecksumType::None;
    int m_checksumOffset = -2;  // Negative offset counts from frame end
    bool m_checksumBigEndian = false;
    int m_checksumStart = 0;
    int m_checksumEnd = -2;     // Negative offset counts from frame end

    ScopeStreamSchema m_schema;
    QVector<FieldSpec> m_fields;
    bool m_schemaEmitted = false;
    quint64 m_sampleIndex = 0;

    QByteArray m_buffer;
    quint64 m_decodedFrames = 0;
    quint64 m_crcErrors = 0;
};

// ── 2. Pure C-ABI Native DLL Codec (Zero Qt Dependency, Static-EXE Safe) ────
class NativeDllCodec : public IProtocolCodec
{
public:
    static std::shared_ptr<NativeDllCodec> loadFromFile(const QString &dllPath, QString *errorOut = nullptr);
    ~NativeDllCodec() override;

    QString id() const override { return m_id; }
    QString displayName() const override { return m_displayName; }
    QString specSummary() const override { return m_summary; }
    QString sourcePath() const { return m_dllPath; }

    void reset() override;
    void feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink) override;
    QByteArray encodeCommand(uint16_t cmdId, double value, bool *supported = nullptr);

    quint64 decodedFrames() const override { return m_decodedFrames; }
    quint64 crcErrors() const override { return m_crcErrors; }
    quint64 droppedFrames() const override { return m_droppedFrames; }

private:
    static void cbConfigureSchemaJson(void *hostCtx, uint8_t streamId, const char *jsonUtf8);
    static void cbPushBatch(void *hostCtx, uint8_t streamId,
                            const double *timestampsSec, const double *valuesRowMajor,
                            uint32_t frameCount, uint16_t channelCount);
    static void cbPushMarker(void *hostCtx, double timestampSec, uint8_t level, const char *labelUtf8);
    static void cbReportError(void *hostCtx, uint32_t crcErrors, uint32_t droppedFrames);

    QString m_id;
    QString m_displayName;
    QString m_summary;
    QString m_dllPath;

    std::unique_ptr<QLibrary> m_lib;
    const emb_codec_plugin_t *m_plugin = nullptr;
    emb_codec_handle_t m_handle = nullptr;
    emb_scope_sink_vtable_t m_vtable{};

    IScopeDataSink *m_activeSink = nullptr;
    quint64 m_decodedFrames = 0;
    quint64 m_crcErrors = 0;
    quint64 m_droppedFrames = 0;
};

// Helper to parse an EmbPlot-style JSON schema string into ScopeStreamSchema
bool parseScopeSchemaJson(uint8_t streamId, const QByteArray &jsonBytes, ScopeStreamSchema *outSchema, QString *errorOut = nullptr);

#endif // PLUGGABLECODECS_H
