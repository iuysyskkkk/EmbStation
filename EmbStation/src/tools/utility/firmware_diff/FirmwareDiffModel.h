#ifndef FIRMWAREDIFFMODEL_H
#define FIRMWAREDIFFMODEL_H

#include "FirmwareImage.h"

#include <QAbstractListModel>
#include <QVector>

struct FirmwareDiffStats {
    int totalRows = 0;
    int diffRows = 0;
    int diffBlocks = 0;
    quint64 comparedBytes = 0;
    quint64 sameBytes = 0;
    quint64 modifiedBytes = 0;
    quint64 leftOnlyBytes = 0;
    quint64 rightOnlyBytes = 0;
    double identicalPercent = 0.0;
};

class FirmwareDiffModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(bool diffOnly READ diffOnly WRITE setDiffOnly NOTIFY diffOnlyChanged)
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY darkThemeChanged)
    Q_PROPERTY(int groupSize READ groupSize WRITE setGroupSize NOTIFY displayFormatChanged)
    Q_PROPERTY(bool littleEndian READ littleEndian WRITE setLittleEndian NOTIFY displayFormatChanged)
    Q_PROPERTY(QString hexColumnHeader READ hexColumnHeader NOTIFY displayFormatChanged)

public:
    enum Roles {
        AddressRole = Qt::UserRole + 1,
        AddressNumRole,
        RowKindRole,      // "SAME", "MODIFIED", "LEFT_ONLY", "RIGHT_ONLY", "MIXED"
        HasDiffRole,
        LeftHexHtmlRole,
        RightHexHtmlRole,
        LeftAsciiHtmlRole,
        RightAsciiHtmlRole,
        DiffByteCountRole
    };

    explicit FirmwareDiffModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void clear();
    FirmwareDiffStats computeDiff(const FirmwareImage &left, const FirmwareImage &right);

    bool diffOnly() const { return m_diffOnly; }
    void setDiffOnly(bool v);

    bool darkTheme() const { return m_darkTheme; }
    void setDarkTheme(bool dark);

    int groupSize() const { return m_groupSize; }
    void setGroupSize(int bytes); // 1, 2, or 4

    bool littleEndian() const { return m_littleEndian; }
    void setLittleEndian(bool le);

    QString hexColumnHeader() const;

    // Navigation helpers (return visible row index, or -1 if none)
    int nextDiffRow(int currentVisibleRow) const;
    int prevDiffRow(int currentVisibleRow) const;
    int findRowForAddress(quint32 address) const;

    // Inspection details for a clicked visible row
    QVariantMap rowDetail(int visibleRow) const;

    // Address range helpers for row / contiguous diff-block sync
    bool rowAddressBounds(int visibleRow, quint32 *outStartAddr, quint32 *outEndAddr) const;
    bool diffBlockBoundsForRow(int visibleRow, quint32 *outStartAddr, quint32 *outEndAddr) const;

    enum RowKind : quint8 {
        KindSame = 0,
        KindModified = 1,
        KindLeftOnly = 2,
        KindRightOnly = 3,
        KindMixed = 4
    };

    struct DiffRow {
        quint32 address = 0;
        quint8 leftBytes[16] = {};
        quint8 rightBytes[16] = {};
        quint16 leftMask = 0;
        quint16 rightMask = 0;
        quint16 diffMask = 0;
        quint8 kind = KindSame;
        quint8 diffCount = 0;
    };

    // Export report builders (can run directly on background worker thread via snapshot)
    struct ReportSnapshot {
        QVector<DiffRow> rows;
        int groupSize = 1;
        bool littleEndian = true;
    };
    ReportSnapshot takeReportSnapshot() const;
    static QByteArray buildTextReportFromSnapshot(const ReportSnapshot &snap,
                                                  const QString &leftLabel,
                                                  const QString &rightLabel,
                                                  const FirmwareDiffStats &stats);
    static QByteArray buildCsvReportFromSnapshot(const ReportSnapshot &snap);
    QByteArray buildTextReport(const QString &leftLabel, const QString &rightLabel,
                               const FirmwareDiffStats &stats) const;
    QByteArray buildCsvReport() const;

signals:
    void countChanged();
    void diffOnlyChanged();
    void darkThemeChanged();
    void displayFormatChanged();

private:
    void rebuildVisibleIndices();
    QString formatHexHtml(const DiffRow &row, bool isLeft) const;
    QString formatAsciiHtml(const DiffRow &row, bool isLeft) const;
    static QString kindToString(quint8 kind);

    QVector<DiffRow> m_rows;
    QVector<int> m_visibleIndices;
    bool m_diffOnly = false;
    bool m_darkTheme = false;
    int m_groupSize = 1;       // 1, 2, or 4 bytes per displayed word
    bool m_littleEndian = true; // true = Little-Endian, false = Big-Endian
};

#endif // FIRMWAREDIFFMODEL_H
