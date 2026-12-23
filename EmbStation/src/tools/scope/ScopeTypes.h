#ifndef SCOPETYPES_H
#define SCOPETYPES_H

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>

enum class ScopeChannelKind : uint8_t {
    Analog = 0,
    Logic  = 1,
    State  = 2
};

enum class ScopeGroupKind : uint8_t {
    AnalogPlot  = 0,
    LogicTracks = 1
};

enum class EmbPlotDType : uint8_t {
    I8  = 0,
    U8  = 1,
    I16 = 2,
    U16 = 3,
    I32 = 4,
    U32 = 5,
    F32 = 6,
    F64 = 7
};

struct ScopeChannelSpec {
    QString name;
    QString unit;
    QString groupName;
    QColor color;
    ScopeChannelKind kind = ScopeChannelKind::Analog;
    EmbPlotDType dtype = EmbPlotDType::F32;
    int byteOffset = -1;     // Used by DATA_MIXED; -1 means sequential layout
    int bitOffset = -1;      // >= 0 extracts bitfield (raw >> bitOffset) & ((1 << bitWidth) - 1)
    int bitWidth = 1;
    double scale = 1.0;
    double offset = 0.0;
    QHash<int, QString> stateMap;
};

struct ScopeStreamSchema {
    uint8_t streamId = 0;
    QString streamName;
    bool isEventMode = false; // false = periodic, true = event (per-sample timestamp)
    double sampleRateHz = 0.0;
    QVector<ScopeChannelSpec> channels;
};

struct ScopeSampleBatch {
    uint8_t streamId = 0;
    uint32_t frameCount = 0;
    uint16_t channelCount = 0;
    QVector<double> timestampsSec; // size == frameCount
    QVector<double> values;        // size == frameCount * channelCount (row-major)
    QStringList channelNames;      // Optional inline names (e.g. from CSV Key:Val)
};

struct ScopeEventMarker {
    double timestampSec = 0.0;
    uint8_t level = 0; // 0 = Info, 1 = Warn, 2 = Fault, 3 = Drop (subtle)
    QString label;
};

class IScopeDataSink
{
public:
    virtual ~IScopeDataSink() = default;

    virtual void configureStream(const ScopeStreamSchema &schema) = 0;
    virtual void pushBatch(ScopeSampleBatch &&batch) = 0;
    virtual void pushMarker(const ScopeEventMarker &marker) = 0;
    virtual void reportDrop(uint8_t streamId, uint32_t droppedFrames) = 0;
    virtual void reportCrcError(uint32_t count) = 0;
};

class IProtocolCodec
{
public:
    virtual ~IProtocolCodec() = default;

    virtual QString id() const = 0;
    virtual QString displayName() const = 0;
    virtual QString specSummary() const = 0;

    virtual void reset() = 0;
    virtual void feed(const QByteArray &chunk, double hostNowSec, IScopeDataSink &sink) = 0;

    virtual quint64 decodedFrames() const = 0;
    virtual quint64 crcErrors() const = 0;
    virtual quint64 droppedFrames() const = 0;
};

#endif // SCOPETYPES_H
