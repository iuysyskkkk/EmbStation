#ifndef SERIALLOGMODEL_H
#define SERIALLOGMODEL_H

#include <QAbstractListModel>
#include <QByteArray>
#include <QRegularExpression>
#include <QString>
#include <QVector>
#include <deque>

struct SerialLogEntry {
    QString timestamp;
    QString tag;         // "RX", "TX", "ERR", "INFO"
    QByteArray rawBytes; // present for RX / TX frames
    QString message;     // present for INFO / ERR or fallback text
    bool hasRawBytes = false;

    // Lazy per-entry render cache to avoid re-parsing ANSI/UTF-8 on every QML delegate read
    mutable bool hasAnsiCached = false;
    mutable bool hasAnsiValue = false;
    mutable bool plainCached = false;
    mutable QString cachedPlain;
    mutable int cachedStyledMode = -1; // 0=ASCII light, 1=ASCII dark, 2=BOTH light, 3=BOTH dark
    mutable QString cachedStyled;
};
Q_DECLARE_METATYPE(SerialLogEntry)
Q_DECLARE_METATYPE(QVector<SerialLogEntry>)

class SerialLogModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY darkThemeChanged)
    Q_PROPERTY(bool showTimestamp READ showTimestamp WRITE setShowTimestamp NOTIFY showTimestampChanged)
    Q_PROPERTY(bool filterRx READ filterRx WRITE setFilterRx NOTIFY filterChanged)
    Q_PROPERTY(bool filterTx READ filterTx WRITE setFilterTx NOTIFY filterChanged)
    Q_PROPERTY(bool filterErr READ filterErr WRITE setFilterErr NOTIFY filterChanged)
    Q_PROPERTY(bool filterInfo READ filterInfo WRITE setFilterInfo NOTIFY filterChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(int pausedNewCount READ pausedNewCount NOTIFY pausedNewCountChanged)
    Q_PROPERTY(QString searchKeyword READ searchKeyword WRITE setSearchKeyword NOTIFY searchChanged)
    Q_PROPERTY(bool searchCaseSensitive READ searchCaseSensitive WRITE setSearchCaseSensitive NOTIFY searchChanged)
    Q_PROPERTY(bool searchWholeWord READ searchWholeWord WRITE setSearchWholeWord NOTIFY searchChanged)
    Q_PROPERTY(int searchHitCount READ searchHitCount NOTIFY searchHitsChanged)
    Q_PROPERTY(int searchCurrentIndex READ searchCurrentIndex NOTIFY searchHitsChanged)
    Q_PROPERTY(int currentHitRow READ currentHitRow NOTIFY searchHitsChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    Q_PROPERTY(int droppedCount READ droppedCount NOTIFY droppedCountChanged)
    Q_PROPERTY(int maxEntries READ maxEntries WRITE setMaxEntries NOTIFY maxEntriesChanged)

public:
    enum Roles {
        TimestampRole = Qt::UserRole + 1,
        TagRole,
        DisplayTextRole,
        HexTextRole,
        AsciiTextRole,
        ByteLengthRole,
        IsSearchHitRole,
        IsCurrentHitRole,
        FormattedLineRole,
        StyledTextRole
    };

    explicit SerialLogModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString viewMode() const { return m_viewMode; }
    void setViewMode(const QString &mode);

    bool darkTheme() const { return m_darkTheme; }
    void setDarkTheme(bool dark);

    bool showTimestamp() const { return m_showTimestamp; }
    void setShowTimestamp(bool show);

    bool filterRx() const { return m_filterRx; }
    void setFilterRx(bool v);

    bool filterTx() const { return m_filterTx; }
    void setFilterTx(bool v);

    bool filterErr() const { return m_filterErr; }
    void setFilterErr(bool v);

    bool filterInfo() const { return m_filterInfo; }
    void setFilterInfo(bool v);

    bool paused() const { return m_paused; }
    void setPaused(bool p);
    int pausedNewCount() const { return static_cast<int>(m_pausedQueue.size()); }

    QString searchKeyword() const { return m_searchKeyword; }
    void setSearchKeyword(const QString &kw);

    bool searchCaseSensitive() const { return m_searchCaseSensitive; }
    void setSearchCaseSensitive(bool v);

    bool searchWholeWord() const { return m_searchWholeWord; }
    void setSearchWholeWord(bool v);

    int searchHitCount() const { return m_searchHitRows.size(); }
    int searchCurrentIndex() const { return m_searchCurrentIndex; }
    int currentHitRow() const;

    int count() const { return static_cast<int>(m_visibleIds.size()); }
    int totalCount() const { return static_cast<int>(m_entries.size()); }
    int droppedCount() const { return m_droppedCount; }

    int maxEntries() const { return m_maxEntries; }
    void setMaxEntries(int maxVal);

    void appendEntry(const SerialLogEntry &entry);
    void appendEntries(const QVector<SerialLogEntry> &batch);
    bool updateLastRawEntry(const QString &tag, const QByteArray &rawBytes);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void nextSearchHit();
    Q_INVOKABLE void prevSearchHit();
    Q_INVOKABLE QString formattedLineAt(int row) const;
    Q_INVOKABLE QString copyRangeText(int startRow, int endRow, bool plainDisplayOnly = false) const;
    Q_INVOKABLE QString allVisibleText(int maxLines = 2000) const;

    QVector<SerialLogEntry> snapshotEntries() const;
    static QString formatPayload(const SerialLogEntry &entry, const QString &viewMode);
    static QString formatStyledPayload(const SerialLogEntry &entry, const QString &viewMode, bool darkTheme);
    static QString formatFullLine(const SerialLogEntry &entry, const QString &viewMode, bool showTimestamp);

signals:
    void viewModeChanged();
    void darkThemeChanged();
    void showTimestampChanged();
    void filterChanged();
    void pausedChanged();
    void pausedNewCountChanged();
    void searchChanged();
    void searchHitsChanged();
    void searchNavigated();
    void countChanged();
    void droppedCountChanged();
    void maxEntriesChanged();

private:
    bool passesTagFilter(const QString &tag) const;
    void compileSearchRegex();
    bool matchesSearch(const SerialLogEntry &entry) const;
    void rebuildVisible();
    void rebuildSearchHits(bool resetCurrent);
    void appendBatchUnpaused(const QVector<SerialLogEntry> &batch);

    std::deque<SerialLogEntry> m_entries;
    std::deque<SerialLogEntry> m_pausedQueue;
    std::deque<qint64> m_visibleIds;
    qint64 m_baseSeq = 0;
    QVector<int> m_searchHitRows;

    QString m_viewMode = QStringLiteral("ASCII");
    bool m_darkTheme = true;
    bool m_showTimestamp = true;
    bool m_filterRx = true;
    bool m_filterTx = true;
    bool m_filterErr = true;
    bool m_filterInfo = true;
    bool m_paused = false;

    QString m_searchKeyword;
    QString m_searchTrimmed;
    bool m_searchCaseSensitive = false;
    bool m_searchWholeWord = false;
    QRegularExpression m_searchRegex;
    bool m_hasActiveSearch = false;
    int m_searchCurrentIndex = -1;

    int m_maxEntries = 10000;
    qint64 m_totalRawBytes = 0;
    qint64 m_pausedRawBytes = 0;
    int m_droppedCount = 0;
};

#endif // SERIALLOGMODEL_H
