#ifndef FIRMWAREDIFFVIEWMODEL_H
#define FIRMWAREDIFFVIEWMODEL_H

#include "FirmwareDiffModel.h"
#include "FirmwareImage.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"

#include <QObject>
#include <QString>
#include <QVariantMap>

class FirmwareDiffViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(FirmwareDiffModel *diffModel READ diffModel CONSTANT)

    Q_PROPERTY(QString fileAPath READ fileAPath NOTIFY stateChanged)
    Q_PROPERTY(QString fileAName READ fileAName NOTIFY stateChanged)
    Q_PROPERTY(QString fileAFormat READ fileAFormat WRITE setFileAFormat NOTIFY stateChanged)
    Q_PROPERTY(QString fileABaseAddr READ fileABaseAddr WRITE setFileABaseAddr NOTIFY stateChanged)
    Q_PROPERTY(bool fileALoaded READ fileALoaded NOTIFY stateChanged)
    Q_PROPERTY(bool fileAIsBin READ fileAIsBin NOTIFY stateChanged)
    Q_PROPERTY(QString fileASummary READ fileASummary NOTIFY stateChanged)
    Q_PROPERTY(QString fileAError READ fileAError NOTIFY stateChanged)

    Q_PROPERTY(QString fileBPath READ fileBPath NOTIFY stateChanged)
    Q_PROPERTY(QString fileBName READ fileBName NOTIFY stateChanged)
    Q_PROPERTY(QString fileBFormat READ fileBFormat WRITE setFileBFormat NOTIFY stateChanged)
    Q_PROPERTY(QString fileBBaseAddr READ fileBBaseAddr WRITE setFileBBaseAddr NOTIFY stateChanged)
    Q_PROPERTY(bool fileBLoaded READ fileBLoaded NOTIFY stateChanged)
    Q_PROPERTY(bool fileBIsBin READ fileBIsBin NOTIFY stateChanged)
    Q_PROPERTY(QString fileBSummary READ fileBSummary NOTIFY stateChanged)
    Q_PROPERTY(QString fileBError READ fileBError NOTIFY stateChanged)

    Q_PROPERTY(bool hasComparison READ hasComparison NOTIFY stateChanged)
    Q_PROPERTY(int totalRows READ totalRows NOTIFY stateChanged)
    Q_PROPERTY(int diffRows READ diffRows NOTIFY stateChanged)
    Q_PROPERTY(int diffBlocks READ diffBlocks NOTIFY stateChanged)
    Q_PROPERTY(qint64 comparedBytes READ comparedBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 modifiedBytes READ modifiedBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 leftOnlyBytes READ leftOnlyBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 rightOnlyBytes READ rightOnlyBytes NOTIFY stateChanged)
    Q_PROPERTY(QString identicalPercentText READ identicalPercentText NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY stateChanged)
    Q_PROPERTY(bool fileADirty READ fileADirty NOTIFY stateChanged)
    Q_PROPERTY(bool fileBDirty READ fileBDirty NOTIFY stateChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY stateChanged)
    Q_PROPERTY(int undoCount READ undoCount NOTIFY stateChanged)

public:
    explicit FirmwareDiffViewModel(ExportService *exportService,
                                   ClipboardHelper *clipboard,
                                   QObject *parent = nullptr);

    FirmwareDiffModel *diffModel() { return &m_model; }

    QString fileAPath() const { return m_fileAPath; }
    QString fileAName() const;
    QString fileAFormat() const { return m_fileAFormat; }
    void setFileAFormat(const QString &fmt);
    QString fileABaseAddr() const { return m_fileABaseAddr; }
    void setFileABaseAddr(const QString &addr);
    bool fileALoaded() const { return !m_imageA.isEmpty(); }
    bool fileAIsBin() const { return (!m_imageA.isEmpty() && m_imageA.detectedFormat() == FirmwareImage::Format::Bin) || m_fileAFormat == QStringLiteral("BIN"); }
    QString fileASummary() const;
    QString fileAError() const { return m_fileAError; }

    QString fileBPath() const { return m_fileBPath; }
    QString fileBName() const;
    QString fileBFormat() const { return m_fileBFormat; }
    void setFileBFormat(const QString &fmt);
    QString fileBBaseAddr() const { return m_fileBBaseAddr; }
    void setFileBBaseAddr(const QString &addr);
    bool fileBLoaded() const { return !m_imageB.isEmpty(); }
    bool fileBIsBin() const { return (!m_imageB.isEmpty() && m_imageB.detectedFormat() == FirmwareImage::Format::Bin) || m_fileBFormat == QStringLiteral("BIN"); }
    QString fileBSummary() const;
    QString fileBError() const { return m_fileBError; }

    bool hasComparison() const { return m_hasComparison; }
    int totalRows() const { return m_stats.totalRows; }
    int diffRows() const { return m_stats.diffRows; }
    int diffBlocks() const { return m_stats.diffBlocks; }
    qint64 comparedBytes() const { return static_cast<qint64>(m_stats.comparedBytes); }
    qint64 modifiedBytes() const { return static_cast<qint64>(m_stats.modifiedBytes); }
    qint64 leftOnlyBytes() const { return static_cast<qint64>(m_stats.leftOnlyBytes); }
    qint64 rightOnlyBytes() const { return static_cast<qint64>(m_stats.rightOnlyBytes); }
    QString identicalPercentText() const;
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError; }
    bool fileADirty() const { return m_fileADirty; }
    bool fileBDirty() const { return m_fileBDirty; }
    bool canUndo() const { return !m_undoStack.isEmpty(); }
    int undoCount() const { return m_undoStack.size(); }

    Q_INVOKABLE void pickFileA();
    Q_INVOKABLE void pickFileB();
    Q_INVOKABLE bool loadFileA(const QString &pathOrUrl);
    Q_INVOKABLE bool loadFileB(const QString &pathOrUrl);
    Q_INVOKABLE void handleDroppedUrls(const QVariantList &urls, int targetSlot); // 0=A, 1=B, -1=auto
    Q_INVOKABLE void reloadAndCompare();
    Q_INVOKABLE void swapFiles();
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE int nextDiffRow(int currentRow) const { return m_model.nextDiffRow(currentRow); }
    Q_INVOKABLE int prevDiffRow(int currentRow) const { return m_model.prevDiffRow(currentRow); }
    Q_INVOKABLE int jumpToAddress(const QString &hexAddress);
    Q_INVOKABLE QVariantMap inspectRow(int visibleRow) const { return m_model.rowDetail(visibleRow); }
    Q_INVOKABLE void exportDiffReport();
    Q_INVOKABLE void copySummary();

    // Editing, block/row/full synchronization, Undo & Save modified firmware
    Q_INVOKABLE bool patchBytes(int side, const QString &hexAddress, const QString &hexBytes);
    Q_INVOKABLE bool syncRow(int visibleRow, bool aToB);
    Q_INVOKABLE bool syncDiffBlock(int visibleRow, bool aToB);
    Q_INVOKABLE bool syncAllDiffs(bool aToB);
    Q_INVOKABLE bool undoEdit();
    Q_INVOKABLE void saveSideAs(int side, const QString &formatHint = QStringLiteral("Auto"));

signals:
    void stateChanged();

private:
    static QString normalizeLocalPath(const QString &pathOrUrl);
    static QString formatImageSummary(const FirmwareImage &img);
    bool loadSide(bool isA, const QString &localPath, bool deferCompare = false);
    void runComparisonIfReady();
    void pushUndoSnapshot();

    struct EditSnapshot {
        FirmwareImage imageA;
        FirmwareImage imageB;
        bool dirtyA = false;
        bool dirtyB = false;
    };

    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
    FirmwareDiffModel m_model;
    FirmwareImage m_imageA;
    FirmwareImage m_imageB;
    FirmwareDiffStats m_stats;
    QVector<EditSnapshot> m_undoStack;

    QString m_fileAPath;
    QString m_fileAFormat = QStringLiteral("Auto");
    QString m_fileABaseAddr = QStringLiteral("0x00000000");
    QString m_fileAError;
    bool m_fileADirty = false;

    QString m_fileBPath;
    QString m_fileBFormat = QStringLiteral("Auto");
    QString m_fileBBaseAddr = QStringLiteral("0x00000000");
    QString m_fileBError;
    bool m_fileBDirty = false;

    bool m_hasComparison = false;
    QString m_statusMessage;
    bool m_statusIsError = false;
};

#endif // FIRMWAREDIFFVIEWMODEL_H
