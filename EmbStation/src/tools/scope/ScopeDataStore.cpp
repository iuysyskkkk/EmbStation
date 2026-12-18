#include "ScopeDataStore.h"

#include <QJsonArray>
#include <QStringList>
#include <algorithm>
#include <cmath>

ScopeDataStore::ScopeDataStore(QObject *parent)
    : QObject(parent)
{
    m_timestamps.fill(0.0, m_capacity);
    addGroup(QStringLiteral("Group 1"));
    loadDefaultMotorCommands();
}

QColor ScopeDataStore::defaultColorForChannel(int index)
{
    static const char *kPalette[] = {
        "#0071E3", // Apple Blue
        "#30D158", // Apple Green
        "#FF9F0A", // Apple Amber
        "#FF453A", // Apple Red
        "#BF5AF2", // Apple Purple
        "#64D2FF", // Apple Cyan
        "#FF375F", // Apple Pink
        "#FFD60A", // Apple Yellow
        "#5E5CE6", // Apple Indigo
        "#AC8E68"  // Apple Warm Gray
    };
    constexpr int n = static_cast<int>(sizeof(kPalette) / sizeof(kPalette[0]));
    return QColor(QString::fromLatin1(kPalette[qMax(0, index) % n]));
}

inline int ScopeDataStore::physicalIndex(int logicalIndex) const
{
    const int start = (m_head - m_count + m_capacity) % m_capacity;
    return (start + logicalIndex) % m_capacity;
}

double ScopeDataStore::timestampAt(int logicalIndex) const
{
    if (logicalIndex < 0 || logicalIndex >= m_count)
        return 0.0;
    return m_timestamps.at(physicalIndex(logicalIndex));
}

double ScopeDataStore::valueAt(int channelIndex, int logicalIndex) const
{
    if (channelIndex < 0 || channelIndex >= m_channels.size() || logicalIndex < 0 || logicalIndex >= m_count)
        return 0.0;
    const ScopeChannel &ch = m_channels.at(channelIndex);
    return ch.buffer.at(physicalIndex(logicalIndex)) * ch.scale + ch.offset;
}

int ScopeDataStore::findIndexForTimestamp(double t) const
{
    if (m_count == 0)
        return -1;
    int lo = 0;
    int hi = m_count - 1;
    while (lo < hi) {
        const int mid = lo + (hi - lo) / 2;
        if (timestampAt(mid) < t)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

void ScopeDataStore::ensureChannelCount(int count, const QStringList &names)
{
    const int capped = qBound(0, count, 32);
    bool changed = false;
    const int defaultGroupId = m_groups.isEmpty() ? addGroup(QStringLiteral("Group 1")) : m_groups.first().id;

    while (m_channels.size() < capped) {
        const int idx = m_channels.size();
        ScopeChannel ch;
        ch.index = idx;
        ch.name = (idx < names.size() && !names.at(idx).isEmpty())
                      ? names.at(idx)
                      : QStringLiteral("CH%1").arg(idx);
        ch.color = defaultColorForChannel(idx);
        ch.groupId = defaultGroupId;
        ch.buffer.fill(0.0, m_capacity);
        m_channels.push_back(std::move(ch));
        changed = true;
    }

    // Auto-name default "CHx" channels if protocol starts providing named labels
    for (int i = 0; i < qMin(names.size(), m_channels.size()); ++i) {
        const QString &incoming = names.at(i);
        if (!incoming.isEmpty() && m_channels[i].name == QStringLiteral("CH%1").arg(i)) {
            m_channels[i].name = incoming;
            changed = true;
        }
    }

    if (changed)
        emit structureChanged();
}

void ScopeDataStore::appendSamples(const QVector<TelemetrySample> &samples)
{
    if (samples.isEmpty())
        return;

    for (const TelemetrySample &s : samples) {
        if (s.values.isEmpty())
            continue;
        ensureChannelCount(s.values.size(), s.channelNames);

        m_timestamps[m_head] = s.timestampSec;
        for (int c = 0; c < m_channels.size(); ++c) {
            const double raw = (c < s.values.size()) ? s.values.at(c) : m_channels[c].latestValue;
            m_channels[c].buffer[m_head] = raw;
            m_channels[c].latestValue = raw;
        }
        m_head = (m_head + 1) % m_capacity;
        if (m_count < m_capacity)
            ++m_count;
    }

    if (m_followLive && m_count > 0) {
        const double latestT = timestampAt(m_count - 1);
        const double win = qMax(0.02, m_xMax - m_xMin);
        m_xMax = latestT;
        m_xMin = latestT - win;
    }

    emit dataUpdated();
}

void ScopeDataStore::clearData()
{
    m_head = 0;
    m_count = 0;
    m_timestamps.fill(0.0, m_capacity);
    for (ScopeChannel &ch : m_channels) {
        ch.buffer.fill(0.0, m_capacity);
        ch.latestValue = 0.0;
    }
    const double win = qMax(0.5, m_xMax - m_xMin);
    m_xMin = 0.0;
    m_xMax = win;
    m_followLive = true;
    emit dataUpdated();
    emit axesChanged();
}

int ScopeDataStore::groupIndexById(int groupId) const
{
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups.at(i).id == groupId)
            return i;
    }
    return -1;
}

int ScopeDataStore::addGroup(const QString &name)
{
    ScopeGroup g;
    g.id = m_nextGroupId++;
    g.name = name.trimmed().isEmpty() ? QStringLiteral("Group %1").arg(g.id) : name.trimmed();
    m_groups.push_back(std::move(g));
    emit structureChanged();
    return m_groups.last().id;
}

bool ScopeDataStore::renameGroup(int groupId, const QString &name)
{
    const int idx = groupIndexById(groupId);
    const QString cleaned = name.trimmed();
    if (idx < 0 || cleaned.isEmpty() || m_groups[idx].name == cleaned)
        return false;
    m_groups[idx].name = cleaned;
    emit structureChanged();
    return true;
}

bool ScopeDataStore::removeGroup(int groupId)
{
    if (m_groups.size() <= 1)
        return false; // Always keep at least one plot group
    const int idx = groupIndexById(groupId);
    if (idx < 0)
        return false;

    m_groups.removeAt(idx);
    const int fallbackId = m_groups.first().id;
    for (ScopeChannel &ch : m_channels) {
        if (ch.groupId == groupId)
            ch.groupId = fallbackId;
    }
    emit structureChanged();
    return true;
}

void ScopeDataStore::setGroupAutoY(int groupId, bool autoY)
{
    const int idx = groupIndexById(groupId);
    if (idx < 0 || m_groups[idx].autoY == autoY)
        return;
    m_groups[idx].autoY = autoY;
    emit axesChanged();
    emit structureChanged();
}

void ScopeDataStore::setGroupYRange(int groupId, double yMin, double yMax)
{
    const int idx = groupIndexById(groupId);
    if (idx < 0 || !std::isfinite(yMin) || !std::isfinite(yMax))
        return;
    if (yMax - yMin < 1e-6)
        return;
    m_groups[idx].autoY = false;
    m_groups[idx].yMin = yMin;
    m_groups[idx].yMax = yMax;
    emit axesChanged();
}

void ScopeDataStore::setGroupCollapsed(int groupId, bool collapsed)
{
    const int idx = groupIndexById(groupId);
    if (idx < 0 || m_groups[idx].collapsed == collapsed)
        return;
    m_groups[idx].collapsed = collapsed;
    emit structureChanged();
}

void ScopeDataStore::moveChannelToGroup(int channelIndex, int targetGroupId)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return;
    if (groupIndexById(targetGroupId) < 0)
        return;
    if (m_channels[channelIndex].groupId == targetGroupId)
        return;
    m_channels[channelIndex].groupId = targetGroupId;
    // Re-enable autoY on target group if it was untouched so user immediately sees the newly dropped curve
    const int gIdx = groupIndexById(targetGroupId);
    if (gIdx >= 0 && m_groups[gIdx].autoY)
        emit axesChanged();
    emit structureChanged();
}

void ScopeDataStore::setChannelVisible(int channelIndex, bool visible)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size() || m_channels[channelIndex].visible == visible)
        return;
    m_channels[channelIndex].visible = visible;
    emit structureChanged();
    emit dataUpdated();
}

void ScopeDataStore::setChannelName(int channelIndex, const QString &name)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return;
    const QString cleaned = name.trimmed();
    if (cleaned.isEmpty() || m_channels[channelIndex].name == cleaned)
        return;
    m_channels[channelIndex].name = cleaned;
    emit structureChanged();
}

void ScopeDataStore::setChannelColor(int channelIndex, const QString &hexColor)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return;
    const QColor c(hexColor);
    if (!c.isValid())
        return;
    m_channels[channelIndex].color = c;
    emit structureChanged();
    emit dataUpdated();
}

void ScopeDataStore::setChannelScaleOffset(int channelIndex, double scale, double offset)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return;
    if (!std::isfinite(scale) || !std::isfinite(offset) || std::abs(scale) < 1e-12)
        return;
    m_channels[channelIndex].scale = scale;
    m_channels[channelIndex].offset = offset;
    emit structureChanged();
    emit dataUpdated();
}

void ScopeDataStore::addCommand(const ScopeCommand &cmd)
{
    m_commands.push_back(cmd);
    emit commandsChanged();
}

void ScopeDataStore::updateCommand(int index, const ScopeCommand &cmd)
{
    if (index < 0 || index >= m_commands.size())
        return;
    m_commands[index] = cmd;
    emit commandsChanged();
}

void ScopeDataStore::setCommandValue(int index, double value)
{
    if (index < 0 || index >= m_commands.size())
        return;
    const double clamped = qBound(m_commands[index].minVal, value, m_commands[index].maxVal);
    if (qFuzzyCompare(m_commands[index].value, clamped))
        return;
    m_commands[index].value = clamped;
    emit commandsChanged();
}

void ScopeDataStore::removeCommand(int index)
{
    if (index < 0 || index >= m_commands.size())
        return;
    m_commands.removeAt(index);
    emit commandsChanged();
}

void ScopeDataStore::loadDefaultMotorCommands()
{
    m_commands.clear();
    m_commands.push_back({ QStringLiteral("Target Speed (RPM)"), QStringLiteral("SPEED={val}\n"), false, true, 1500.0, -4000.0, 4000.0, 100.0, 0 });
    m_commands.push_back({ QStringLiteral("Speed Loop Kp"), QStringLiteral("KP={val}\n"), false, true, 0.08, 0.01, 0.50, 0.01, 3 });
    m_commands.push_back({ QStringLiteral("Load Torque (Nm)"), QStringLiteral("LOAD={val}\n"), false, true, 1.2, 0.0, 6.0, 0.2, 2 });
    m_commands.push_back({ QStringLiteral("Motor STOP"), QStringLiteral("STOP\n"), false, false, 0.0, 0.0, 0.0, 1.0, 0 });
    emit commandsChanged();
}

void ScopeDataStore::setFollowLive(bool follow)
{
    if (m_followLive == follow)
        return;
    m_followLive = follow;
    if (m_followLive && m_count > 0) {
        const double latestT = timestampAt(m_count - 1);
        const double win = qMax(0.02, m_xMax - m_xMin);
        m_xMax = latestT;
        m_xMin = latestT - win;
    }
    emit axesChanged();
}

void ScopeDataStore::setXRange(double xMin, double xMax)
{
    if (!std::isfinite(xMin) || !std::isfinite(xMax) || xMax - xMin < 0.01)
        return;
    m_xMin = xMin;
    m_xMax = xMax;
    emit axesChanged();
}

void ScopeDataStore::zoomXAt(double anchorX, double factor)
{
    const double curSpan = qMax(0.01, m_xMax - m_xMin);
    const double newSpan = qBound(0.02, curSpan * factor, 3600.0);
    if (m_followLive && m_count > 0) {
        // Keep right edge pinned to live data while zooming X window
        const double latestT = timestampAt(m_count - 1);
        m_xMax = latestT;
        m_xMin = latestT - newSpan;
    } else {
        const double ratio = qBound(0.0, (anchorX - m_xMin) / curSpan, 1.0);
        m_xMin = anchorX - ratio * newSpan;
        m_xMax = m_xMin + newSpan;
    }
    emit axesChanged();
}

void ScopeDataStore::panX(double deltaSec)
{
    if (!std::isfinite(deltaSec))
        return;
    m_followLive = false;
    m_xMin += deltaSec;
    m_xMax += deltaSec;
    emit axesChanged();
}

void ScopeDataStore::resetAllAxes()
{
    m_followLive = true;
    const double win = 10.0;
    if (m_count > 0) {
        const double latestT = timestampAt(m_count - 1);
        m_xMax = latestT;
        m_xMin = latestT - win;
    } else {
        m_xMin = 0.0;
        m_xMax = win;
    }
    for (ScopeGroup &g : m_groups)
        g.autoY = true;
    emit axesChanged();
    emit structureChanged();
}

void ScopeDataStore::setCrosshair(bool active, double xSec)
{
    if (m_crosshairActive == active && (!active || qFuzzyCompare(m_crosshairX, xSec)))
        return;
    m_crosshairActive = active;
    m_crosshairX = xSec;
    emit crosshairChanged();
}

void ScopeDataStore::applySmartMotorGrouping()
{
    // Convenient one-click grouping for 6-channel Motor FOC demo (Current / Speed / Bus&Temp)
    m_groups.clear();
    m_nextGroupId = 1;
    const int gCur = addGroup(QStringLiteral("Current (A)"));
    const int gSpd = addGroup(QStringLiteral("Speed (RPM)"));
    const int gAux = addGroup(QStringLiteral("Bus (V) & Temp (°C)"));

    for (int i = 0; i < m_channels.size(); ++i) {
        if (i == 0 || i == 1) m_channels[i].groupId = gCur;
        else if (i == 2 || i == 3) m_channels[i].groupId = gSpd;
        else m_channels[i].groupId = gAux;
    }
    emit structureChanged();
    emit axesChanged();
}

QJsonObject ScopeDataStore::toProfileJson(const QVariantMap &transportMeta) const
{
    QJsonObject root;
    root.insert(QStringLiteral("schema"), QStringLiteral("embstation.wavescope.v1"));
    root.insert(QStringLiteral("xWindowSec"), xWindowSec());
    root.insert(QStringLiteral("transport"), QJsonObject::fromVariantMap(transportMeta));

    QJsonArray groupsArr;
    for (const ScopeGroup &g : m_groups) {
        QJsonObject go;
        go.insert(QStringLiteral("id"), g.id);
        go.insert(QStringLiteral("name"), g.name);
        go.insert(QStringLiteral("autoY"), g.autoY);
        go.insert(QStringLiteral("yMin"), g.yMin);
        go.insert(QStringLiteral("yMax"), g.yMax);
        go.insert(QStringLiteral("collapsed"), g.collapsed);
        groupsArr.append(go);
    }
    root.insert(QStringLiteral("groups"), groupsArr);

    QJsonArray chArr;
    for (const ScopeChannel &ch : m_channels) {
        QJsonObject co;
        co.insert(QStringLiteral("index"), ch.index);
        co.insert(QStringLiteral("name"), ch.name);
        co.insert(QStringLiteral("color"), ch.color.name(QColor::HexRgb));
        co.insert(QStringLiteral("groupId"), ch.groupId);
        co.insert(QStringLiteral("visible"), ch.visible);
        co.insert(QStringLiteral("scale"), ch.scale);
        co.insert(QStringLiteral("offset"), ch.offset);
        chArr.append(co);
    }
    root.insert(QStringLiteral("channels"), chArr);

    QJsonArray cmdArr;
    for (const ScopeCommand &cmd : m_commands) {
        QJsonObject mo;
        mo.insert(QStringLiteral("name"), cmd.name);
        mo.insert(QStringLiteral("template"), cmd.commandTemplate);
        mo.insert(QStringLiteral("asHex"), cmd.asHex);
        mo.insert(QStringLiteral("hasParam"), cmd.hasParam);
        mo.insert(QStringLiteral("value"), cmd.value);
        mo.insert(QStringLiteral("minVal"), cmd.minVal);
        mo.insert(QStringLiteral("maxVal"), cmd.maxVal);
        mo.insert(QStringLiteral("step"), cmd.step);
        mo.insert(QStringLiteral("decimals"), cmd.decimals);
        cmdArr.append(mo);
    }
    root.insert(QStringLiteral("commands"), cmdArr);

    return root;
}

bool ScopeDataStore::loadProfileJson(const QJsonObject &root, QVariantMap *outTransportMeta, QString *errorOut)
{
    if (!root.contains(QStringLiteral("groups")) && !root.contains(QStringLiteral("channels")) && !root.contains(QStringLiteral("commands"))) {
        if (errorOut) *errorOut = QStringLiteral("Invalid WaveScope profile JSON");
        return false;
    }

    if (outTransportMeta && root.value(QStringLiteral("transport")).isObject())
        *outTransportMeta = root.value(QStringLiteral("transport")).toObject().toVariantMap();

    const double winSec = root.value(QStringLiteral("xWindowSec")).toDouble(10.0);
    if (winSec >= 0.02 && winSec <= 3600.0) {
        m_xMin = m_xMax - winSec;
    }

    // Load groups
    const QJsonArray groupsArr = root.value(QStringLiteral("groups")).toArray();
    if (!groupsArr.isEmpty()) {
        m_groups.clear();
        int maxId = 0;
        for (const QJsonValue &gv : groupsArr) {
            const QJsonObject go = gv.toObject();
            ScopeGroup g;
            g.id = qMax(1, go.value(QStringLiteral("id")).toInt(maxId + 1));
            maxId = qMax(maxId, g.id);
            g.name = go.value(QStringLiteral("name")).toString(QStringLiteral("Group %1").arg(g.id));
            g.autoY = go.value(QStringLiteral("autoY")).toBool(true);
            g.yMin = go.value(QStringLiteral("yMin")).toDouble(-10.0);
            g.yMax = go.value(QStringLiteral("yMax")).toDouble(10.0);
            g.collapsed = go.value(QStringLiteral("collapsed")).toBool(false);
            m_groups.push_back(g);
        }
        m_nextGroupId = maxId + 1;
    }
    if (m_groups.isEmpty())
        addGroup(QStringLiteral("Group 1"));

    // Load channel metadata (preserve existing buffers if counts match, or pre-create slots)
    const QJsonArray chArr = root.value(QStringLiteral("channels")).toArray();
    if (!chArr.isEmpty()) {
        int maxIdx = -1;
        for (const QJsonValue &cv : chArr)
            maxIdx = qMax(maxIdx, cv.toObject().value(QStringLiteral("index")).toInt(-1));
        if (maxIdx >= 0)
            ensureChannelCount(maxIdx + 1, {});

        const int fallbackGroupId = m_groups.first().id;
        for (const QJsonValue &cv : chArr) {
            const QJsonObject co = cv.toObject();
            const int idx = co.value(QStringLiteral("index")).toInt(-1);
            if (idx < 0 || idx >= m_channels.size())
                continue;
            ScopeChannel &ch = m_channels[idx];
            ch.name = co.value(QStringLiteral("name")).toString(ch.name);
            const QColor c(co.value(QStringLiteral("color")).toString());
            if (c.isValid()) ch.color = c;
            const int gid = co.value(QStringLiteral("groupId")).toInt(fallbackGroupId);
            ch.groupId = (groupIndexById(gid) >= 0) ? gid : fallbackGroupId;
            ch.visible = co.value(QStringLiteral("visible")).toBool(true);
            ch.scale = co.value(QStringLiteral("scale")).toDouble(1.0);
            ch.offset = co.value(QStringLiteral("offset")).toDouble(0.0);
        }
    }

    // Load commands
    if (root.contains(QStringLiteral("commands"))) {
        m_commands.clear();
        const QJsonArray cmdArr = root.value(QStringLiteral("commands")).toArray();
        for (const QJsonValue &mv : cmdArr) {
            const QJsonObject mo = mv.toObject();
            ScopeCommand cmd;
            cmd.name = mo.value(QStringLiteral("name")).toString(QStringLiteral("Cmd"));
            cmd.commandTemplate = mo.value(QStringLiteral("template")).toString();
            cmd.asHex = mo.value(QStringLiteral("asHex")).toBool(false);
            cmd.hasParam = mo.value(QStringLiteral("hasParam")).toBool(false);
            cmd.value = mo.value(QStringLiteral("value")).toDouble(0.0);
            cmd.minVal = mo.value(QStringLiteral("minVal")).toDouble(0.0);
            cmd.maxVal = mo.value(QStringLiteral("maxVal")).toDouble(100.0);
            cmd.step = qMax(1e-6, mo.value(QStringLiteral("step")).toDouble(1.0));
            cmd.decimals = qBound(0, mo.value(QStringLiteral("decimals")).toInt(1), 6);
            m_commands.push_back(cmd);
        }
        emit commandsChanged();
    }

    emit structureChanged();
    emit axesChanged();
    emit dataUpdated();
    return true;
}

QByteArray ScopeDataStore::buildCsvExport() const
{
    QStringList lines;
    QStringList header;
    header << QStringLiteral("Time_s");
    for (const ScopeChannel &ch : m_channels)
        header << ch.name;
    lines << header.join(QLatin1Char(','));

    for (int i = 0; i < m_count; ++i) {
        QStringList row;
        row << QString::number(timestampAt(i), 'f', 6);
        for (int c = 0; c < m_channels.size(); ++c)
            row << QString::number(valueAt(c, i), 'g', 7);
        lines << row.join(QLatin1Char(','));
    }
    return lines.join(QLatin1Char('\n')).toUtf8();
}
