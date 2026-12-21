#include "SerialLogModel.h"
#include "core/ProtocolUtils.h"

#include <algorithm>

namespace {

bool isHiddenAnsiControlOnly(const SerialLogEntry &entry, const QString &viewMode)
{
    return viewMode == QStringLiteral("ASCII")
        && entry.hasRawBytes
        && ProtocolUtils::hasAnsiEscape(entry.rawBytes)
        && ProtocolUtils::formatTerminalPlainText(entry.rawBytes).isEmpty();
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
    return m_visibleIndices.size();
}

QVariant SerialLogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleIndices.size())
        return QVariant();

    const int row = index.row();
    const int entryIdx = m_visibleIndices.at(row);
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
        return entry.hasRawBytes ? ProtocolUtils::formatTerminalPlainText(entry.rawBytes) : entry.message;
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
            if (!termHtml.isEmpty() || ProtocolUtils::hasAnsiEscape(entry.rawBytes))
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
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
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
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
                         { StyledTextRole });
    }
}

void SerialLogModel::setShowTimestamp(bool show)
{
    if (m_showTimestamp == show)
        return;
    m_showTimestamp = show;
    emit showTimestampChanged();
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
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
        for (int i = 0; i < overflow; ++i)
            m_entries.pop_front();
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
        int droppedNow = 0;
        for (const auto &entry : batch) {
            if (static_cast<int>(m_pausedQueue.size()) >= m_maxEntries) {
                m_pausedQueue.pop_front();
                ++droppedNow;
            }
            m_pausedQueue.push_back(entry);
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

    const int incoming = batch.size();
    const int currentTotal = static_cast<int>(m_entries.size());
    const int overflow = (currentTotal + incoming) - m_maxEntries;

    if (overflow > 0) {
        // Trim front and rebuild visible indices once cleanly
        const int toPop = qMin(overflow, currentTotal);
        for (int i = 0; i < toPop; ++i)
            m_entries.pop_front();

        int batchStart = 0;
        if (incoming > m_maxEntries)
            batchStart = incoming - m_maxEntries;

        for (int i = batchStart; i < incoming; ++i)
            m_entries.push_back(batch.at(i));

        m_droppedCount += overflow;
        emit droppedCountChanged();
        rebuildVisible();
        return;
    }

    // Fast path: pure append with single beginInsertRows
    const int baseEntryIdx = currentTotal;
    QVector<int> newVisible;
    newVisible.reserve(incoming);
    for (int i = 0; i < incoming; ++i) {
        m_entries.push_back(batch.at(i));
        if (passesTagFilter(batch.at(i).tag) && !isHiddenAnsiControlOnly(batch.at(i), m_viewMode))
            newVisible.push_back(baseEntryIdx + i);
    }

    if (!newVisible.isEmpty()) {
        const int firstRow = m_visibleIndices.size();
        const int lastRow = firstRow + newVisible.size() - 1;
        beginInsertRows(QModelIndex(), firstRow, lastRow);
        for (int idx : newVisible)
            m_visibleIndices.push_back(idx);
        endInsertRows();

        if (m_hasActiveSearch) {
            bool addedHits = false;
            for (int row = firstRow; row <= lastRow; ++row) {
                const SerialLogEntry &e = m_entries[static_cast<size_t>(m_visibleIndices.at(row))];
                if (matchesSearch(e)) {
                    m_searchHitRows.push_back(row);
                    addedHits = true;
                }
            }
            if (addedHits) {
                if (m_searchCurrentIndex < 0)
                    m_searchCurrentIndex = 0;
                emit searchHitsChanged();
            }
        }
    }

    emit countChanged();
}

bool SerialLogModel::updateLastRawEntry(const QString &tag, const QByteArray &rawBytes)
{
    if (m_paused || m_entries.empty())
        return false;
    SerialLogEntry &last = m_entries.back();
    if (!last.hasRawBytes || last.tag != tag)
        return false;

    last.rawBytes = rawBytes;
    const int lastEntryIdx = static_cast<int>(m_entries.size()) - 1;
    if (!m_visibleIndices.isEmpty() && m_visibleIndices.back() == lastEntryIdx) {
        const int visRow = m_visibleIndices.size() - 1;
        emit dataChanged(index(visRow), index(visRow), {
            DisplayTextRole,
            HexTextRole,
            AsciiTextRole,
            ByteLengthRole,
            FormattedLineRole,
            StyledTextRole
        });
    }
    return true;
}

void SerialLogModel::clear()
{
    beginResetModel();
    m_entries.clear();
    m_pausedQueue.clear();
    m_visibleIndices.clear();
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

    if (prevRow >= 0 && prevRow < m_visibleIndices.size())
        emit dataChanged(index(prevRow), index(prevRow), { IsCurrentHitRole, StyledTextRole });
    if (nextRow >= 0 && nextRow < m_visibleIndices.size())
        emit dataChanged(index(nextRow), index(nextRow), { IsCurrentHitRole, StyledTextRole });
    emit searchHitsChanged();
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

    if (prevRow >= 0 && prevRow < m_visibleIndices.size())
        emit dataChanged(index(prevRow), index(prevRow), { IsCurrentHitRole, StyledTextRole });
    if (nextRow >= 0 && nextRow < m_visibleIndices.size())
        emit dataChanged(index(nextRow), index(nextRow), { IsCurrentHitRole, StyledTextRole });
    emit searchHitsChanged();
}

QString SerialLogModel::formattedLineAt(int row) const
{
    if (row < 0 || row >= m_visibleIndices.size())
        return QString();
    const SerialLogEntry &entry = m_entries[static_cast<size_t>(m_visibleIndices.at(row))];
    return formatFullLine(entry, m_viewMode, m_showTimestamp);
}

QString SerialLogModel::allVisibleText(int maxLines) const
{
    const int total = m_visibleIndices.size();
    const int start = (maxLines > 0 && total > maxLines) ? (total - maxLines) : 0;
    QStringList lines;
    lines.reserve(total - start);
    for (int i = start; i < total; ++i) {
        const SerialLogEntry &entry = m_entries[static_cast<size_t>(m_visibleIndices.at(i))];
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

    const QString hex = ProtocolUtils::formatHex(entry.rawBytes);
    if (viewMode == QStringLiteral("HEX"))
        return hex;

    const QString ascii = ProtocolUtils::formatTerminalPlainText(entry.rawBytes);
    if (viewMode == QStringLiteral("BOTH"))
        return hex + QStringLiteral("  |  ") + ascii;

    if (ascii.isEmpty() && ProtocolUtils::hasAnsiEscape(entry.rawBytes))
        return QString();
    return ascii.isEmpty() ? hex : ascii;
}

QString SerialLogModel::formatStyledPayload(const SerialLogEntry &entry, const QString &viewMode, bool darkTheme)
{
    if (!entry.hasRawBytes || viewMode == QStringLiteral("HEX") || !ProtocolUtils::hasAnsiEscape(entry.rawBytes))
        return QString();

    const QString styled = ProtocolUtils::formatTerminalStyledText(entry.rawBytes, darkTheme);
    if (styled.isEmpty())
        return QString();

    if (viewMode == QStringLiteral("BOTH")) {
        const QString hex = ProtocolUtils::formatHex(entry.rawBytes);
        const QString muted = darkTheme ? QStringLiteral("#8E8E93") : QStringLiteral("#6E6E73");
        return QStringLiteral("<font color=\"%1\">%2 \u00A0|\u00A0 </font>%3").arg(muted, hex, styled);
    }

    return styled;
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
    const QString trimmed = m_searchKeyword.trimmed();
    if (trimmed.isEmpty()) {
        m_hasActiveSearch = false;
        m_searchRegex = QRegularExpression();
        return;
    }

    QString pattern = QRegularExpression::escape(trimmed);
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
    return m_searchRegex.match(text).hasMatch();
}

void SerialLogModel::rebuildVisible()
{
    beginResetModel();
    m_visibleIndices.clear();
    m_visibleIndices.reserve(static_cast<int>(m_entries.size()));
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        const SerialLogEntry &e = m_entries[static_cast<size_t>(i)];
        if (passesTagFilter(e.tag) && !isHiddenAnsiControlOnly(e, m_viewMode))
            m_visibleIndices.push_back(i);
    }
    endResetModel();

    emit countChanged();
    rebuildSearchHits(false);
}

void SerialLogModel::rebuildSearchHits(bool resetCurrent)
{
    m_searchHitRows.clear();
    if (m_hasActiveSearch) {
        for (int row = 0; row < m_visibleIndices.size(); ++row) {
            const SerialLogEntry &entry = m_entries[static_cast<size_t>(m_visibleIndices.at(row))];
            if (matchesSearch(entry))
                m_searchHitRows.push_back(row);
        }
    }

    if (m_searchHitRows.isEmpty()) {
        m_searchCurrentIndex = -1;
    } else if (resetCurrent || m_searchCurrentIndex < 0 || m_searchCurrentIndex >= m_searchHitRows.size()) {
        m_searchCurrentIndex = 0;
    }

    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
                         { IsSearchHitRole, IsCurrentHitRole, StyledTextRole });
    }
    emit searchHitsChanged();
}
