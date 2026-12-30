#include "ScopeDataStore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr int kMaxMarkers = 2000;
constexpr int kMaxStreams = 16;
constexpr int kMaxTotalChannels = 128;
}

ScopeDataStore::ScopeDataStore(QObject *parent)
    : QObject(parent)
{
    addGroup(QStringLiteral("Group 1"), ScopeGroupKind::AnalogPlot);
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

inline int ScopeDataStore::physicalIndex(const ScopeStreamBuffer &sb, int logicalIndex) const
{
    const int start = (sb.head - sb.count + sb.capacity) % sb.capacity;
    return (start + logicalIndex) % sb.capacity;
}

uint8_t ScopeDataStore::primaryStreamId() const
{
    if (m_streams.contains(0))
        return 0;
    if (!m_streams.isEmpty())
        return m_streams.constBegin().key();
    return 0;
}

const ScopeStreamBuffer *ScopeDataStore::stream(uint8_t streamId) const
{
    const auto it = m_streams.constFind(streamId);
    return (it == m_streams.constEnd()) ? nullptr : &it.value();
}

ScopeStreamBuffer &ScopeDataStore::ensureStream(uint8_t streamId)
{
    auto it = m_streams.find(streamId);
    if (it != m_streams.end())
        return it.value();

    ScopeStreamBuffer sb;
    sb.streamId = streamId;
    sb.name = QStringLiteral("Stream %1").arg(streamId);
    sb.capacity = m_initialCapacity;
    sb.timestamps.fill(0.0, sb.capacity);
    return m_streams.insert(streamId, std::move(sb)).value();
}

void ScopeDataStore::growStreamBuffer(ScopeStreamBuffer &sb, int minRequiredCapacity)
{
    if (sb.capacity >= m_maxCapacity)
        return;

    int newCap = qMax(sb.capacity, m_initialCapacity);
    while (newCap < minRequiredCapacity && newCap < m_maxCapacity)
        newCap = qMin(m_maxCapacity, newCap * 2);
    if (newCap <= sb.capacity)
        return;

    const int oldCap = sb.capacity;
    const int n = sb.count;
    const int oldest = (n < oldCap) ? 0 : sb.head;

    if (oldest == 0) {
        sb.timestamps.resize(newCap);
        for (int ci : sb.channelIndices) {
            if (ci >= 0 && ci < m_channels.size())
                m_channels[ci].buffer.resize(newCap);
        }
    } else {
        auto linearize = [oldCap, n, oldest, newCap](const QVector<double> &src) {
            QVector<double> dst(newCap, 0.0);
            const int firstLen = qMin(n, oldCap - oldest);
            if (firstLen > 0)
                std::memcpy(dst.data(), src.constData() + oldest, static_cast<size_t>(firstLen) * sizeof(double));
            const int rem = n - firstLen;
            if (rem > 0)
                std::memcpy(dst.data() + firstLen, src.constData(), static_cast<size_t>(rem) * sizeof(double));
            return dst;
        };
        sb.timestamps = linearize(sb.timestamps);
        for (int ci : sb.channelIndices) {
            if (ci >= 0 && ci < m_channels.size())
                m_channels[ci].buffer = linearize(m_channels[ci].buffer);
        }
    }

    sb.capacity = newCap;
    sb.head = n % newCap;
}

int ScopeDataStore::resolveOrCreateGroup(const QString &groupName, ScopeGroupKind preferredKind)
{
    const QString trimmed = groupName.trimmed();
    if (trimmed.isEmpty()) {
        if (m_groups.isEmpty())
            return addGroup(QStringLiteral("Group 1"), preferredKind);
        return m_groups.first().id;
    }

    const int existingId = findGroupByName(trimmed);
    if (existingId >= 0)
        return existingId;

    // Reuse untouched empty default "Group 1" so schema-driven setup stays clean
    if (m_groups.size() == 1 && m_groups.first().name == QStringLiteral("Group 1")) {
        bool hasAssigned = false;
        for (const ScopeChannel &c : m_channels) {
            if (c.groupId == m_groups.first().id) {
                hasAssigned = true;
                break;
            }
        }
        if (!hasAssigned) {
            m_groups[0].name = trimmed;
            m_groups[0].kind = preferredKind;
            emit structureChanged();
            return m_groups[0].id;
        }
    }

    return addGroup(trimmed, preferredKind);
}

void ScopeDataStore::configureStream(const ScopeStreamSchema &schema)
{
    if (!m_streams.contains(schema.streamId) && m_streams.size() >= kMaxStreams)
        return;
    bool structDirty = !m_streams.contains(schema.streamId);
    ScopeStreamBuffer &sb = ensureStream(schema.streamId);
    const QString nextStreamName = schema.streamName.trimmed().isEmpty()
                                       ? QStringLiteral("Stream %1").arg(schema.streamId)
                                       : schema.streamName.trimmed();
    if (sb.name != nextStreamName) {
        sb.name = nextStreamName;
        structDirty = true;
    }
    if (sb.isEventMode != schema.isEventMode) {
        sb.isEventMode = schema.isEventMode;
        structDirty = true;
    }
    sb.sampleRateHz = schema.sampleRateHz;

    const int targetChCount = qBound(0, schema.channels.size(), 64);
    for (int localIdx = 0; localIdx < targetChCount; ++localIdx) {
        const ScopeChannelSpec &spec = schema.channels.at(localIdx);
        const ScopeGroupKind prefKind = (spec.kind == ScopeChannelKind::Analog)
                                            ? ScopeGroupKind::AnalogPlot
                                            : ScopeGroupKind::LogicTracks;

        int globalIdx = -1;
        bool isNewChannel = false;
        if (localIdx < sb.channelIndices.size()) {
            globalIdx = sb.channelIndices.at(localIdx);
        } else {
            if (m_channels.size() >= kMaxTotalChannels)
                break;
            isNewChannel = true;
            structDirty = true;
            ScopeChannel ch;
            ch.index = m_channels.size();
            ch.streamId = schema.streamId;
            ch.localIndex = localIdx;
            ch.groupId = -1;
            ch.color = spec.color.isValid() ? spec.color : defaultColorForChannel(ch.index);
            ch.buffer.fill(0.0, sb.capacity);
            globalIdx = ch.index;
            m_channels.push_back(std::move(ch));
            sb.channelIndices.push_back(globalIdx);
        }

        ScopeChannel &ch = m_channels[globalIdx];
        if (ch.kind != spec.kind) {
            ch.kind = spec.kind;
            structDirty = true;
        }
        if (isNewChannel || !ch.userCustomizedName) {
            const QString nextName = spec.name.trimmed().isEmpty()
                                         ? QStringLiteral("S%1_CH%2").arg(schema.streamId).arg(localIdx)
                                         : spec.name.trimmed();
            if (ch.name != nextName) {
                ch.name = nextName;
                structDirty = true;
            }
        }
        const QString nextUnit = spec.unit.trimmed();
        if (ch.unit != nextUnit) {
            ch.unit = nextUnit;
            structDirty = true;
        }
        if ((isNewChannel || !ch.userCustomizedColor) && spec.color.isValid() && ch.color != spec.color) {
            ch.color = spec.color;
            structDirty = true;
        }
        if (isNewChannel || !ch.userCustomizedGroup || groupIndexById(ch.groupId) < 0) {
            const int nextGid = resolveOrCreateGroup(spec.groupName, prefKind);
            if (ch.groupId != nextGid) {
                ch.groupId = nextGid;
                structDirty = true;
            }
        }
        if (isNewChannel || !ch.userCustomizedScaleOffset) {
            const double nextScale = (std::abs(spec.scale) > 1e-12 && std::isfinite(spec.scale)) ? spec.scale : 1.0;
            const double nextOffset = std::isfinite(spec.offset) ? spec.offset : 0.0;
            if (!qFuzzyCompare(ch.scale, nextScale) || !qFuzzyCompare(ch.offset, nextOffset)) {
                ch.scale = nextScale;
                ch.offset = nextOffset;
                structDirty = true;
            }
        }
        if (ch.stateMap != spec.stateMap) {
            ch.stateMap = spec.stateMap;
            structDirty = true;
        }
    }

    // If DATA arrived before SCHEMA, channels initially landed in default "Group 1" and then moved out.
    // Prune the now-empty untouched default "Group 1" so no orphan empty card remains.
    if (m_groups.size() > 1 && m_groups.first().name == QStringLiteral("Group 1")) {
        const int g0Id = m_groups.first().id;
        bool hasAny = false;
        for (const ScopeChannel &c : m_channels) {
            if (c.groupId == g0Id) {
                hasAny = true;
                break;
            }
        }
        if (!hasAny) {
            m_groups.removeFirst();
            structDirty = true;
        }
    }

    if (structDirty) {
        emit structureChanged();
        emit axesChanged();
    }
}

void ScopeDataStore::ensureStreamChannels(uint8_t streamId, int count, const QStringList &names)
{
    if (!m_streams.contains(streamId) && m_streams.size() >= kMaxStreams)
        return;
    const int capped = qBound(0, count, 64);
    ScopeStreamBuffer &sb = ensureStream(streamId);
    bool changed = false;

    const int defaultGroupId = m_groups.isEmpty()
                                   ? addGroup(QStringLiteral("Group 1"), ScopeGroupKind::AnalogPlot)
                                   : m_groups.first().id;

    while (sb.channelIndices.size() < capped && m_channels.size() < kMaxTotalChannels) {
        const int localIdx = sb.channelIndices.size();
        const int globalIdx = m_channels.size();
        ScopeChannel ch;
        ch.index = globalIdx;
        ch.streamId = streamId;
        ch.localIndex = localIdx;
        ch.kind = ScopeChannelKind::Analog;
        ch.name = (localIdx < names.size() && !names.at(localIdx).isEmpty())
                      ? names.at(localIdx)
                      : (streamId == 0 ? QStringLiteral("CH%1").arg(localIdx)
                                       : QStringLiteral("S%1_CH%2").arg(streamId).arg(localIdx));
        ch.color = defaultColorForChannel(globalIdx);
        ch.groupId = defaultGroupId;
        ch.buffer.fill(0.0, sb.capacity);
        m_channels.push_back(std::move(ch));
        sb.channelIndices.push_back(globalIdx);
        changed = true;
    }

    // Auto-name default "CHx" channels if protocol provides inline names
    for (int i = 0; i < qMin(names.size(), sb.channelIndices.size()); ++i) {
        const QString &incoming = names.at(i);
        if (incoming.isEmpty())
            continue;
        ScopeChannel &ch = m_channels[sb.channelIndices.at(i)];
        if (ch.name == QStringLiteral("CH%1").arg(i)
            || ch.name == QStringLiteral("S%1_CH%2").arg(streamId).arg(i)) {
            ch.name = incoming;
            changed = true;
        }
    }

    if (changed)
        emit structureChanged();
}

void ScopeDataStore::pushBatch(ScopeSampleBatch &&batch)
{
    if (batch.frameCount == 0 || batch.channelCount == 0)
        return;

    // Defensive guard against backward timestamp jumps (e.g. reconnecting after MCU reflash/reset
    // when codec timebase restarts at 0.0s while store still holds a prior session's latestTimeSec).
    // Clear stale waveform samples while preserving all user groups/channels/names/colors.
    if (m_hasLatestTime && !batch.timestampsSec.isEmpty()) {
        const double firstTs = batch.timestampsSec.first();
        if (firstTs + 1.0 < m_latestTimeSec) {
            clearData();
            m_hasLatestTime = true;
            m_latestTimeSec = firstTs;
            const double win = qMax(0.5, m_xMax - m_xMin);
            m_xMax = firstTs;
            m_xMin = firstTs - win;
        }
    }

    ensureStreamChannels(batch.streamId, batch.channelCount, batch.channelNames);
    ScopeStreamBuffer &sb = ensureStream(batch.streamId);
    const int chInStream = sb.channelIndices.size();
    const int nFrames = static_cast<int>(batch.frameCount);
    const int nBatchCh = static_cast<int>(batch.channelCount);

    if (sb.capacity < m_maxCapacity && sb.count + nFrames > sb.capacity)
        growStreamBuffer(sb, sb.count + nFrames);

    for (int f = 0; f < nFrames; ++f) {
        double ts = (f < batch.timestampsSec.size()) ? batch.timestampsSec.at(f) : m_latestTimeSec;
        if (sb.count > 0) {
            const int prevIdx = (sb.head + sb.capacity - 1) % sb.capacity;
            const double prevTs = sb.timestamps.at(prevIdx);
            if (ts < prevTs)
                ts = prevTs;
        }
        sb.timestamps[sb.head] = ts;

        const int rowBase = f * nBatchCh;
        for (int c = 0; c < chInStream; ++c) {
            ScopeChannel &ch = m_channels[sb.channelIndices.at(c)];
            const double raw = (c < nBatchCh && (rowBase + c) < batch.values.size())
                                   ? batch.values.at(rowBase + c)
                                   : ch.latestValue;
            ch.buffer[sb.head] = raw;
            ch.latestValue = raw;
        }

        sb.head = (sb.head + 1) % sb.capacity;
        if (sb.count < sb.capacity)
            ++sb.count;

        if (!m_hasLatestTime || ts > m_latestTimeSec) {
            m_hasLatestTime = true;
            m_latestTimeSec = ts;
        }
    }

    if (m_followLive && m_hasLatestTime) {
        const double win = qMax(0.02, m_xMax - m_xMin);
        m_xMax = m_latestTimeSec;
        m_xMin = m_latestTimeSec - win;
    }

    emit dataUpdated();
}

void ScopeDataStore::pushMarker(const ScopeEventMarker &marker)
{
    if (m_markers.size() >= kMaxMarkers)
        m_markers.removeFirst();
    m_markers.push_back(marker);
    if (!m_hasLatestTime || marker.timestampSec > m_latestTimeSec) {
        m_hasLatestTime = true;
        m_latestTimeSec = marker.timestampSec;
    }
    emit markersChanged();
    emit dataUpdated();
}

void ScopeDataStore::reportDrop(uint8_t streamId, uint32_t droppedFrames)
{
    Q_UNUSED(streamId)
    if (droppedFrames == 0)
        return;
    m_droppedFrames += droppedFrames;

    if (!hasAnySamples())
        return;

    const double ts = latestTimeSec();
    // Coalesce burst drops within 250 ms into a single subtle marker to avoid visual clutter
    if (!m_markers.isEmpty() && m_markers.last().level == 3 && std::abs(ts - m_markers.last().timestampSec) < 0.25) {
        return;
    }
    ScopeEventMarker dm;
    dm.timestampSec = ts;
    dm.level = 3;
    dm.label = QStringLiteral("Drop");
    pushMarker(dm);
}

void ScopeDataStore::reportCrcError(uint32_t count)
{
    m_crcErrors += count;
}

void ScopeDataStore::appendSamples(const QVector<TelemetrySample> &samples)
{
    if (samples.isEmpty())
        return;

    int maxCh = 0;
    QStringList names;
    for (const TelemetrySample &s : samples) {
        maxCh = qMax(maxCh, s.values.size());
        if (names.isEmpty() && !s.channelNames.isEmpty())
            names = s.channelNames;
    }
    if (maxCh <= 0)
        return;

    ScopeSampleBatch batch;
    batch.streamId = 0;
    batch.frameCount = static_cast<uint32_t>(samples.size());
    batch.channelCount = static_cast<uint16_t>(maxCh);
    batch.channelNames = names;
    batch.timestampsSec.reserve(samples.size());
    batch.values.reserve(samples.size() * maxCh);

    for (const TelemetrySample &s : samples) {
        batch.timestampsSec.push_back(s.timestampSec);
        for (int c = 0; c < maxCh; ++c)
            batch.values.push_back((c < s.values.size()) ? s.values.at(c) : 0.0);
    }

    pushBatch(std::move(batch));
}

void ScopeDataStore::clearData()
{
    for (auto it = m_streams.begin(); it != m_streams.end(); ++it) {
        it->head = 0;
        it->count = 0;
        it->capacity = m_initialCapacity;
        it->timestamps.fill(0.0, it->capacity);
        it->timestamps.squeeze();
    }
    for (ScopeChannel &ch : m_channels) {
        ch.buffer.fill(0.0, m_initialCapacity);
        ch.buffer.squeeze();
        ch.latestValue = 0.0;
    }
    m_markers.clear();
    m_hasLatestTime = false;
    m_latestTimeSec = 0.0;
    m_playbackLimitActive = false;
    m_droppedFrames = 0;
    m_crcErrors = 0;

    const double win = qMax(0.5, m_xMax - m_xMin);
    m_xMin = 0.0;
    m_xMax = win;
    m_followLive = true;

    emit markersChanged();
    emit dataUpdated();
    emit axesChanged();
}

void ScopeDataStore::resetAll()
{
    m_streams.clear();
    m_channels.clear();
    m_markers.clear();
    m_groups.clear();
    m_nextGroupId = 1;
    m_hasLatestTime = false;
    m_latestTimeSec = 0.0;
    m_playbackLimitActive = false;
    m_droppedFrames = 0;
    m_crcErrors = 0;
    addGroup(QStringLiteral("Group 1"), ScopeGroupKind::AnalogPlot);
    m_xMin = 0.0;
    m_xMax = 10.0;
    m_followLive = true;
    emit markersChanged();
    emit structureChanged();
    emit axesChanged();
    emit dataUpdated();
}

int ScopeDataStore::totalSampleCount() const
{
    int sum = 0;
    for (auto it = m_streams.constBegin(); it != m_streams.constEnd(); ++it)
        sum += it->count;
    return sum;
}

int ScopeDataStore::streamSampleCount(uint8_t streamId) const
{
    const auto it = m_streams.constFind(streamId);
    return (it == m_streams.constEnd()) ? 0 : it->count;
}

double ScopeDataStore::streamTimestampAt(uint8_t streamId, int logicalIndex) const
{
    const auto it = m_streams.constFind(streamId);
    if (it == m_streams.constEnd() || logicalIndex < 0 || logicalIndex >= it->count)
        return 0.0;
    return it->timestamps.at(physicalIndex(*it, logicalIndex));
}

int ScopeDataStore::streamFindIndexForTimestamp(uint8_t streamId, double t) const
{
    const auto it = m_streams.constFind(streamId);
    if (it == m_streams.constEnd() || it->count == 0)
        return -1;
    int lo = 0;
    int hi = it->count - 1;
    while (lo < hi) {
        const int mid = lo + (hi - lo) / 2;
        if (it->timestamps.at(physicalIndex(*it, mid)) < t)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

int ScopeDataStore::streamFindHoldIndexForTimestamp(uint8_t streamId, double t) const
{
    const auto it = m_streams.constFind(streamId);
    if (it == m_streams.constEnd() || it->count == 0)
        return -1;
    if (it->timestamps.at(physicalIndex(*it, 0)) > t)
        return -1;
    int lo = 0;
    int hi = it->count - 1;
    while (lo < hi) {
        const int mid = lo + (hi - lo + 1) / 2;
        if (it->timestamps.at(physicalIndex(*it, mid)) <= t)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

double ScopeDataStore::channelValueAt(int channelIndex, int logicalIndex) const
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return 0.0;
    const ScopeChannel &ch = m_channels.at(channelIndex);
    const auto it = m_streams.constFind(ch.streamId);
    if (it == m_streams.constEnd() || logicalIndex < 0 || logicalIndex >= it->count)
        return 0.0;
    const double raw = ch.buffer.at(physicalIndex(*it, logicalIndex));
    if (ch.kind == ScopeChannelKind::Analog)
        return raw * ch.scale + ch.offset;
    return raw;
}

double ScopeDataStore::channelTimestampAt(int channelIndex, int logicalIndex) const
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return 0.0;
    return streamTimestampAt(m_channels.at(channelIndex).streamId, logicalIndex);
}

QString ScopeDataStore::formatChannelValue(int channelIndex, double val) const
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return QString();
    const ScopeChannel &ch = m_channels.at(channelIndex);
    if (ch.kind == ScopeChannelKind::Logic)
        return (val >= 0.5) ? QStringLiteral("HIGH") : QStringLiteral("LOW");
    if (ch.kind == ScopeChannelKind::State) {
        const int key = static_cast<int>(std::llround(val));
        const auto it = ch.stateMap.constFind(key);
        if (it != ch.stateMap.constEnd())
            return it.value();
        return QString::number(key);
    }
    const QString num = QString::number(val, 'f', 2);
    return ch.unit.isEmpty() ? num : QStringLiteral("%1 %2").arg(num, ch.unit);
}

QString ScopeDataStore::channelLatestFormatted(int channelIndex) const
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return QString();
    const ScopeChannel &ch = m_channels.at(channelIndex);
    const double val = (ch.kind == ScopeChannelKind::Analog) ? (ch.latestValue * ch.scale + ch.offset) : ch.latestValue;
    return formatChannelValue(channelIndex, val);
}

int ScopeDataStore::sampleCount() const
{
    return streamSampleCount(primaryStreamId());
}

double ScopeDataStore::timestampAt(int logicalIndex) const
{
    return streamTimestampAt(primaryStreamId(), logicalIndex);
}

int ScopeDataStore::findIndexForTimestamp(double t) const
{
    return streamFindIndexForTimestamp(primaryStreamId(), t);
}

int ScopeDataStore::groupIndexById(int groupId) const
{
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups.at(i).id == groupId)
            return i;
    }
    return -1;
}

int ScopeDataStore::findGroupByName(const QString &name) const
{
    for (const ScopeGroup &g : m_groups) {
        if (g.name.compare(name, Qt::CaseInsensitive) == 0)
            return g.id;
    }
    return -1;
}

int ScopeDataStore::addGroup(const QString &name, ScopeGroupKind kind)
{
    ScopeGroup g;
    g.id = m_nextGroupId++;
    g.kind = kind;
    g.name = name.trimmed().isEmpty()
                 ? (kind == ScopeGroupKind::LogicTracks ? QStringLiteral("Logic %1").arg(g.id)
                                                        : QStringLiteral("Group %1").arg(g.id))
                 : name.trimmed();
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
    for (ScopeChannel &ch : m_channels) {
        if (ch.groupId == groupId)
            ch.userCustomizedGroup = true;
    }
    emit structureChanged();
    return true;
}

bool ScopeDataStore::removeGroup(int groupId)
{
    if (m_groups.size() <= 1)
        return false;
    const int idx = groupIndexById(groupId);
    if (idx < 0)
        return false;

    m_groups.removeAt(idx);
    const int fallbackId = m_groups.first().id;
    for (ScopeChannel &ch : m_channels) {
        if (ch.groupId == groupId) {
            ch.groupId = fallbackId;
            ch.userCustomizedGroup = true;
        }
    }
    emit structureChanged();
    return true;
}

bool ScopeDataStore::moveGroup(int sourceGroupId, int targetGroupId)
{
    const int srcIdx = groupIndexById(sourceGroupId);
    const int dstIdx = groupIndexById(targetGroupId);
    if (srcIdx < 0 || dstIdx < 0 || srcIdx == dstIdx)
        return false;
    ScopeGroup moved = m_groups.takeAt(srcIdx);
    m_groups.insert(dstIdx, std::move(moved));
    emit structureChanged();
    return true;
}

void ScopeDataStore::setGroupKind(int groupId, ScopeGroupKind kind)
{
    const int idx = groupIndexById(groupId);
    if (idx < 0 || m_groups[idx].kind == kind)
        return;
    m_groups[idx].kind = kind;
    emit structureChanged();
    emit dataUpdated();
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
    const bool autoYChanged = m_groups[idx].autoY;
    m_groups[idx].autoY = false;
    m_groups[idx].yMin = yMin;
    m_groups[idx].yMax = yMax;
    emit axesChanged();
    if (autoYChanged)
        emit structureChanged();
}

void ScopeDataStore::setGroupCollapsed(int groupId, bool collapsed)
{
    const int idx = groupIndexById(groupId);
    if (idx < 0 || m_groups[idx].collapsed == collapsed)
        return;
    m_groups[idx].collapsed = collapsed;
    emit structureChanged();
}

void ScopeDataStore::soloGroup(int groupId)
{
    const int targetIdx = groupIndexById(groupId);
    if (targetIdx < 0 || m_groups.size() <= 1)
        return;
    int otherExpanded = 0;
    for (const ScopeGroup &g : m_groups) {
        if (g.id != groupId && !g.collapsed)
            ++otherExpanded;
    }
    const bool expandAll = (otherExpanded == 0 && !m_groups[targetIdx].collapsed);
    bool changed = false;
    for (ScopeGroup &g : m_groups) {
        const bool nextCollapsed = expandAll ? false : (g.id != groupId);
        if (g.collapsed != nextCollapsed) {
            g.collapsed = nextCollapsed;
            changed = true;
        }
    }
    if (changed)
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
    m_channels[channelIndex].userCustomizedGroup = true;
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

void ScopeDataStore::soloGroupChannel(int groupId, int channelIndex)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return;
    int otherVisible = 0;
    for (const ScopeChannel &ch : m_channels) {
        if (ch.groupId == groupId && ch.index != channelIndex && ch.visible)
            ++otherVisible;
    }
    const bool restoreAll = (otherVisible == 0 && m_channels[channelIndex].visible);
    bool changed = false;
    for (ScopeChannel &ch : m_channels) {
        if (ch.groupId != groupId)
            continue;
        const bool nextVis = restoreAll ? true : (ch.index == channelIndex);
        if (ch.visible != nextVis) {
            ch.visible = nextVis;
            changed = true;
        }
    }
    if (changed) {
        emit structureChanged();
        emit dataUpdated();
    }
}

void ScopeDataStore::setAllChannelsVisible(bool visible, const QString &nameFilter)
{
    const QString q = nameFilter.trimmed().toLower();
    bool changed = false;
    for (int i = 0; i < m_channels.size(); ++i) {
        if ((q.isEmpty() || m_channels[i].name.toLower().contains(q))
            && m_channels[i].visible != visible) {
            m_channels[i].visible = visible;
            changed = true;
        }
    }
    if (changed) {
        emit structureChanged();
        emit dataUpdated();
    }
}

void ScopeDataStore::setChannelName(int channelIndex, const QString &name)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return;
    const QString cleaned = name.trimmed();
    if (cleaned.isEmpty() || m_channels[channelIndex].name == cleaned)
        return;
    m_channels[channelIndex].name = cleaned;
    m_channels[channelIndex].userCustomizedName = true;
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
    m_channels[channelIndex].userCustomizedColor = true;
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
    m_channels[channelIndex].userCustomizedScaleOffset = true;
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
    // Note: intentionally do not emit commandsChanged() here so QML Repeater does not
    // recreate AppleSlider delegates mid-drag; UI delegates track live slider position locally.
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
    if (m_followLive && m_hasLatestTime) {
        const double win = qMax(0.02, m_xMax - m_xMin);
        m_xMax = m_latestTimeSec;
        m_xMin = m_latestTimeSec - win;
    }
    emit axesChanged();
}

void ScopeDataStore::setXRange(double xMin, double xMax)
{
    if (!std::isfinite(xMin) || !std::isfinite(xMax) || xMax - xMin < 0.0001)
        return;
    m_xMin = xMin;
    m_xMax = xMax;
    emit axesChanged();
}

void ScopeDataStore::zoomXAt(double anchorX, double factor)
{
    const double curSpan = qMax(0.0005, m_xMax - m_xMin);
    const double newSpan = qBound(0.001, curSpan * factor, 3600.0);
    if (m_followLive && m_hasLatestTime) {
        m_xMax = m_latestTimeSec;
        m_xMin = m_latestTimeSec - newSpan;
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
    if (m_hasLatestTime) {
        m_xMax = m_latestTimeSec;
        m_xMin = m_latestTimeSec - win;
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

void ScopeDataStore::setAnchor(bool active, double xSec)
{
    if (m_anchorActive == active && (!active || qFuzzyCompare(m_anchorX, xSec)))
        return;
    m_anchorActive = active;
    m_anchorX = xSec;
    emit crosshairChanged();
}

void ScopeDataStore::setPlaybackLimit(bool active, double limitSec)
{
    if (m_playbackLimitActive == active && (!active || qFuzzyCompare(m_playbackLimitSec, limitSec)))
        return;
    m_playbackLimitActive = active;
    m_playbackLimitSec = limitSec;
    emit dataUpdated();
}

double ScopeDataStore::earliestTimeSec() const
{
    // Prefer periodic/high-density streams when computing the effective start of a capture
    // so a sparse event stream (e.g. FSM with 2 samples from 20 min ago) does not stretch
    // the X-axis far beyond the high-rate waveform buffers and leave a huge blank region.
    bool foundPeriodic = false;
    double loPeriodic = 0.0;
    bool foundAny = false;
    double loAny = 0.0;
    for (auto it = m_streams.cbegin(); it != m_streams.cend(); ++it) {
        if (it->count <= 0)
            continue;
        const double t0 = streamTimestampAt(it.key(), 0);
        if (!foundAny || t0 < loAny) {
            loAny = t0;
            foundAny = true;
        }
        if (!it->isEventMode && it->count >= 16) {
            if (!foundPeriodic || t0 < loPeriodic) {
                loPeriodic = t0;
                foundPeriodic = true;
            }
        }
    }
    if (foundPeriodic)
        return loPeriodic;
    return foundAny ? loAny : 0.0;
}

QString ScopeDataStore::channelFormattedAtTime(int channelIndex, double tSec) const
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return QStringLiteral("—");
    const ScopeChannel &ch = m_channels.at(channelIndex);
    const int idx = streamFindHoldIndexForTimestamp(ch.streamId, tSec);
    if (idx < 0)
        return QStringLiteral("—");
    return formatChannelValue(channelIndex, channelValueAt(channelIndex, idx));
}

void ScopeDataStore::applySmartMotorGrouping()
{
    m_groups.clear();
    m_nextGroupId = 1;
    const int gCur = addGroup(QStringLiteral("Current (A)"), ScopeGroupKind::AnalogPlot);
    const int gSpd = addGroup(QStringLiteral("Speed (RPM)"), ScopeGroupKind::AnalogPlot);
    const int gAux = addGroup(QStringLiteral("Bus (V) & Temp (°C)"), ScopeGroupKind::AnalogPlot);
    int gLogic = -1;

    for (int i = 0; i < m_channels.size(); ++i) {
        if (m_channels[i].kind != ScopeChannelKind::Analog) {
            if (gLogic < 0)
                gLogic = addGroup(QStringLiteral("Logic & FSM"), ScopeGroupKind::LogicTracks);
            m_channels[i].groupId = gLogic;
        } else if (m_channels[i].localIndex == 0 || m_channels[i].localIndex == 1) {
            m_channels[i].groupId = gCur;
        } else if (m_channels[i].localIndex == 2 || m_channels[i].localIndex == 3) {
            m_channels[i].groupId = gSpd;
        } else {
            m_channels[i].groupId = gAux;
        }
    }
    emit structureChanged();
    emit axesChanged();
}

int ScopeDataStore::createGroupWithChannel(int channelIndex, const QString &name)
{
    if (channelIndex < 0 || channelIndex >= m_channels.size())
        return -1;
    const ScopeChannel &ch = m_channels.at(channelIndex);
    const ScopeGroupKind kind = (ch.kind == ScopeChannelKind::Analog)
                                    ? ScopeGroupKind::AnalogPlot
                                    : ScopeGroupKind::LogicTracks;
    const QString groupName = name.trimmed().isEmpty() ? ch.name : name.trimmed();
    const int gid = addGroup(groupName, kind);
    m_channels[channelIndex].groupId = gid;
    m_channels[channelIndex].userCustomizedGroup = true;
    emit structureChanged();
    emit axesChanged();
    return gid;
}

void ScopeDataStore::autoGroupByValueRange()
{
    if (m_channels.isEmpty())
        return;

    struct AnalogStat {
        int chIndex = 0;
        double minVal = 0.0;
        double maxVal = 0.0;
        double scaleMetric = 1.0; // max(|min|, |max|, span)
        double logMag = 0.0;
    };

    QVector<AnalogStat> analogs;
    QVector<int> logics;

    for (int c = 0; c < m_channels.size(); ++c) {
        const ScopeChannel &ch = m_channels.at(c);
        if (ch.kind != ScopeChannelKind::Analog) {
            logics.push_back(c);
            continue;
        }

        const int sCount = streamSampleCount(ch.streamId);
        double lo = 0.0;
        double hi = 0.0;
        bool hasAny = false;
        if (sCount > 0) {
            // Prefer visible X window samples; fallback to all samples in stream
            int iStart = qMax(0, streamFindIndexForTimestamp(ch.streamId, m_xMin));
            int iEnd = qMin(sCount - 1, streamFindIndexForTimestamp(ch.streamId, m_xMax));
            if (iEnd < iStart) {
                iStart = 0;
                iEnd = sCount - 1;
            }
            const int stride = qMax(1, (iEnd - iStart + 1) / 1000);
            for (int i = iStart; i <= iEnd; i += stride) {
                const double v = channelValueAt(c, i);
                if (!std::isfinite(v))
                    continue;
                if (!hasAny) {
                    lo = hi = v;
                    hasAny = true;
                } else {
                    lo = qMin(lo, v);
                    hi = qMax(hi, v);
                }
            }
        }
        if (!hasAny) {
            lo = hi = ch.latestValue * ch.scale + ch.offset;
        }

        const double span = hi - lo;
        const double peak = qMax(std::abs(lo), std::abs(hi));
        const double metric = qMax(1e-3, qMax(peak, span));
        analogs.push_back({ c, lo, hi, metric, std::log10(metric) });
    }

    // Sort analog channels by magnitude (log10) and cluster channels within ~0.85 decades (~7x ratio)
    std::sort(analogs.begin(), analogs.end(), [](const AnalogStat &a, const AnalogStat &b) {
        return a.logMag < b.logMag;
    });

    struct Cluster {
        QVector<AnalogStat> members;
        double anchorLogMag = 0.0;
        double lo = 0.0;
        double hi = 0.0;
    };
    QVector<Cluster> clusters;
    constexpr double kMaxLogGap = 0.85; // ~7x magnitude ratio keeps compatible ranges stacked together

    for (const AnalogStat &st : analogs) {
        if (clusters.isEmpty() || (st.logMag - clusters.last().anchorLogMag) > kMaxLogGap) {
            Cluster cl;
            cl.anchorLogMag = st.logMag;
            cl.lo = st.minVal;
            cl.hi = st.maxVal;
            cl.members.push_back(st);
            clusters.push_back(std::move(cl));
        } else {
            Cluster &cl = clusters.last();
            cl.members.push_back(st);
            cl.lo = qMin(cl.lo, st.minVal);
            cl.hi = qMax(cl.hi, st.maxVal);
            // Smooth cluster anchor slightly toward mean
            double sumLog = 0.0;
            for (const auto &m : cl.members)
                sumLog += m.logMag;
            cl.anchorLogMag = sumLog / static_cast<double>(cl.members.size());
        }
    }

    m_groups.clear();
    m_nextGroupId = 1;

    auto fmtShort = [](double v) -> QString {
        const double a = std::abs(v);
        if (a >= 100.0) return QString::number(v, 'f', 0);
        if (a >= 10.0) return QString::number(v, 'f', 1);
        return QString::number(v, 'f', 2);
    };

    for (const Cluster &cl : clusters) {
        QStringList names;
        QString commonUnit;
        bool unitConsistent = true;
        for (const auto &m : cl.members) {
            const ScopeChannel &ch = m_channels.at(m.chIndex);
            if (names.size() < 2)
                names << ch.name;
            if (!ch.unit.isEmpty()) {
                if (commonUnit.isEmpty())
                    commonUnit = ch.unit;
                else if (commonUnit != ch.unit)
                    unitConsistent = false;
            }
        }
        QString gName = names.join(QStringLiteral(" / "));
        if (cl.members.size() > 2)
            gName += QStringLiteral(" +%1").arg(cl.members.size() - 2);
        if (unitConsistent && !commonUnit.isEmpty())
            gName += QStringLiteral(" (%1)").arg(commonUnit);
        else
            gName += QStringLiteral(" [%1..%2]").arg(fmtShort(cl.lo), fmtShort(cl.hi));

        const int gid = addGroup(gName, ScopeGroupKind::AnalogPlot);
        for (const auto &m : cl.members)
            m_channels[m.chIndex].groupId = gid;
    }

    if (!logics.isEmpty()) {
        const int gLogic = addGroup(QStringLiteral("Logic & State"), ScopeGroupKind::LogicTracks);
        for (int idx : logics)
            m_channels[idx].groupId = gLogic;
    }

    if (m_groups.isEmpty())
        addGroup(QStringLiteral("Group 1"), ScopeGroupKind::AnalogPlot);

    emit structureChanged();
    emit axesChanged();
}

QJsonObject ScopeDataStore::toProfileJson(const QVariantMap &transportMeta) const
{
    QJsonObject root;
    root.insert(QStringLiteral("schema"), QStringLiteral("embstation.wavescope.v4"));
    root.insert(QStringLiteral("xWindowSec"), xWindowSec());
    root.insert(QStringLiteral("transport"), QJsonObject::fromVariantMap(transportMeta));

    QJsonArray groupsArr;
    for (const ScopeGroup &g : m_groups) {
        QJsonObject go;
        go.insert(QStringLiteral("id"), g.id);
        go.insert(QStringLiteral("name"), g.name);
        go.insert(QStringLiteral("kind"), g.kind == ScopeGroupKind::LogicTracks ? QStringLiteral("logic") : QStringLiteral("analog"));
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
        co.insert(QStringLiteral("streamId"), static_cast<int>(ch.streamId));
        co.insert(QStringLiteral("localIndex"), ch.localIndex);
        co.insert(QStringLiteral("kind"),
                  ch.kind == ScopeChannelKind::Logic ? QStringLiteral("logic")
                  : (ch.kind == ScopeChannelKind::State ? QStringLiteral("state") : QStringLiteral("analog")));
        co.insert(QStringLiteral("name"), ch.name);
        co.insert(QStringLiteral("unit"), ch.unit);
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
    if (winSec >= 0.001 && winSec <= 3600.0)
        m_xMin = m_xMax - winSec;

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
            g.kind = (go.value(QStringLiteral("kind")).toString() == QStringLiteral("logic"))
                         ? ScopeGroupKind::LogicTracks
                         : ScopeGroupKind::AnalogPlot;
            g.autoY = go.value(QStringLiteral("autoY")).toBool(true);
            g.yMin = go.value(QStringLiteral("yMin")).toDouble(-10.0);
            g.yMax = go.value(QStringLiteral("yMax")).toDouble(10.0);
            g.collapsed = go.value(QStringLiteral("collapsed")).toBool(false);
            m_groups.push_back(g);
        }
        m_nextGroupId = maxId + 1;
    }
    if (m_groups.isEmpty())
        addGroup(QStringLiteral("Group 1"), ScopeGroupKind::AnalogPlot);

    const QJsonArray chArr = root.value(QStringLiteral("channels")).toArray();
    if (!chArr.isEmpty()) {
        // Ensure per-stream channel slots exist
        QHash<uint8_t, int> streamMaxLocal;
        for (const QJsonValue &cv : chArr) {
            const QJsonObject co = cv.toObject();
            const uint8_t sid = static_cast<uint8_t>(qBound(0, co.value(QStringLiteral("streamId")).toInt(0), 255));
            const int fallbackIdx = co.value(QStringLiteral("index")).toInt(0);
            const int localIdx = co.value(QStringLiteral("localIndex")).toInt(fallbackIdx);
            streamMaxLocal[sid] = qMax(streamMaxLocal.value(sid, -1), localIdx);
        }
        for (auto it = streamMaxLocal.constBegin(); it != streamMaxLocal.constEnd(); ++it) {
            if (it.value() >= 0)
                ensureStreamChannels(it.key(), it.value() + 1, {});
        }

        const int fallbackGroupId = m_groups.first().id;
        for (const QJsonValue &cv : chArr) {
            const QJsonObject co = cv.toObject();
            const int idx = co.value(QStringLiteral("index")).toInt(-1);
            if (idx < 0 || idx >= m_channels.size())
                continue;
            ScopeChannel &ch = m_channels[idx];
            ch.name = co.value(QStringLiteral("name")).toString(ch.name);
            ch.unit = co.value(QStringLiteral("unit")).toString(ch.unit);
            ch.kind = EmbPlotProto::parseChannelKindString(co.value(QStringLiteral("kind")).toString(QStringLiteral("analog")));
            const QColor c(co.value(QStringLiteral("color")).toString());
            if (c.isValid()) ch.color = c;
            const int gid = co.value(QStringLiteral("groupId")).toInt(fallbackGroupId);
            ch.groupId = (groupIndexById(gid) >= 0) ? gid : fallbackGroupId;
            ch.visible = co.value(QStringLiteral("visible")).toBool(true);
            ch.scale = co.value(QStringLiteral("scale")).toDouble(1.0);
            ch.offset = co.value(QStringLiteral("offset")).toDouble(0.0);
        }
    }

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

ScopeDataStore::CaptureSnapshot ScopeDataStore::takeCaptureSnapshot() const
{
    CaptureSnapshot snap;
    snap.groups = m_groups;
    snap.channels = m_channels;
    snap.streams = m_streams;
    snap.markers = m_markers;
    for (ScopeChannel &ch : snap.channels)
        ch.buffer.detach();
    for (auto it = snap.streams.begin(); it != snap.streams.end(); ++it)
        it->timestamps.detach();
    return snap;
}

QByteArray ScopeDataStore::buildCsvExport() const
{
    return buildCsvExportFromSnapshot(takeCaptureSnapshot());
}

QByteArray ScopeDataStore::buildCsvExportFromSnapshot(const CaptureSnapshot &snap)
{
    auto physIdx = [](const ScopeStreamBuffer &sb, int logicalIndex) -> int {
        const int oldest = (sb.count < sb.capacity) ? 0 : sb.head;
        int idx = oldest + logicalIndex;
        if (idx >= sb.capacity)
            idx -= sb.capacity;
        return idx;
    };

    uint8_t pSid = 0;
    if (!snap.streams.contains(0) && !snap.streams.isEmpty())
        pSid = snap.streams.constBegin().key();
    const auto pIt = snap.streams.constFind(pSid);
    const int pCount = (pIt != snap.streams.constEnd()) ? pIt->count : 0;

    QByteArray out;
    out.reserve(static_cast<qsizetype>(pCount + 1) * static_cast<qsizetype>(snap.channels.size() + 1) * 12);

    out.append("Time_s");
    for (const ScopeChannel &ch : snap.channels) {
        out.append(',');
        out.append(ch.name.toUtf8());
    }
    out.append('\n');

    if (pCount <= 0)
        return out;

    const ScopeStreamBuffer &pSb = pIt.value();
    const int nCh = snap.channels.size();
    QVector<const ScopeStreamBuffer *> chStreams(nCh, nullptr);
    QVector<int> holdCursors(nCh, 0);
    for (int c = 0; c < nCh; ++c) {
        const auto sIt = snap.streams.constFind(snap.channels.at(c).streamId);
        if (sIt != snap.streams.constEnd())
            chStreams[c] = &sIt.value();
    }

    for (int i = 0; i < pCount; ++i) {
        const double t = pSb.timestamps.at(physIdx(pSb, i));
        out.append(QByteArray::number(t, 'f', 6));
        for (int c = 0; c < nCh; ++c) {
            out.append(',');
            const ScopeStreamBuffer *sb = chStreams[c];
            if (!sb || sb->count <= 0)
                continue;
            const ScopeChannel &ch = snap.channels.at(c);
            int idx = -1;
            if (ch.streamId == pSid) {
                idx = i;
            } else {
                int &cur = holdCursors[c];
                if (sb->timestamps.at(physIdx(*sb, 0)) <= t) {
                    while (cur + 1 < sb->count && sb->timestamps.at(physIdx(*sb, cur + 1)) <= t)
                        ++cur;
                    idx = cur;
                }
            }
            if (idx >= 0) {
                const int phys = physIdx(*sb, idx);
                const double raw = (phys < ch.buffer.size()) ? ch.buffer.at(phys) : 0.0;
                const double val = (ch.kind == ScopeChannelKind::Analog) ? (raw * ch.scale + ch.offset) : raw;
                out.append(QByteArray::number(val, 'g', 7));
            }
        }
        out.append('\n');
    }
    return out;
}

QByteArray ScopeDataStore::buildCaptureArchive() const
{
    return buildCaptureArchiveFromSnapshot(takeCaptureSnapshot());
}

QByteArray ScopeDataStore::buildCaptureArchiveFromSnapshot(const CaptureSnapshot &snap)
{
    // Format: "EMBCAP01" (8B) + uint32_le metaJsonLen + metaJson (UTF-8) + raw double LE arrays per stream
    auto physIdx = [](const ScopeStreamBuffer &sb, int logicalIndex) -> int {
        const int oldest = (sb.count < sb.capacity) ? 0 : sb.head;
        int idx = oldest + logicalIndex;
        if (idx >= sb.capacity)
            idx -= sb.capacity;
        return idx;
    };

    QJsonObject meta;
    meta.insert(QStringLiteral("version"), 1);

    QJsonArray groupsArr;
    for (const ScopeGroup &g : snap.groups) {
        QJsonObject go;
        go.insert(QStringLiteral("id"), g.id);
        go.insert(QStringLiteral("name"), g.name);
        go.insert(QStringLiteral("kind"), g.kind == ScopeGroupKind::LogicTracks ? QStringLiteral("logic") : QStringLiteral("analog"));
        go.insert(QStringLiteral("autoY"), g.autoY);
        go.insert(QStringLiteral("yMin"), g.yMin);
        go.insert(QStringLiteral("yMax"), g.yMax);
        go.insert(QStringLiteral("collapsed"), g.collapsed);
        groupsArr.append(go);
    }
    meta.insert(QStringLiteral("groups"), groupsArr);

    QJsonArray chArr;
    for (const ScopeChannel &ch : snap.channels) {
        QJsonObject co;
        co.insert(QStringLiteral("index"), ch.index);
        co.insert(QStringLiteral("streamId"), static_cast<int>(ch.streamId));
        co.insert(QStringLiteral("localIndex"), ch.localIndex);
        co.insert(QStringLiteral("kind"),
                  ch.kind == ScopeChannelKind::Logic ? QStringLiteral("logic")
                  : (ch.kind == ScopeChannelKind::State ? QStringLiteral("state")
                                                        : QStringLiteral("analog")));
        co.insert(QStringLiteral("name"), ch.name);
        co.insert(QStringLiteral("unit"), ch.unit);
        co.insert(QStringLiteral("color"), ch.color.name(QColor::HexRgb));
        co.insert(QStringLiteral("groupId"), ch.groupId);
        co.insert(QStringLiteral("visible"), ch.visible);
        co.insert(QStringLiteral("scale"), ch.scale);
        co.insert(QStringLiteral("offset"), ch.offset);
        if (!ch.stateMap.isEmpty()) {
            QJsonObject sm;
            for (auto it = ch.stateMap.cbegin(); it != ch.stateMap.cend(); ++it)
                sm.insert(QString::number(it.key()), it.value());
            co.insert(QStringLiteral("stateMap"), sm);
        }
        chArr.append(co);
    }
    meta.insert(QStringLiteral("channels"), chArr);

    QJsonArray markersArr;
    for (const ScopeEventMarker &mk : snap.markers) {
        QJsonObject mo;
        mo.insert(QStringLiteral("t"), mk.timestampSec);
        mo.insert(QStringLiteral("level"), static_cast<int>(mk.level));
        mo.insert(QStringLiteral("label"), mk.label);
        markersArr.append(mo);
    }
    meta.insert(QStringLiteral("markers"), markersArr);

    QList<uint8_t> sids = snap.streams.keys();
    std::sort(sids.begin(), sids.end());

    qsizetype dataBytes = 0;
    QJsonArray streamsArr;
    for (uint8_t sid : sids) {
        const ScopeStreamBuffer &sb = snap.streams.value(sid);
        dataBytes += static_cast<qsizetype>(sb.count)
                     * static_cast<qsizetype>(1 + sb.channelIndices.size())
                     * static_cast<qsizetype>(sizeof(double));
        QJsonObject so;
        so.insert(QStringLiteral("streamId"), static_cast<int>(sid));
        so.insert(QStringLiteral("name"), sb.name);
        so.insert(QStringLiteral("isEventMode"), sb.isEventMode);
        so.insert(QStringLiteral("sampleRateHz"), sb.sampleRateHz);
        so.insert(QStringLiteral("sampleCount"), sb.count);
        QJsonArray cIdxArr;
        for (int ci : sb.channelIndices)
            cIdxArr.append(ci);
        so.insert(QStringLiteral("channelIndices"), cIdxArr);
        streamsArr.append(so);
    }
    meta.insert(QStringLiteral("streams"), streamsArr);

    const QByteArray metaBytes = QJsonDocument(meta).toJson(QJsonDocument::Compact);
    const quint32 metaLen = static_cast<quint32>(metaBytes.size());

    QByteArray out;
    out.reserve(12 + metaBytes.size() + dataBytes);
    out.append("EMBCAP01", 8);
    char lenBuf[4] = {
        static_cast<char>(metaLen & 0xFFu),
        static_cast<char>((metaLen >> 8) & 0xFFu),
        static_cast<char>((metaLen >> 16) & 0xFFu),
        static_cast<char>((metaLen >> 24) & 0xFFu)
    };
    out.append(lenBuf, 4);
    out.append(metaBytes);

    for (uint8_t sid : sids) {
        const ScopeStreamBuffer &sb = snap.streams.value(sid);
        const int n = sb.count;
        if (n <= 0)
            continue;
        QVector<double> linearTs(n);
        for (int i = 0; i < n; ++i)
            linearTs[i] = sb.timestamps.at(physIdx(sb, i));
        out.append(reinterpret_cast<const char *>(linearTs.constData()), n * static_cast<int>(sizeof(double)));

        for (int ci : sb.channelIndices) {
            QVector<double> linearVals(n, 0.0);
            if (ci >= 0 && ci < snap.channels.size()) {
                const QVector<double> &buf = snap.channels.at(ci).buffer;
                for (int i = 0; i < n; ++i) {
                    const int phys = physIdx(sb, i);
                    linearVals[i] = (phys < buf.size()) ? buf.at(phys) : 0.0;
                }
            }
            out.append(reinterpret_cast<const char *>(linearVals.constData()), n * static_cast<int>(sizeof(double)));
        }
    }

    return out;
}

bool ScopeDataStore::loadCaptureArchive(const QByteArray &rawBytes, QString *errorOut)
{
    if (rawBytes.size() < 12 || !rawBytes.startsWith("EMBCAP01")) {
        if (errorOut) *errorOut = QStringLiteral("Invalid .embcap header (expected EMBCAP01)");
        return false;
    }

    const auto *p = reinterpret_cast<const quint8 *>(rawBytes.constData());
    const quint32 metaLen = static_cast<quint32>(p[8])
                          | (static_cast<quint32>(p[9]) << 8)
                          | (static_cast<quint32>(p[10]) << 16)
                          | (static_cast<quint32>(p[11]) << 24);
    if (static_cast<qint64>(12) + static_cast<qint64>(metaLen) > rawBytes.size()) {
        if (errorOut) *errorOut = QStringLiteral("Truncated .embcap metadata block");
        return false;
    }

    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(rawBytes.mid(12, static_cast<int>(metaLen)), &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Corrupted .embcap metadata JSON: %1").arg(perr.errorString());
        return false;
    }

    const QJsonObject meta = doc.object();
    const QJsonArray groupsArr = meta.value(QStringLiteral("groups")).toArray();
    const QJsonArray chArr = meta.value(QStringLiteral("channels")).toArray();
    const QJsonArray streamsArr = meta.value(QStringLiteral("streams")).toArray();
    const QJsonArray markersArr = meta.value(QStringLiteral("markers")).toArray();

    // Reset state cleanly before restoring
    m_streams.clear();
    m_groups.clear();
    m_channels.clear();
    m_markers.clear();
    m_nextGroupId = 1;
    m_hasLatestTime = false;
    m_latestTimeSec = 0.0;
    m_playbackLimitActive = false;
    m_droppedFrames = 0;
    m_crcErrors = 0;
    m_playbackLimitActive = false;
    m_crosshairActive = false;

    for (const QJsonValue &gv : groupsArr) {
        const QJsonObject go = gv.toObject();
        ScopeGroup g;
        g.id = go.value(QStringLiteral("id")).toInt(m_nextGroupId);
        g.name = go.value(QStringLiteral("name")).toString(QStringLiteral("Group %1").arg(g.id));
        g.kind = (go.value(QStringLiteral("kind")).toString() == QStringLiteral("logic"))
                     ? ScopeGroupKind::LogicTracks : ScopeGroupKind::AnalogPlot;
        g.autoY = go.value(QStringLiteral("autoY")).toBool(true);
        g.yMin = go.value(QStringLiteral("yMin")).toDouble(-10.0);
        g.yMax = go.value(QStringLiteral("yMax")).toDouble(10.0);
        g.collapsed = go.value(QStringLiteral("collapsed")).toBool(false);
        m_groups.push_back(g);
        m_nextGroupId = qMax(m_nextGroupId, g.id + 1);
    }
    if (m_groups.isEmpty())
        addGroup(QStringLiteral("Group 1"), ScopeGroupKind::AnalogPlot);

    const int fallbackGroupId = m_groups.first().id;
    m_channels.reserve(chArr.size());
    for (int i = 0; i < chArr.size(); ++i) {
        const QJsonObject co = chArr.at(i).toObject();
        ScopeChannel ch;
        ch.index = i;
        ch.streamId = static_cast<uint8_t>(co.value(QStringLiteral("streamId")).toInt(0));
        ch.localIndex = co.value(QStringLiteral("localIndex")).toInt(i);
        ch.kind = EmbPlotProto::parseChannelKindString(co.value(QStringLiteral("kind")).toString(QStringLiteral("analog")));
        ch.name = co.value(QStringLiteral("name")).toString(QStringLiteral("CH%1").arg(i));
        ch.unit = co.value(QStringLiteral("unit")).toString();
        const QColor col(co.value(QStringLiteral("color")).toString());
        ch.color = col.isValid() ? col : defaultColorForChannel(i);
        const int gid = co.value(QStringLiteral("groupId")).toInt(fallbackGroupId);
        ch.groupId = (groupIndexById(gid) >= 0) ? gid : fallbackGroupId;
        ch.visible = co.value(QStringLiteral("visible")).toBool(true);
        ch.scale = co.value(QStringLiteral("scale")).toDouble(1.0);
        ch.offset = co.value(QStringLiteral("offset")).toDouble(0.0);
        const QJsonObject sm = co.value(QStringLiteral("stateMap")).toObject();
        for (auto it = sm.constBegin(); it != sm.constEnd(); ++it) {
            bool ok = false;
            const int k = it.key().toInt(&ok);
            if (ok)
                ch.stateMap.insert(k, it.value().toString());
        }
        m_channels.push_back(std::move(ch));
    }

    qint64 offset = static_cast<qint64>(12) + static_cast<qint64>(metaLen);
    for (const QJsonValue &sv : streamsArr) {
        const QJsonObject so = sv.toObject();
        const uint8_t sid = static_cast<uint8_t>(so.value(QStringLiteral("streamId")).toInt(0));
        const int n = qMax(0, so.value(QStringLiteral("sampleCount")).toInt(0));
        const QJsonArray cIdxArr = so.value(QStringLiteral("channelIndices")).toArray();

        ScopeStreamBuffer sb;
        sb.streamId = sid;
        sb.name = so.value(QStringLiteral("name")).toString(QStringLiteral("Stream %1").arg(sid));
        sb.isEventMode = so.value(QStringLiteral("isEventMode")).toBool(false);
        sb.sampleRateHz = so.value(QStringLiteral("sampleRateHz")).toDouble(0.0);
        sb.capacity = qMax(m_initialCapacity, n);
        sb.timestamps.resize(sb.capacity);
        sb.head = n % sb.capacity;
        sb.count = n;
        for (const QJsonValue &civ : cIdxArr)
            sb.channelIndices.push_back(civ.toInt());

        const qint64 tsBytes = static_cast<qint64>(n) * static_cast<qint64>(sizeof(double));
        if (n > 0) {
            if (offset + tsBytes > rawBytes.size()) {
                if (errorOut) *errorOut = QStringLiteral("Truncated .embcap timestamp array for stream %1").arg(sid);
                return false;
            }
            std::memcpy(sb.timestamps.data(), rawBytes.constData() + offset, static_cast<size_t>(tsBytes));
            offset += tsBytes;

            const double lastT = sb.timestamps.at(n - 1);
            if (!m_hasLatestTime || lastT > m_latestTimeSec) {
                m_latestTimeSec = lastT;
                m_hasLatestTime = true;
            }

            for (int ci : sb.channelIndices) {
                if (offset + tsBytes > rawBytes.size()) {
                    if (errorOut) *errorOut = QStringLiteral("Truncated .embcap channel array for stream %1").arg(sid);
                    return false;
                }
                if (ci >= 0 && ci < m_channels.size()) {
                    ScopeChannel &ch = m_channels[ci];
                    ch.buffer.resize(sb.capacity);
                    std::memcpy(ch.buffer.data(), rawBytes.constData() + offset, static_cast<size_t>(tsBytes));
                    ch.latestValue = ch.buffer.at(n - 1);
                }
                offset += tsBytes;
            }
        }
        m_streams.insert(sid, std::move(sb));
    }

    for (const QJsonValue &mv : markersArr) {
        const QJsonObject mo = mv.toObject();
        ScopeEventMarker mk;
        mk.timestampSec = mo.value(QStringLiteral("t")).toDouble(0.0);
        mk.level = static_cast<uint8_t>(qBound(0, mo.value(QStringLiteral("level")).toInt(0), 3));
        mk.label = mo.value(QStringLiteral("label")).toString();
        m_markers.push_back(std::move(mk));
    }

    m_followLive = false;
    const double t0 = earliestTimeSec();
    const double t1 = m_hasLatestTime ? m_latestTimeSec : 10.0;
    m_xMin = t0;
    m_xMax = (t1 > t0 + 1e-6) ? t1 : (t0 + 1.0);

    emit structureChanged();
    emit markersChanged();
    emit axesChanged();
    emit dataUpdated();
    return true;
}

bool ScopeDataStore::loadCsvCapture(const QByteArray &csvBytes, QString *errorOut)
{
    const QString text = QString::fromUtf8(csvBytes);
    const QStringList rawLines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (rawLines.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("CSV file is empty");
        return false;
    }

    QStringList firstCols = rawLines.first().trimmed().split(QLatin1Char(','));
    if (firstCols.size() < 2) {
        if (errorOut) *errorOut = QStringLiteral("CSV must have at least 2 columns (Time_s, Ch0, ...)");
        return false;
    }

    bool firstIsHeader = false;
    {
        bool ok = false;
        firstCols.at(0).trimmed().toDouble(&ok);
        firstIsHeader = !ok;
    }

    const int chCount = firstCols.size() - 1;
    QStringList chNames;
    for (int i = 0; i < chCount; ++i) {
        QString nm = firstIsHeader ? firstCols.at(i + 1).trimmed() : QStringLiteral("CH%1").arg(i);
        if (nm.startsWith(QLatin1Char('"')) && nm.endsWith(QLatin1Char('"')) && nm.size() >= 2)
            nm = nm.mid(1, nm.size() - 2);
        chNames << (nm.isEmpty() ? QStringLiteral("CH%1").arg(i) : nm);
    }

    QVector<double> tsList;
    QVector<double> valList;
    const int startLine = firstIsHeader ? 1 : 0;
    tsList.reserve(rawLines.size() - startLine);
    valList.reserve((rawLines.size() - startLine) * chCount);

    QVector<double> prevVals(chCount, 0.0);
    for (int r = startLine; r < rawLines.size(); ++r) {
        const QString line = rawLines.at(r).trimmed();
        if (line.isEmpty())
            continue;
        const QStringList cols = line.split(QLatin1Char(','));
        if (cols.size() < 2)
            continue;
        bool tOk = false;
        const double t = cols.at(0).trimmed().toDouble(&tOk);
        if (!tOk || !std::isfinite(t))
            continue;
        tsList.push_back(t);
        for (int c = 0; c < chCount; ++c) {
            double v = prevVals[c];
            if (c + 1 < cols.size()) {
                bool vOk = false;
                const double parsed = cols.at(c + 1).trimmed().toDouble(&vOk);
                if (vOk && std::isfinite(parsed)) {
                    v = parsed;
                    prevVals[c] = v;
                }
            }
            valList.push_back(v);
        }
    }

    if (tsList.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("No valid numeric waveform rows found in CSV");
        return false;
    }

    resetAll();
    m_playbackLimitActive = false;

    ScopeStreamSchema schema;
    schema.streamId = 0;
    schema.streamName = QStringLiteral("CSV Replay");
    for (int c = 0; c < chCount; ++c) {
        ScopeChannelSpec spec;
        spec.name = chNames.at(c);
        spec.groupName = QStringLiteral("Group 1");
        schema.channels.push_back(spec);
    }
    configureStream(schema);

    ScopeSampleBatch batch;
    batch.streamId = 0;
    batch.channelCount = static_cast<uint16_t>(chCount);
    batch.frameCount = static_cast<uint32_t>(tsList.size());
    batch.timestampsSec = std::move(tsList);
    batch.values = std::move(valList);
    pushBatch(std::move(batch));

    m_followLive = false;
    const double t0 = earliestTimeSec();
    const double t1 = latestTimeSec();
    m_xMin = t0;
    m_xMax = (t1 > t0 + 1e-6) ? t1 : (t0 + 1.0);

    emit axesChanged();
    emit dataUpdated();
    return true;
}
