#include "SerialLogModel.h"
#include "core/ProtocolUtils.h"

#include <algorithm>

namespace {

bool entryHasAnsi(const SerialLogEntry &entry)
{
    if (!entry.hasRawBytes)
        return false;
    if (!entry.hasAnsiCached) {
        entry.hasAnsiValue = ProtocolUtils::hasAnsiEscape(entry.rawBytes);
        entry.hasAnsiCached = true;
    }
    return entry.hasAnsiValue;
}

const QString &entryPlainText(const SerialLogEntry &entry)
{
    if (!entry.plainCached) {
        entry.cachedPlain = entry.hasRawBytes
            ? ProtocolUtils::formatTerminalPlainText(entry.rawBytes)
            : entry.message;
        entry.plainCached = true;
    }
    return entry.cachedPlain;
}

bool isHiddenAnsiControlOnly(const SerialLogEntry &entry, const QString &viewMode)
{
    return viewMode == QStringLiteral("ASCII")
        && entry.hasRawBytes
        && entryHasAnsi(entry)
        && entryPlainText(entry).isEmpty();
}

} // namespace

SerialLogModel::SerialLogModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int SerialLogModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_visibleIds.size());
}

QVariant SerialLogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_visibleIds.size()))
        return QVariant();

    const int row = index.row();
    const int entryIdx = static_cast<int>(m_visibleIds[static_cast<size_t>(row)] - m_baseSeq);
    if (entryIdx < 0 || entryIdx >= static_cast<int>(m_entries.size()))
        return QVariant();

    const SerialLogEntry &entry = m_entries[static_cast<size_t>(entryIdx)];

    switch (role) {
    case TimestampRole:
        return entry.timestamp;
    case TagRole:
        return entry.tag;
    case DisplayTextRole:
        return formatPayload(entry, m_viewMode);
    case HexTextRole:
        return entry.hasRawBytes ? ProtocolUtils::formatHex(entry.rawBytes) : entry.message;
    case AsciiTextRole:
        return entryPlainText(entry);
    case ByteLengthRole:
        return entry.hasRawBytes ? entry.rawBytes.size() : 0;
    case IsSearchHitRole:
        if (!m_hasActiveSearch || m_searchHitRows.isEmpty())
            return false;
        return std::binary_search(m_searchHitRows.cbegin(), m_searchHitRows.cend(), row);
    case IsCurrentHitRole:
        return currentHitRow() == row;
    case FormattedLineRole:
        return formatFullLine(entry, m_viewMode, m_showTimestamp);
    case StyledTextRole: {
        if (m_hasActiveSearch && !m_searchHitRows.isEmpty()
            && std::binary_search(m_searchHitRows.cbegin(), m_searchHitRows.cend(), row)) {
            const bool isCurrent = (currentHitRow() == row);
            const QString matchBg = isCurrent
                ? (m_darkTheme ? QStringLiteral("#FF9F0A") : QStringLiteral("#FFB300"))
                : (m_darkTheme ? QStringLiteral("#7A5C00") : QStringLiteral("#FFE57F"));
            const QString matchFg = isCurrent
                ? QStringLiteral("#000000")
                : (m_darkTheme ? QStringLiteral("#FFFFFF") : QStringLiteral("#000000"));
            if (!entry.hasRawBytes) {
                return ProtocolUtils::formatPlainHighlightedHtml(entry.message, m_searchRegex, matchBg, matchFg);
            }
            if (m_viewMode == QStringLiteral("HEX")) {
                return ProtocolUtils::formatPlainHighlightedHtml(
                    ProtocolUtils::formatHex(entry.rawBytes), m_searchRegex, matchBg, matchFg);
            }
            if (m_viewMode == QStringLiteral("BOTH")) {
                const QString hexHtml = ProtocolUtils::formatPlainHighlightedHtml(
                    ProtocolUtils::formatHex(entry.rawBytes), m_searchRegex, matchBg, matchFg);
                const QString asciiHtml = ProtocolUtils::formatTerminalHighlightedHtml(
                    entry.rawBytes, m_darkTheme, m_searchRegex, matchBg, matchFg);
                const QString muted = m_darkTheme ? QStringLiteral("#8E8E93") : QStringLiteral("#6E6E73");
                return QStringLiteral("<span style=\"color:%1;\">%2 \u00A0|\u00A0 </span>%3")
                    .arg(muted, hexHtml, asciiHtml);
            }
            const QString termHtml = ProtocolUtils::formatTerminalHighlightedHtml(
                entry.rawBytes, m_darkTheme, m_searchRegex, matchBg, matchFg);
            if (!termHtml.isEmpty() || entryHasAnsi(entry))
                return termHtml;
            return ProtocolUtils::formatPlainHighlightedHtml(
                ProtocolUtils::formatHex(entry.rawBytes), m_searchRegex, matchBg, matchFg);
        }
        return formatStyledPayload(entry, m_viewMode, m_darkTheme);
    }
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> SerialLogModel::roleNames() const
{
    return {
        { TimestampRole, "timestamp" },
        { TagRole, "tag" },
        { DisplayTextRole, "displayText" },
        { HexTextRole, "hexText" },
        { AsciiTextRole, "asciiText" },
        { ByteLengthRole, "byteLength" },
        { IsSearchHitRole, "isSearchHit" },
        { IsCurrentHitRole, "isCurrentHit" },
        { FormattedLineRole, "formattedLine" },
        { StyledTextRole, "styledText" }
    };
}

void SerialLogModel::setViewMode(const QString &mode)
{
    const QString normalized = mode.trimmed().toUpper();
    if (normalized != QStringLiteral("HEX")
        && normalized != QStringLiteral("ASCII")
        && normalized != QStringLiteral("BOTH")) {
        return;
    }
    if (m_viewMode == normalized)
        return;

    const bool wasAscii = (m_viewMode == QStringLiteral("ASCII"));
    const bool nowAscii = (normalized == QStringLiteral("ASCII"));
    m_viewMode = normalized;
    emit viewModeChanged();
    if (wasAscii != nowAscii) {
        rebuildVisible();
        return;
    }
    if (!m_visibleIds.empty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_visibleIds.size()) - 1),
                         { DisplayTextRole, StyledTextRole, FormattedLineRole });
    }
    if (m_hasActiveSearch)
        rebuildSearchHits(false);
}

void SerialLogModel::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;
    m_darkTheme = dark;
    emit darkThemeChanged();
    if (!m_visibleIds.empty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_visibleIds.size()) - 1),
                         { StyledTextRole });
    }
}

void SerialLogModel::setShowTimestamp(bool show)
{
    if (m_showTimestamp == show)
        return;
    m_showTimestamp = show;
    emit showTimestampChanged();
    if (!m_visibleIds.empty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_visibleIds.size()) - 1),
                         { FormattedLineRole });
    }
}

void SerialLogModel::setFilterRx(bool v)
{
    if (m_filterRx == v)
        return;
    m_filterRx = v;
    emit filterChanged();
    rebuildVisible();
}

void SerialLogModel::setFilterTx(bool v)
{
    if (m_filterTx == v)
        return;
    m_filterTx = v;
    emit filterChanged();
    rebuildVisible();
}

void SerialLogModel::setFilterErr(bool v)
{
    if (m_filterErr == v)
        return;
    m_filterErr = v;
    emit filterChanged();
    rebuildVisible();
}

void SerialLogModel::setFilterInfo(bool v)
{
    if (m_filterInfo == v)
        return;
    m_filterInfo = v;
    emit filterChanged();
    rebuildVisible();
}

void SerialLogModel::setPaused(bool p)
{
    if (m_paused == p)
        return;
    m_paused = p;
    emit pausedChanged();

    if (!m_paused && !m_pausedQueue.empty()) {
        QVector<SerialLogEntry> pending;
        pending.reserve(static_cast<int>(m_pausedQueue.size()));
        for (const auto &item : m_pausedQueue)
            pending.push_back(item);
        m_pausedQueue.clear();
        m_pausedRawBytes = 0;
        emit pausedNewCountChanged();
        appendBatchUnpaused(pending);
    }
}

void SerialLogModel::setSearchKeyword(const QString &kw)
{
    if (m_searchKeyword == kw)
        return;
    m_searchKeyword = kw;
    compileSearchRegex();
    emit searchChanged();
    rebuildSearchHits(true);
}

void SerialLogModel::setSearchCaseSensitive(bool v)
{
    if (m_searchCaseSensitive == v)
        return;
    m_searchCaseSensitive = v;
    compileSearchRegex();
    emit searchChanged();
    rebuildSearchHits(true);
}

void SerialLogModel::setSearchWholeWord(bool v)
{
    if (m_searchWholeWord == v)
        return;
    m_searchWholeWord = v;
    compileSearchRegex();
    emit searchChanged();
    rebuildSearchHits(true);
}

int SerialLogModel::currentHitRow() const
{
    if (m_searchCurrentIndex < 0 || m_searchCurrentIndex >= m_searchHitRows.size())
        return -1;
    return m_searchHitRows.at(m_searchCurrentIndex);
}

void SerialLogModel::setMaxEntries(int maxVal)
{
    const int clamped = qBound(500, maxVal, 100000);
    if (m_maxEntries == clamped)
        return;
    m_maxEntries = clamped;
    emit maxEntriesChanged();

    if (static_cast<int>(m_entries.size()) > m_maxEntries) {
        const int overflow = static_cast<int>(m_entries.size()) - m_maxEntries;
        for (int i = 0; i < overflow; ++i) {
            m_totalRawBytes -= m_entries.front().rawBytes.size() + m_entries.front().message.size() * 2;
            m_entries.pop_front();
        }
        if (m_totalRawBytes < 0)
            m_totalRawBytes = 0;
        m_baseSeq += overflow;
        m_droppedCount += overflow;
        emit droppedCountChanged();
        rebuildVisible();
    }
}

void SerialLogModel::appendEntry(const SerialLogEntry &entry)
{
    QVector<SerialLogEntry> batch;
    batch.push_back(entry);
    appendEntries(batch);
}

void SerialLogModel::appendEntries(const QVector<SerialLogEntry> &batch)
{
    if (batch.isEmpty())
        return;

    if (m_paused) {
        constexpr qint64 kMaxPausedBytes = 64LL * 1024LL * 1024LL;
        int droppedNow = 0;
        for (const auto &entry : batch) {
            const qint64 eb = static_cast<qint64>(entry.rawBytes.size()) + static_cast<qint64>(entry.message.size()) * 2;
            while (!m_pausedQueue.empty()
                   && (static_cast<int>(m_pausedQueue.size()) >= m_maxEntries
                       || (m_pausedRawBytes + eb > kMaxPausedBytes && m_pausedQueue.size() >= 256))) {
                m_pausedRawBytes -= static_cast<qint64>(m_pausedQueue.front().rawBytes.size())
                                    + static_cast<qint64>(m_pausedQueue.front().message.size()) * 2;
                m_pausedQueue.pop_front();
                ++droppedNow;
            }
            if (m_pausedRawBytes < 0)
                m_pausedRawBytes = 0;
            m_pausedQueue.push_back(entry);
            m_pausedRawBytes += eb;
        }
        if (droppedNow > 0) {
            m_droppedCount += droppedNow;
            emit droppedCountChanged();
        }
        emit pausedNewCountChanged();
        return;
    }

    appendBatchUnpaused(batch);
}

void SerialLogModel::appendBatchUnpaused(const QVector<SerialLogEntry> &batch)
{
    if (batch.isEmpty())
        return;

    constexpr qint64 kMaxBufferBytes = 64LL * 1024LL * 1024LL;
    auto entryBytes = [](const SerialLogEntry &e) -> qint64 {
        return static_cast<qint64>(e.rawBytes.size()) + static_cast<qint64>(e.message.size()) * 2;
    };

    qint64 incomingBytes = 0;
    for (const auto &e : batch)
        incomingBytes += entryBytes(e);

    const int incoming = batch.size();
    const int currentTotal = static_cast<int>(m_entries.size());
    int overflow = qMax(0, (currentTotal + incoming) - m_maxEntries);

    // Enforce 64 MB memory ceiling even when individual lines are wide (e.g. 4-8 KB)
    if (m_totalRawBytes + incomingBytes > kMaxBufferBytes) {
        qint64 projected = m_totalRawBytes + incomingBytes;
        for (int i = 0; i < overflow && i < currentTotal; ++i)
            projected -= entryBytes(m_entries[static_cast<size_t>(i)]);
        while (projected > kMaxBufferBytes && overflow < currentTotal && (currentTotal - overflow + incoming) > 256) {
            projected -= entryBytes(m_entries[static_cast<size_t>(overflow)]);
            ++overflow;
        }
    }

    if (overflow >= currentTotal && overflow > 0) {
        // Incoming batch alone replaces the entire buffer
        m_entries.clear();
        m_totalRawBytes = 0;
        m_baseSeq = 0;
        const int batchStart = (incoming > m_maxEntries) ? (incoming - m_maxEntries) : 0;
        for (int i = batchStart; i < incoming; ++i) {
            m_entries.push_back(batch.at(i));
            m_totalRawBytes += entryBytes(batch.at(i));
        }

        m_droppedCount += overflow;
        emit droppedCountChanged();
        rebuildVisible();
        return;
    }

    bool searchChangedFlag = false;

    if (overflow > 0) {
        // O(batch) incremental ring-buffer trim: NO beginResetModel() full-table rebuild!
        for (int i = 0; i < overflow; ++i) {
            m_totalRawBytes -= entryBytes(m_entries.front());
            m_entries.pop_front();
        }
        if (m_totalRawBytes < 0)
            m_totalRawBytes = 0;
        m_baseSeq += overflow;

        const auto cutIt = std::lower_bound(m_visibleIds.cbegin(), m_visibleIds.cend(), m_baseSeq);
        const int removeVis = static_cast<int>(cutIt - m_visibleIds.cbegin());
        if (removeVis > 0) {
            beginRemoveRows(QModelIndex(), 0, removeVis - 1);
            m_visibleIds.erase(m_visibleIds.begin(), m_visibleIds.begin() + removeVis);
            endRemoveRows();

            if (m_hasActiveSearch && !m_searchHitRows.isEmpty()) {
                QVector<int> shifted;
                shifted.reserve(m_searchHitRows.size());
                int droppedHits = 0;
                for (int r : m_searchHitRows) {
                    if (r >= removeVis)
                        shifted.push_back(r - removeVis);
                    else
                        ++droppedHits;
                }
                m_searchHitRows.swap(shifted);
                if (m_searchHitRows.isEmpty()) {
                    m_searchCurrentIndex = -1;
                } else {
                    m_searchCurrentIndex = qBound(0, m_searchCurrentIndex - droppedHits, m_searchHitRows.size() - 1);
                }
                searchChangedFlag = true;
            }
        }

        m_droppedCount += overflow;
        emit droppedCountChanged();
    }

    // Fast path: pure append with single beginInsertRows
    const qint64 baseEntryId = m_baseSeq + static_cast<qint64>(m_entries.size());
    QVector<qint64> newVisible;
    newVisible.reserve(incoming);
    for (int i = 0; i < incoming; ++i) {
        m_entries.push_back(batch.at(i));
        const SerialLogEntry &stored = m_entries.back();
        m_totalRawBytes += entryBytes(stored);
        if (passesTagFilter(stored.tag) && !isHiddenAnsiControlOnly(stored, m_viewMode))
            newVisible.push_back(baseEntryId + i);
    }

    if (!newVisible.isEmpty()) {
        const int firstRow = static_cast<int>(m_visibleIds.size());
        const int lastRow = firstRow + newVisible.size() - 1;
        beginInsertRows(QModelIndex(), firstRow, lastRow);
        for (qint64 id : newVisible)
            m_visibleIds.push_back(id);
        endInsertRows();

        if (m_hasActiveSearch) {
            for (int row = firstRow; row <= lastRow; ++row) {
                const int entryIdx = static_cast<int>(m_visibleIds[static_cast<size_t>(row)] - m_baseSeq);
                const SerialLogEntry &e = m_entries[static_cast<size_t>(entryIdx)];
                if (matchesSearch(e)) {
                    m_searchHitRows.push_back(row);
                    searchChangedFlag = true;
                }
            }
            if (searchChangedFlag && !m_searchHitRows.isEmpty() && m_searchCurrentIndex < 0)
                m_searchCurrentIndex = 0;
        }
    }

    if (searchChangedFlag)
        emit searchHitsChanged();
    emit countChanged();
}

bool SerialLogModel::updateLastRawEntry(const QString &tag, const QByteArray &rawBytes)
{
    if (m_paused || m_entries.empty())
        return false;
    SerialLogEntry &last = m_entries.back();
    if (!last.hasRawBytes || last.tag != tag)
        return false;

    m_totalRawBytes += static_cast<qint64>(rawBytes.size()) - static_cast<qint64>(last.rawBytes.size());
    if (m_totalRawBytes < 0)
        m_totalRawBytes = 0;
    last.rawBytes = rawBytes;
    last.hasAnsiCached = false;
    last.plainCached = false;
    last.cachedStyledMode = -1;

    const qint64 lastId = m_baseSeq + static_cast<qint64>(m_entries.size()) - 1;
    if (!m_visibleIds.empty() && m_visibleIds.back() == lastId) {
        const int visRow = static_cast<int>(m_visibleIds.size()) - 1;
        emit dataChanged(index(visRow), index(visRow), {
            DisplayTextRole,
            HexTextRole,
            AsciiTextRole,
            ByteLengthRole,
            FormattedLineRole,
            StyledTextRole
        });
    } else if (passesTagFilter(last.tag) && !isHiddenAnsiControlOnly(last, m_viewMode)) {
        const int newRow = static_cast<int>(m_visibleIds.size());
        beginInsertRows(QModelIndex(), newRow, newRow);
        m_visibleIds.push_back(lastId);
        endInsertRows();
        emit countChanged();
    }
    return true;
}

void SerialLogModel::clear()
{
    beginResetModel();
    m_entries.clear();
    m_pausedQueue.clear();
    m_visibleIds.clear();
    m_totalRawBytes = 0;
    m_pausedRawBytes = 0;
    m_baseSeq = 0;
    m_searchHitRows.clear();
    m_searchCurrentIndex = -1;
    m_droppedCount = 0;
    endResetModel();

    emit countChanged();
    emit droppedCountChanged();
    emit pausedNewCountChanged();
    emit searchHitsChanged();
}

void SerialLogModel::nextSearchHit()
{
    if (m_searchHitRows.isEmpty())
        return;
    const int prevRow = currentHitRow();
    m_searchCurrentIndex = (m_searchCurrentIndex + 1) % m_searchHitRows.size();
    const int nextRow = currentHitRow();

    const int visCount = static_cast<int>(m_visibleIds.size());
    if (prevRow >= 0 && prevRow < visCount)
        emit dataChanged(index(prevRow), index(prevRow), { IsCurrentHitRole, StyledTextRole });
    if (nextRow >= 0 && nextRow < visCount)
        emit dataChanged(index(nextRow), index(nextRow), { IsCurrentHitRole, StyledTextRole });
    emit searchHitsChanged();
    emit searchNavigated();
}

void SerialLogModel::prevSearchHit()
{
    if (m_searchHitRows.isEmpty())
        return;
    const int prevRow = currentHitRow();
    if (m_searchCurrentIndex <= 0)
        m_searchCurrentIndex = m_searchHitRows.size() - 1;
    else
        m_searchCurrentIndex -= 1;
    const int nextRow = currentHitRow();

    const int visCount = static_cast<int>(m_visibleIds.size());
    if (prevRow >= 0 && prevRow < visCount)
        emit dataChanged(index(prevRow), index(prevRow), { IsCurrentHitRole, StyledTextRole });
    if (nextRow >= 0 && nextRow < visCount)
        emit dataChanged(index(nextRow), index(nextRow), { IsCurrentHitRole, StyledTextRole });
    emit searchHitsChanged();
    emit searchNavigated();
}

QString SerialLogModel::formattedLineAt(int row) const
{
    if (row < 0 || row >= static_cast<int>(m_visibleIds.size()))
        return QString();
    const int entryIdx = static_cast<int>(m_visibleIds[static_cast<size_t>(row)] - m_baseSeq);
    const SerialLogEntry &entry = m_entries[static_cast<size_t>(entryIdx)];
    return formatFullLine(entry, m_viewMode, m_showTimestamp);
}

QString SerialLogModel::copyRangeText(int startRow, int endRow, bool plainDisplayOnly) const
{
    const int total = static_cast<int>(m_visibleIds.size());
    if (total <= 0)
        return QString();
    int lo = qMax(0, qMin(startRow, endRow));
    int hi = qMin(total - 1, qMax(startRow, endRow));
    if (lo > hi)
        return QString();
    constexpr int kMaxCopyRows = 5000;
    if (hi - lo + 1 > kMaxCopyRows)
        hi = lo + kMaxCopyRows - 1;

    QStringList lines;
    lines.reserve(hi - lo + 1);
    for (int i = lo; i <= hi; ++i) {
        const int entryIdx = static_cast<int>(m_visibleIds[static_cast<size_t>(i)] - m_baseSeq);
        if (entryIdx < 0 || entryIdx >= static_cast<int>(m_entries.size()))
            continue;
        const SerialLogEntry &entry = m_entries[static_cast<size_t>(entryIdx)];
        if (plainDisplayOnly) {
            const QString body = formatPayload(entry, m_viewMode);
            if (m_showTimestamp && !entry.timestamp.isEmpty())
                lines.append(entry.timestamp + QLatin1Char(' ') + body);
            else
                lines.append(body);
        } else {
            lines.append(formatFullLine(entry, m_viewMode, m_showTimestamp));
        }
    }
    return lines.join(QLatin1Char('\n'));
}

QString SerialLogModel::allVisibleText(int maxLines) const
{
    const int total = static_cast<int>(m_visibleIds.size());
    const int start = (maxLines > 0 && total > maxLines) ? (total - maxLines) : 0;
    QStringList lines;
    lines.reserve(total - start);
    for (int i = start; i < total; ++i) {
        const int entryIdx = static_cast<int>(m_visibleIds[static_cast<size_t>(i)] - m_baseSeq);
        const SerialLogEntry &entry = m_entries[static_cast<size_t>(entryIdx)];
        lines.append(formatFullLine(entry, m_viewMode, m_showTimestamp));
    }
    return lines.join(QLatin1Char('\n'));
}

QVector<SerialLogEntry> SerialLogModel::snapshotEntries() const
{
    QVector<SerialLogEntry> out;
    out.reserve(static_cast<int>(m_entries.size() + m_pausedQueue.size()));
    for (const auto &e : m_entries)
        out.push_back(e);
    for (const auto &e : m_pausedQueue)
        out.push_back(e);
    return out;
}

QString SerialLogModel::formatPayload(const SerialLogEntry &entry, const QString &viewMode)
{
    if (!entry.hasRawBytes)
        return entry.message;

    if (viewMode == QStringLiteral("HEX"))
        return ProtocolUtils::formatHex(entry.rawBytes);

    const QString &ascii = entryPlainText(entry);
    if (viewMode == QStringLiteral("BOTH"))
        return ProtocolUtils::formatHex(entry.rawBytes) + QStringLiteral("  |  ") + ascii;

    if (ascii.isEmpty() && entryHasAnsi(entry))
        return QString();
    if (ascii.isEmpty() && !entry.rawBytes.isEmpty())
        return ProtocolUtils::formatHex(entry.rawBytes);
    return ascii;
}

QString SerialLogModel::formatStyledPayload(const SerialLogEntry &entry, const QString &viewMode, bool darkTheme)
{
    if (!entry.hasRawBytes || viewMode == QStringLiteral("HEX") || !entryHasAnsi(entry))
        return QString();

    const bool isBoth = (viewMode == QStringLiteral("BOTH"));
    const int modeKey = (isBoth ? 2 : 0) + (darkTheme ? 1 : 0);
    if (entry.cachedStyledMode == modeKey)
        return entry.cachedStyled;

    const QString styled = ProtocolUtils::formatTerminalStyledText(entry.rawBytes, darkTheme);
    if (styled.isEmpty()) {
        entry.cachedStyledMode = modeKey;
        entry.cachedStyled.clear();
        return QString();
    }

    if (isBoth) {
        const QString hex = ProtocolUtils::formatHex(entry.rawBytes);
        const QString muted = darkTheme ? QStringLiteral("#8E8E93") : QStringLiteral("#6E6E73");
        entry.cachedStyled = QStringLiteral("<font color=\"%1\">%2 \u00A0|\u00A0 </font>%3").arg(muted, hex, styled);
    } else {
        entry.cachedStyled = styled;
    }
    entry.cachedStyledMode = modeKey;
    return entry.cachedStyled;
}

QString SerialLogModel::formatFullLine(const SerialLogEntry &entry, const QString &viewMode, bool showTimestamp)
{
    QString out;
    if (showTimestamp && !entry.timestamp.isEmpty())
        out += QStringLiteral("[%1] ").arg(entry.timestamp);
    out += QStringLiteral("[%1] ").arg(entry.tag);
    out += formatPayload(entry, viewMode);
    return out;
}

bool SerialLogModel::passesTagFilter(const QString &tag) const
{
    if (tag == QStringLiteral("RX"))
        return m_filterRx;
    if (tag == QStringLiteral("TX"))
        return m_filterTx;
    if (tag == QStringLiteral("ERR"))
        return m_filterErr;
    if (tag == QStringLiteral("INFO"))
        return m_filterInfo;
    return true;
}

void SerialLogModel::compileSearchRegex()
{
    m_searchTrimmed = m_searchKeyword.trimmed();
    if (m_searchTrimmed.isEmpty()) {
        m_hasActiveSearch = false;
        m_searchRegex = QRegularExpression();
        return;
    }

    QString pattern = QRegularExpression::escape(m_searchTrimmed);
    if (m_searchWholeWord)
        pattern = QStringLiteral("\\b") + pattern + QStringLiteral("\\b");

    QRegularExpression::PatternOptions opts = QRegularExpression::NoPatternOption;
    if (!m_searchCaseSensitive)
        opts |= QRegularExpression::CaseInsensitiveOption;

    m_searchRegex = QRegularExpression(pattern, opts);
    m_hasActiveSearch = m_searchRegex.isValid();
}

bool SerialLogModel::matchesSearch(const SerialLogEntry &entry) const
{
    if (!m_hasActiveSearch)
        return false;
    const QString text = formatPayload(entry, m_viewMode);
    if (!m_searchWholeWord)
        return text.contains(m_searchTrimmed, m_searchCaseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
    return m_searchRegex.match(text).hasMatch();
}

void SerialLogModel::rebuildVisible()
{
    beginResetModel();
    m_visibleIds.clear();
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        const SerialLogEntry &e = m_entries[static_cast<size_t>(i)];
        if (passesTagFilter(e.tag) && !isHiddenAnsiControlOnly(e, m_viewMode))
            m_visibleIds.push_back(m_baseSeq + i);
    }
    endResetModel();

    emit countChanged();
    rebuildSearchHits(false);
}

void SerialLogModel::rebuildSearchHits(bool resetCurrent)
{
    m_searchHitRows.clear();
    const int visCount = static_cast<int>(m_visibleIds.size());
    if (m_hasActiveSearch) {
        for (int row = 0; row < visCount; ++row) {
            const int entryIdx = static_cast<int>(m_visibleIds[static_cast<size_t>(row)] - m_baseSeq);
            const SerialLogEntry &entry = m_entries[static_cast<size_t>(entryIdx)];
            if (matchesSearch(entry))
                m_searchHitRows.push_back(row);
        }
    }

    if (m_searchHitRows.isEmpty()) {
        m_searchCurrentIndex = -1;
    } else if (resetCurrent || m_searchCurrentIndex < 0 || m_searchCurrentIndex >= m_searchHitRows.size()) {
        m_searchCurrentIndex = 0;
    }

    if (visCount > 0) {
        emit dataChanged(index(0), index(visCount - 1),
                         { IsSearchHitRole, IsCurrentHitRole, StyledTextRole });
    }
    emit searchHitsChanged();
    if (resetCurrent)
        emit searchNavigated();
}
