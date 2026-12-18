#ifndef SCOPEDATASTORE_H
#define SCOPEDATASTORE_H

#include "TelemetryProtocol.h"

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

struct ScopeGroup {
    int id = 1;
    QString name;
    bool autoY = true;
    double yMin = -10.0;
    double yMax = 10.0;
    bool collapsed = false;
};

struct ScopeChannel {
    int index = 0;
    QString name;
    QColor color;
    int groupId = 1;
    bool visible = true;
    double scale = 1.0;
    double offset = 0.0;
    double latestValue = 0.0;
    QVector<double> buffer; // Circular buffer matching m_timestamps capacity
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

class ScopeDataStore : public QObject
{
    Q_OBJECT
public:
    explicit ScopeDataStore(QObject *parent = nullptr);

    // Sample ingestion (fast ring-buffer append)
    void appendSamples(const QVector<TelemetrySample> &samples);
    void clearData();

    int capacity() const { return m_capacity; }
    int sampleCount() const { return m_count; }
    int sampleHead() const { return m_head; } // Oldest index = (m_head - m_count + m_capacity) % m_capacity
    double timestampAt(int logicalIndex) const;
    double valueAt(int channelIndex, int logicalIndex) const;
    int findIndexForTimestamp(double t) const;

    // Channels & Groups
    const QVector<ScopeGroup> &groups() const { return m_groups; }
    const QVector<ScopeChannel> &channels() const { return m_channels; }
    const QVector<ScopeCommand> &commands() const { return m_commands; }

    int groupIndexById(int groupId) const;
    int addGroup(const QString &name);
    bool renameGroup(int groupId, const QString &name);
    bool removeGroup(int groupId); // Moves any channels in this group to the first remaining group
    void setGroupAutoY(int groupId, bool autoY);
    void setGroupYRange(int groupId, double yMin, double yMax);
    void setGroupCollapsed(int groupId, bool collapsed);

    void moveChannelToGroup(int channelIndex, int targetGroupId);
    void setChannelVisible(int channelIndex, bool visible);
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

    // Smart auto-grouping preset for Motor FOC channels
    void applySmartMotorGrouping();

    // Profile JSON serialization (entire setup: groups, channels, commands, transport metadata)
    QJsonObject toProfileJson(const QVariantMap &transportMeta) const;
    bool loadProfileJson(const QJsonObject &root, QVariantMap *outTransportMeta, QString *errorOut);

    // CSV export of captured waveform samples
    QByteArray buildCsvExport() const;

    static QColor defaultColorForChannel(int index);

signals:
    void dataUpdated();
    void structureChanged();
    void axesChanged();
    void crosshairChanged();
    void commandsChanged();

private:
    void ensureChannelCount(int count, const QStringList &names);
    int physicalIndex(int logicalIndex) const;

    int m_capacity = 50000;
    int m_head = 0;
    int m_count = 0;
    QVector<double> m_timestamps;

    int m_nextGroupId = 1;
    QVector<ScopeGroup> m_groups;
    QVector<ScopeChannel> m_channels;
    QVector<ScopeCommand> m_commands;

    bool m_followLive = true;
    double m_xMin = 0.0;
    double m_xMax = 10.0;

    bool m_crosshairActive = false;
    double m_crosshairX = 0.0;
};

#endif // SCOPEDATASTORE_H
