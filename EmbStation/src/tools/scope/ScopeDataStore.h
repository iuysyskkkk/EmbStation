#ifndef SCOPEDATASTORE_H
#define SCOPEDATASTORE_H

#include "ScopeTypes.h"
#include "TelemetryProtocol.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

struct ScopeGroup {
    int id = 1;
    QString name;
    ScopeGroupKind kind = ScopeGroupKind::AnalogPlot;
    bool autoY = true;
    double yMin = -10.0;
    double yMax = 10.0;
    bool collapsed = false;
};

struct ScopeChannel {
    int index = 0;
    uint8_t streamId = 0;
    int localIndex = 0;
    ScopeChannelKind kind = ScopeChannelKind::Analog;
    QString name;
    QString unit;
    QColor color;
    int groupId = 1;
    bool visible = true;
    double scale = 1.0;
    double offset = 0.0;
    double latestValue = 0.0;
    bool userCustomizedName = false;
    bool userCustomizedGroup = false;
    bool userCustomizedColor = false;
    bool userCustomizedScaleOffset = false;
    QHash<int, QString> stateMap;
    QVector<double> buffer; // Circular buffer aligned to its owning ScopeStreamBuffer
};

struct ScopeStreamBuffer {
    uint8_t streamId = 0;
    QString name;
    bool isEventMode = false;
    double sampleRateHz = 0.0;
    int capacity = 4096;
    int head = 0;
    int count = 0;
    QVector<double> timestamps;
    QVector<int> channelIndices; // localIndex -> global index in m_channels
};

struct ScopeCommand {
    QString name;
    QString commandTemplate; // Supports {val} placeholder when hasParam == true
    bool asHex = false;
    bool hasParam = false;
    double value = 0.0;
    double minVal = 0.0;
    double maxVal = 100.0;
    double step = 1.0;
    int decimals = 1;
};

class ScopeDataStore : public QObject, public IScopeDataSink
{
    Q_OBJECT
public:
    explicit ScopeDataStore(QObject *parent = nullptr);

    // ── IScopeDataSink implementation (standard plotting ingestion interface) ──
    void configureStream(const ScopeStreamSchema &schema) override;
    void pushBatch(ScopeSampleBatch &&batch) override;
    void pushMarker(const ScopeEventMarker &marker) override;
    void reportDrop(uint8_t streamId, uint32_t droppedFrames) override;
    void reportCrcError(uint32_t count) override;

    // Convenience helper for single-stream legacy samples (routes to stream 0)
    void appendSamples(const QVector<TelemetrySample> &samples);
    void clearData();
    void resetAll();

    // ── Multi-stream query API ────────────────────────────────────────────────
    int streamCount() const { return m_streams.size(); }
    QList<uint8_t> streamIds() const { return m_streams.keys(); }
    const ScopeStreamBuffer *stream(uint8_t streamId) const;

    int totalSampleCount() const;
    int streamSampleCount(uint8_t streamId) const;
    double streamTimestampAt(uint8_t streamId, int logicalIndex) const;
    int streamFindIndexForTimestamp(uint8_t streamId, double t) const;      // First idx with ts >= t
    int streamFindHoldIndexForTimestamp(uint8_t streamId, double t) const;  // Last idx with ts <= t

    double channelValueAt(int channelIndex, int logicalIndex) const;
    double channelTimestampAt(int channelIndex, int logicalIndex) const;
    QString formatChannelValue(int channelIndex, double val) const;
    QString channelLatestFormatted(int channelIndex) const;
    QString channelFormattedAtTime(int channelIndex, double tSec) const;

    // Primary-stream convenience accessors (defaults to stream 0 or first available stream)
    int capacity() const { return m_maxCapacity; }
    int sampleCount() const;
    double timestampAt(int logicalIndex) const;
    double valueAt(int channelIndex, int logicalIndex) const { return channelValueAt(channelIndex, logicalIndex); }
    int findIndexForTimestamp(double t) const;
    bool hasAnySamples() const { return m_hasLatestTime; }
    double earliestTimeSec() const;
    double latestTimeSec() const { return m_latestTimeSec; }

    // Markers & Telemetry diagnostics
    const QVector<ScopeEventMarker> &markers() const { return m_markers; }
    int markerCount() const { return m_markers.size(); }
    quint64 droppedFrames() const { return m_droppedFrames; }
    quint64 crcErrors() const { return m_crcErrors; }

    // ── Channels & Groups ─────────────────────────────────────────────────────
    const QVector<ScopeGroup> &groups() const { return m_groups; }
    const QVector<ScopeChannel> &channels() const { return m_channels; }
    const QVector<ScopeCommand> &commands() const { return m_commands; }

    int groupIndexById(int groupId) const;
    int findGroupByName(const QString &name) const;
    int addGroup(const QString &name = QString(), ScopeGroupKind kind = ScopeGroupKind::AnalogPlot);
    bool renameGroup(int groupId, const QString &name);
    bool removeGroup(int groupId); // Moves any channels in this group to the first remaining group
    bool moveGroup(int sourceGroupId, int targetGroupId);
    void setGroupKind(int groupId, ScopeGroupKind kind);
    void setGroupAutoY(int groupId, bool autoY);
    void setGroupYRange(int groupId, double yMin, double yMax);
    void setGroupCollapsed(int groupId, bool collapsed);
    void soloGroup(int groupId);

    void moveChannelToGroup(int channelIndex, int targetGroupId);
    void setChannelVisible(int channelIndex, bool visible);
    void soloGroupChannel(int groupId, int channelIndex);
    void setAllChannelsVisible(bool visible, const QString &nameFilter = QString());
    void setChannelName(int channelIndex, const QString &name);
    void setChannelColor(int channelIndex, const QString &hexColor);
    void setChannelScaleOffset(int channelIndex, double scale, double offset);

    // Custom commands
    void addCommand(const ScopeCommand &cmd);
    void updateCommand(int index, const ScopeCommand &cmd);
    void setCommandValue(int index, double value);
    void removeCommand(int index);
    void loadDefaultMotorCommands();

    // Shared X-axis & Crosshair state
    bool followLive() const { return m_followLive; }
    void setFollowLive(bool follow);
    double xMin() const { return m_xMin; }
    double xMax() const { return m_xMax; }
    double xWindowSec() const { return m_xMax - m_xMin; }
    void setXRange(double xMin, double xMax);
    void zoomXAt(double anchorX, double factor);
    void panX(double deltaSec);
    void resetAllAxes();

    bool crosshairActive() const { return m_crosshairActive; }
    double crosshairX() const { return m_crosshairX; }
    void setCrosshair(bool active, double xSec);

    bool anchorActive() const { return m_anchorActive; }
    double anchorX() const { return m_anchorX; }
    void setAnchor(bool active, double xSec);
    void clearAnchor() { setAnchor(false, 0.0); }

    bool hasPlaybackLimit() const { return m_playbackLimitActive; }
    double playbackLimitSec() const { return m_playbackLimitSec; }
    void setPlaybackLimit(bool active, double limitSec = 0.0);

    // Smart auto-grouping presets
    void applySmartMotorGrouping();
    void autoGroupByValueRange();
    int createGroupWithChannel(int channelIndex, const QString &name = QString());

    // Profile JSON serialization (entire setup: groups, channels, commands, transport metadata)
    QJsonObject toProfileJson(const QVariantMap &transportMeta) const;
    bool loadProfileJson(const QJsonObject &root, QVariantMap *outTransportMeta, QString *errorOut);

    struct CaptureSnapshot {
        QVector<ScopeGroup> groups;
        QVector<ScopeChannel> channels;
        QHash<uint8_t, ScopeStreamBuffer> streams;
        QVector<ScopeEventMarker> markers;
    };

    // Lossless multi-stream capture archive (.embcap) + CSV export/import for offline replay
    CaptureSnapshot takeCaptureSnapshot() const;
    static QByteArray buildCaptureArchiveFromSnapshot(const CaptureSnapshot &snap);
    static QByteArray buildCsvExportFromSnapshot(const CaptureSnapshot &snap);
    QByteArray buildCaptureArchive() const;
    bool loadCaptureArchive(const QByteArray &rawBytes, QString *errorOut = nullptr);
    QByteArray buildCsvExport() const;
    bool loadCsvCapture(const QByteArray &csvBytes, QString *errorOut = nullptr);

    static QColor defaultColorForChannel(int index);

signals:
    void dataUpdated();
    void structureChanged();
    void axesChanged();
    void crosshairChanged();
    void commandsChanged();
    void markersChanged();

private:
    ScopeStreamBuffer &ensureStream(uint8_t streamId);
    void growStreamBuffer(ScopeStreamBuffer &sb, int minRequiredCapacity);
    void ensureStreamChannels(uint8_t streamId, int count, const QStringList &names);
    int resolveOrCreateGroup(const QString &groupName, ScopeGroupKind preferredKind);
    int physicalIndex(const ScopeStreamBuffer &sb, int logicalIndex) const;
    uint8_t primaryStreamId() const;

    int m_initialCapacity = 4096;
    int m_maxCapacity = 250000;
    QHash<uint8_t, ScopeStreamBuffer> m_streams;

    int m_nextGroupId = 1;
    QVector<ScopeGroup> m_groups;
    QVector<ScopeChannel> m_channels;
    QVector<ScopeCommand> m_commands;
    QVector<ScopeEventMarker> m_markers;

    bool m_hasLatestTime = false;
    double m_latestTimeSec = 0.0;
    quint64 m_droppedFrames = 0;
    quint64 m_crcErrors = 0;

    bool m_followLive = true;
    double m_xMin = 0.0;
    double m_xMax = 10.0;

    bool m_crosshairActive = false;
    double m_crosshairX = 0.0;
    bool m_anchorActive = false;
    double m_anchorX = 0.0;

    bool m_playbackLimitActive = false;
    double m_playbackLimitSec = 0.0;
};

#endif // SCOPEDATASTORE_H
