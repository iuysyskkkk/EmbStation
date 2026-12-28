#include "FirmwareDiffViewModel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QThread>
#include <QUrl>

FirmwareDiffViewModel::FirmwareDiffViewModel(ExportService *exportService,
                                             ClipboardHelper *clipboard,
                                             QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
    , m_model(this)
{
}

QString FirmwareDiffViewModel::normalizeLocalPath(const QString &pathOrUrl)
{
    const QString trimmed = pathOrUrl.trimmed();
    if (trimmed.isEmpty())
        return QString();
    if (trimmed.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl u(trimmed);
        if (u.isLocalFile())
            return u.toLocalFile();
    }
    return trimmed;
}

QString FirmwareDiffViewModel::fileAName() const
{
    return m_fileAPath.isEmpty() ? QString() : QFileInfo(m_fileAPath).fileName();
}

QString FirmwareDiffViewModel::fileBName() const
{
    return m_fileBPath.isEmpty() ? QString() : QFileInfo(m_fileBPath).fileName();
}

QString FirmwareDiffViewModel::formatImageSummary(const FirmwareImage &img)
{
    if (img.isEmpty())
        return QString();
    QString sizeStr;
    if (img.totalBytes() >= 1024 * 1024)
        sizeStr = QStringLiteral("%1 MB").arg(static_cast<double>(img.totalBytes()) / (1024.0 * 1024.0), 0, 'f', 2);
    else if (img.totalBytes() >= 1024)
        sizeStr = QStringLiteral("%1 KB").arg(static_cast<double>(img.totalBytes()) / 1024.0, 0, 'f', 1);
    else
        sizeStr = QStringLiteral("%1 B").arg(img.totalBytes());

    return QStringLiteral("%1 · %2 (%3..%4) · CRC32 %5")
        .arg(img.formatName(),
             sizeStr,
             FirmwareImage::formatAddress(img.minAddress()),
             FirmwareImage::formatAddress(img.maxAddress()),
             QStringLiteral("0x%1").arg(img.crc32(), 8, 16, QLatin1Char('0')).toUpper());
}

QString FirmwareDiffViewModel::fileASummary() const
{
    return formatImageSummary(m_imageA);
}

QString FirmwareDiffViewModel::fileBSummary() const
{
    return formatImageSummary(m_imageB);
}

QString FirmwareDiffViewModel::identicalPercentText() const
{
    if (!m_hasComparison || m_stats.comparedBytes == 0)
        return QStringLiteral("—");
    return QStringLiteral("%1%").arg(m_stats.identicalPercent, 0, 'f', 2);
}

void FirmwareDiffViewModel::setFileAFormat(const QString &fmt)
{
    if (m_fileAFormat == fmt)
        return;
    m_fileAFormat = fmt;
    if (!m_fileAPath.isEmpty())
        loadSide(true, m_fileAPath);
    else
        emit stateChanged();
}

void FirmwareDiffViewModel::setFileBFormat(const QString &fmt)
{
    if (m_fileBFormat == fmt)
        return;
    m_fileBFormat = fmt;
    if (!m_fileBPath.isEmpty())
        loadSide(false, m_fileBPath);
    else
        emit stateChanged();
}

void FirmwareDiffViewModel::setFileABaseAddr(const QString &addr)
{
    if (m_fileABaseAddr == addr)
        return;
    m_fileABaseAddr = addr;
    if (!m_fileAPath.isEmpty() && fileAIsBin())
        loadSide(true, m_fileAPath);
    else
        emit stateChanged();
}

void FirmwareDiffViewModel::setFileBBaseAddr(const QString &addr)
{
    if (m_fileBBaseAddr == addr)
        return;
    m_fileBBaseAddr = addr;
    if (!m_fileBPath.isEmpty() && fileBIsBin())
        loadSide(false, m_fileBPath);
    else
        emit stateChanged();
}

void FirmwareDiffViewModel::pickFileA()
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(QStringLiteral("Select Firmware File A (BIN / HEX / S19)"),
                                                       QStringLiteral("FIRMWARE"));
    if (!path.isEmpty())
        loadFileA(path);
}

void FirmwareDiffViewModel::pickFileB()
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(QStringLiteral("Select Firmware File B (BIN / HEX / S19)"),
                                                       QStringLiteral("FIRMWARE"));
    if (!path.isEmpty())
        loadFileB(path);
}

bool FirmwareDiffViewModel::loadFileA(const QString &pathOrUrl)
{
    return loadSide(true, normalizeLocalPath(pathOrUrl));
}

bool FirmwareDiffViewModel::loadFileB(const QString &pathOrUrl)
{
    return loadSide(false, normalizeLocalPath(pathOrUrl));
}

void FirmwareDiffViewModel::handleDroppedUrls(const QVariantList &urls, int targetSlot)
{
    QStringList paths;
    for (const QVariant &v : urls) {
        const QString p = normalizeLocalPath(v.toString());
        if (!p.isEmpty() && QFileInfo(p).isFile())
            paths << p;
    }
    if (paths.isEmpty())
        return;

    if (paths.size() >= 2) {
        // Dropping two files loads both sides at once!
        loadSide(true, paths.at(0));
        loadSide(false, paths.at(1));
        return;
    }

    if (targetSlot == 0) {
        loadSide(true, paths.at(0));
    } else if (targetSlot == 1) {
        loadSide(false, paths.at(0));
    } else {
        // Auto-assign to first empty slot, or replace File B if both loaded
        if (m_imageA.isEmpty())
            loadSide(true, paths.at(0));
        else
            loadSide(false, paths.at(0));
    }
}

bool FirmwareDiffViewModel::loadSide(bool isA, const QString &localPath, bool deferCompare)
{
    if (localPath.isEmpty())
        return false;

    QString &pathRef = isA ? m_fileAPath : m_fileBPath;
    QString &fmtRef = isA ? m_fileAFormat : m_fileBFormat;
    QString &addrRef = isA ? m_fileABaseAddr : m_fileBBaseAddr;
    QString &errRef = isA ? m_fileAError : m_fileBError;
    FirmwareImage &imgRef = isA ? m_imageA : m_imageB;

    pathRef = localPath;
    errRef.clear();

    quint32 baseAddr = 0;
    if (!FirmwareImage::parseHexAddress(addrRef, &baseAddr)) {
        errRef = QStringLiteral("Invalid hex base address: %1").arg(addrRef);
        m_statusMessage = errRef;
        m_statusIsError = true;
        imgRef.clear();
        if (!deferCompare)
            runComparisonIfReady();
        emit stateChanged();
        return false;
    }

    const auto res = imgRef.loadFromFile(localPath, FirmwareImage::parseFormatName(fmtRef), baseAddr);
    if (!res.ok) {
        imgRef.clear();
        errRef = res.error;
        m_statusMessage = QStringLiteral("File %1: %2").arg(isA ? QStringLiteral("A") : QStringLiteral("B"), res.error);
        m_statusIsError = true;
        if (!deferCompare)
            runComparisonIfReady();
        emit stateChanged();
        return false;
    }

    // Helpful UX: when comparing HEX/S19 against BIN, auto-sync BIN base address if BIN is still at 0x00000000 and not yet loaded
    if (res.detectedFormat != FirmwareImage::Format::Bin) {
        const QString detectedStart = FirmwareImage::formatAddress(imgRef.minAddress());
        if (isA && m_imageB.isEmpty() && m_fileBBaseAddr == QStringLiteral("0x00000000"))
            m_fileBBaseAddr = detectedStart;
        else if (!isA && m_imageA.isEmpty() && m_fileABaseAddr == QStringLiteral("0x00000000"))
            m_fileABaseAddr = detectedStart;
    }

    m_statusIsError = false;
    if (isA)
        m_fileADirty = false;
    else
        m_fileBDirty = false;
    m_undoStack.clear();
    m_statusMessage = QStringLiteral("Loaded %1 (%2)").arg(QFileInfo(localPath).fileName(), res.formatName);
    if (!deferCompare) {
        runComparisonIfReady();
        emit stateChanged();
    }
    return true;
}

void FirmwareDiffViewModel::reloadAndCompare()
{
    bool okA = true;
    bool okB = true;
    if (!m_fileAPath.isEmpty())
        okA = loadSide(true, m_fileAPath, true);
    if (!m_fileBPath.isEmpty())
        okB = loadSide(false, m_fileBPath, true);
    runComparisonIfReady();
    if (!okA || !okB) {
        m_statusIsError = true;
        if (!okA && !okB)
            m_statusMessage = QStringLiteral("File A: %1  |  File B: %2").arg(m_fileAError, m_fileBError);
        else if (!okA)
            m_statusMessage = QStringLiteral("File A: %1").arg(m_fileAError);
        else
            m_statusMessage = QStringLiteral("File B: %1").arg(m_fileBError);
    }
    emit stateChanged();
}

void FirmwareDiffViewModel::runComparisonIfReady()
{
    if (m_imageA.isEmpty() || m_imageB.isEmpty()) {
        m_model.clear();
        m_stats = FirmwareDiffStats{};
        m_hasComparison = false;
        return;
    }

    m_stats = m_model.computeDiff(m_imageA, m_imageB);
    m_hasComparison = true;
    m_statusIsError = false;
    if (m_stats.diffRows == 0) {
        m_statusMessage = QStringLiteral("Identical — %1 bytes match across identical addresses").arg(m_stats.comparedBytes);
    } else {
        m_statusMessage = QStringLiteral("Found %1 diff byte(s) in %2 block(s) (%3% identical)")
                              .arg(m_stats.modifiedBytes + m_stats.leftOnlyBytes + m_stats.rightOnlyBytes)
                              .arg(m_stats.diffBlocks)
                              .arg(QString::number(m_stats.identicalPercent, 'f', 2));
    }
}

void FirmwareDiffViewModel::swapFiles()
{
    std::swap(m_fileAPath, m_fileBPath);
    std::swap(m_fileAFormat, m_fileBFormat);
    std::swap(m_fileABaseAddr, m_fileBBaseAddr);
    std::swap(m_fileAError, m_fileBError);
    std::swap(m_fileADirty, m_fileBDirty);
    std::swap(m_imageA, m_imageB);
    m_undoStack.clear();
    runComparisonIfReady();
    emit stateChanged();
}

void FirmwareDiffViewModel::clearAll()
{
    m_fileAPath.clear();
    m_fileBPath.clear();
    m_fileAFormat = QStringLiteral("Auto");
    m_fileBFormat = QStringLiteral("Auto");
    m_fileABaseAddr = QStringLiteral("0x00000000");
    m_fileBBaseAddr = QStringLiteral("0x00000000");
    m_fileAError.clear();
    m_fileBError.clear();
    m_fileADirty = false;
    m_fileBDirty = false;
    m_undoStack.clear();
    m_imageA.clear();
    m_imageB.clear();
    m_model.clear();
    m_stats = FirmwareDiffStats{};
    m_hasComparison = false;
    m_statusMessage.clear();
    m_statusIsError = false;
    emit stateChanged();
}

int FirmwareDiffViewModel::jumpToAddress(const QString &hexAddress)
{
    quint32 addr = 0;
    if (!FirmwareImage::parseHexAddress(hexAddress, &addr)) {
        m_statusMessage = QStringLiteral("Invalid jump address: %1").arg(hexAddress);
        m_statusIsError = true;
        emit stateChanged();
        return -1;
    }
    const int row = m_model.findRowForAddress(addr);
    if (row < 0) {
        m_statusMessage = QStringLiteral("Address %1 not in current view").arg(FirmwareImage::formatAddress(addr));
        m_statusIsError = true;
        emit stateChanged();
    } else {
        m_statusMessage = QStringLiteral("Jumped to %1").arg(FirmwareImage::formatAddress(addr & ~0xFu));
        m_statusIsError = false;
        emit stateChanged();
    }
    return row;
}

void FirmwareDiffViewModel::exportDiffReport()
{
    if (!m_exportService || !m_hasComparison)
        return;

    const QString fmt = m_exportService->defaultFormat();
    const QString targetFmt = (fmt == QStringLiteral("CSV")) ? QStringLiteral("CSV") : QStringLiteral("TXT");
    const QString suggested = m_exportService->buildSuggestedFileName(
        QStringLiteral("fw_diff"),
        QFileInfo(m_fileAPath).completeBaseName() + QStringLiteral("_vs_") + QFileInfo(m_fileBPath).completeBaseName(),
        targetFmt);
    const QString outPath = m_exportService->pickSaveFile(QStringLiteral("Export Firmware Diff Report"), suggested, targetFmt);
    if (outPath.isEmpty())
        return;

    const QString finalFmt = m_exportService->detectFormatFromPath(outPath, targetFmt);
    auto snap = std::make_shared<FirmwareDiffModel::ReportSnapshot>(m_model.takeReportSnapshot());
    const bool asCsv = (finalFmt == QStringLiteral("CSV"));
    const QString leftLbl = fileASummary() + QStringLiteral("  [") + m_fileAPath + QStringLiteral("]");
    const QString rightLbl = fileBSummary() + QStringLiteral("  [") + m_fileBPath + QStringLiteral("]");
    const FirmwareDiffStats statsCopy = m_stats;

    m_exportService->writeAsync(
        outPath,
        [snap, asCsv, leftLbl, rightLbl, statsCopy]() {
            return asCsv ? FirmwareDiffModel::buildCsvReportFromSnapshot(*snap)
                         : FirmwareDiffModel::buildTextReportFromSnapshot(*snap, leftLbl, rightLbl, statsCopy);
        },
        [this](bool ok, const QString &path, const QString &err) {
            m_statusIsError = !ok;
            m_statusMessage = ok ? QStringLiteral("Exported diff report to %1").arg(path)
                                 : QStringLiteral("Export failed: %1").arg(err);
            emit stateChanged();
        });
}

void FirmwareDiffViewModel::copySummary()
{
    if (!m_clipboard || !m_hasComparison)
        return;
    const QString statsLine = (m_stats.diffRows == 0)
        ? QStringLiteral("Identical — %1 bytes match across identical addresses").arg(m_stats.comparedBytes)
        : QStringLiteral("Found %1 diff byte(s) in %2 block(s) (%3% identical; Modified=%4, A-Only=%5, B-Only=%6)")
              .arg(m_stats.modifiedBytes + m_stats.leftOnlyBytes + m_stats.rightOnlyBytes)
              .arg(m_stats.diffBlocks)
              .arg(QString::number(m_stats.identicalPercent, 'f', 2))
              .arg(m_stats.modifiedBytes)
              .arg(m_stats.leftOnlyBytes)
              .arg(m_stats.rightOnlyBytes);
    const QString txt = QStringLiteral("File A: %1 (%2)\nFile B: %3 (%4)\n%5")
                            .arg(m_fileAPath, fileASummary(), m_fileBPath, fileBSummary(), statsLine);
    m_clipboard->copyText(txt);
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Summary copied to clipboard");
    emit stateChanged();
}

void FirmwareDiffViewModel::pushUndoSnapshot()
{
    constexpr int kMaxUndo = 30;
    constexpr quint64 kMaxUndoBytes = 128ULL * 1024ULL * 1024ULL;
    const quint64 perSnapBytes = qMax<quint64>(1ULL, m_imageA.totalBytes() + m_imageB.totalBytes());
    const int byteBoundMax = qMax(1, static_cast<int>(kMaxUndoBytes / perSnapBytes));
    const int effectiveCap = qMin(kMaxUndo, byteBoundMax);
    while (m_undoStack.size() >= effectiveCap)
        m_undoStack.removeFirst();
    EditSnapshot snap;
    snap.imageA = m_imageA;
    snap.imageB = m_imageB;
    snap.dirtyA = m_fileADirty;
    snap.dirtyB = m_fileBDirty;
    m_undoStack.push_back(std::move(snap));
}

bool FirmwareDiffViewModel::patchBytes(int side, const QString &hexAddress, const QString &hexBytes)
{
    const bool isA = (side == 0);
    FirmwareImage &target = isA ? m_imageA : m_imageB;
    if (target.isEmpty()) {
        m_statusIsError = true;
        m_statusMessage = QStringLiteral("Load File %1 before patching").arg(isA ? QStringLiteral("A") : QStringLiteral("B"));
        emit stateChanged();
        return false;
    }

    quint32 addr = 0;
    if (!FirmwareImage::parseHexAddress(hexAddress, &addr)) {
        m_statusIsError = true;
        m_statusMessage = QStringLiteral("Invalid patch address: %1").arg(hexAddress);
        emit stateChanged();
        return false;
    }

    QByteArray patch;
    QString parseErr;
    if (!FirmwareImage::parseHexByteString(hexBytes, &patch, &parseErr)) {
        m_statusIsError = true;
        m_statusMessage = parseErr;
        emit stateChanged();
        return false;
    }

    pushUndoSnapshot();
    target.setBytes(addr, patch);
    if (isA)
        m_fileADirty = true;
    else
        m_fileBDirty = true;

    runComparisonIfReady();
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Patched File %1 @ %2 (%3 byte(s))")
                          .arg(isA ? QStringLiteral("A") : QStringLiteral("B"),
                               FirmwareImage::formatAddress(addr))
                          .arg(patch.size());
    emit stateChanged();
    return true;
}

bool FirmwareDiffViewModel::syncRow(int visibleRow, bool aToB)
{
    if (!m_hasComparison)
        return false;
    quint32 startAddr = 0;
    quint32 endAddr = 0;
    if (!m_model.rowAddressBounds(visibleRow, &startAddr, &endAddr))
        return false;

    pushUndoSnapshot();
    if (aToB) {
        m_imageB.copyRangeFrom(m_imageA, startAddr, endAddr);
        m_fileBDirty = true;
    } else {
        m_imageA.copyRangeFrom(m_imageB, startAddr, endAddr);
        m_fileADirty = true;
    }

    runComparisonIfReady();
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Synced row %1 (%2)")
                          .arg(FirmwareImage::formatAddress(startAddr),
                               aToB ? QStringLiteral("A → B") : QStringLiteral("B → A"));
    emit stateChanged();
    return true;
}

bool FirmwareDiffViewModel::syncDiffBlock(int visibleRow, bool aToB)
{
    if (!m_hasComparison)
        return false;
    quint32 startAddr = 0;
    quint32 endAddr = 0;
    if (!m_model.diffBlockBoundsForRow(visibleRow, &startAddr, &endAddr)) {
        m_statusIsError = true;
        m_statusMessage = QStringLiteral("Selected row has no differences to sync");
        emit stateChanged();
        return false;
    }

    pushUndoSnapshot();
    if (aToB) {
        m_imageB.copyRangeFrom(m_imageA, startAddr, endAddr);
        m_fileBDirty = true;
    } else {
        m_imageA.copyRangeFrom(m_imageB, startAddr, endAddr);
        m_fileADirty = true;
    }

    runComparisonIfReady();
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Synced diff block %1..%2 (%3)")
                          .arg(FirmwareImage::formatAddress(startAddr),
                               FirmwareImage::formatAddress(endAddr),
                               aToB ? QStringLiteral("A → B") : QStringLiteral("B → A"));
    emit stateChanged();
    return true;
}

bool FirmwareDiffViewModel::syncAllDiffs(bool aToB)
{
    if (!m_hasComparison)
        return false;

    pushUndoSnapshot();
    if (aToB) {
        m_imageB.copyAllFrom(m_imageA);
        m_fileBDirty = true;
    } else {
        m_imageA.copyAllFrom(m_imageB);
        m_fileADirty = true;
    }

    runComparisonIfReady();
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Synced all bytes (%1) — images are now identical")
                          .arg(aToB ? QStringLiteral("A → B") : QStringLiteral("B → A"));
    emit stateChanged();
    return true;
}

bool FirmwareDiffViewModel::undoEdit()
{
    if (m_undoStack.isEmpty())
        return false;
    EditSnapshot snap = m_undoStack.takeLast();
    m_imageA = std::move(snap.imageA);
    m_imageB = std::move(snap.imageB);
    m_fileADirty = snap.dirtyA;
    m_fileBDirty = snap.dirtyB;

    runComparisonIfReady();
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Undid last firmware edit (%1 remaining)").arg(m_undoStack.size());
    emit stateChanged();
    return true;
}

void FirmwareDiffViewModel::saveSideAs(int side, const QString &formatHint)
{
    if (!m_exportService)
        return;
    const bool isA = (side == 0);
    const FirmwareImage &img = isA ? m_imageA : m_imageB;
    if (img.isEmpty())
        return;

    const QString srcPath = isA ? m_fileAPath : m_fileBPath;
    const QFileInfo fi(srcPath);
    const QString baseName = fi.completeBaseName().isEmpty()
        ? (isA ? QStringLiteral("firmware_A") : QStringLiteral("firmware_B"))
        : (fi.completeBaseName() + QStringLiteral("_patched"));

    FirmwareImage::Format targetFmt = FirmwareImage::parseFormatName(formatHint);
    if (targetFmt == FirmwareImage::Format::Auto)
        targetFmt = img.detectedFormat();

    QString ext = QStringLiteral("bin");
    QString pickerHint = QStringLiteral("FIRMWARE_BIN");
    if (targetFmt == FirmwareImage::Format::IntelHex) {
        ext = QStringLiteral("hex");
        pickerHint = QStringLiteral("FIRMWARE_HEX");
    } else if (targetFmt == FirmwareImage::Format::MotorolaSrec) {
        ext = QStringLiteral("s19");
        pickerHint = QStringLiteral("FIRMWARE_S19");
    }

    const QString outPath = m_exportService->pickSaveFile(
        QStringLiteral("Save Modified Firmware (File %1)").arg(isA ? QStringLiteral("A") : QStringLiteral("B")),
        baseName + QLatin1Char('.') + ext,
        pickerHint,
        fi.absolutePath());
    if (outPath.isEmpty())
        return;

    // Infer output format from chosen file extension if user switched filter in Save dialog
    const QString outExt = QFileInfo(outPath).suffix().toLower();
    FirmwareImage::Format saveFmt = targetFmt;
    if (outExt == QStringLiteral("hex") || outExt == QStringLiteral("ihex") || outExt == QStringLiteral("ihx"))
        saveFmt = FirmwareImage::Format::IntelHex;
    else if (outExt == QStringLiteral("s19") || outExt == QStringLiteral("s28")
             || outExt == QStringLiteral("s37") || outExt == QStringLiteral("srec")
             || outExt == QStringLiteral("mot") || outExt == QStringLiteral("sx"))
        saveFmt = FirmwareImage::Format::MotorolaSrec;
    else if (outExt == QStringLiteral("bin"))
        saveFmt = FirmwareImage::Format::Bin;

    // Only apply user BIN base address when the source image itself is BIN;
    // for HEX/S19 images, preserve img.minAddress() so no unintended 0xFF padding is prepended.
    quint32 binBase = img.minAddress();
    if (img.detectedFormat() == FirmwareImage::Format::Bin)
        FirmwareImage::parseHexAddress(isA ? m_fileABaseAddr : m_fileBBaseAddr, &binBase);

    // Serialize & write atomically on a background worker so serialization failures never
    // truncate the destination file or report false success.
    FirmwareImage imgCopy = img;
    QThread *worker = QThread::create([this, imgCopy = std::move(imgCopy), outPath, saveFmt, binBase, isA]() {
        QByteArray payload;
        QString errMsg;
        bool ok = imgCopy.serialize(saveFmt, &payload, &errMsg, binBase, 0xFF);
        if (ok) {
            QFileInfo info(outPath);
            QDir dir = info.absoluteDir();
            if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
                ok = false;
                errMsg = QStringLiteral("Failed to create output directory");
            } else {
                QFile file(outPath);
                if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    ok = false;
                    errMsg = file.errorString();
                } else {
                    ok = (file.write(payload) == payload.size());
                    file.close();
                    if (!ok)
                        errMsg = QStringLiteral("Failed to write firmware file");
                }
            }
        }
        QMetaObject::invokeMethod(this, [this, isA, saveFmt, ok, outPath, errMsg]() {
            m_statusIsError = !ok;
            if (ok) {
                if (isA)
                    m_fileADirty = false;
                else
                    m_fileBDirty = false;
                m_statusMessage = QStringLiteral("Saved File %1 (%2) → %3")
                                      .arg(isA ? QStringLiteral("A") : QStringLiteral("B"),
                                           FirmwareImage::formatToString(saveFmt),
                                           outPath);
            } else {
                m_statusMessage = QStringLiteral("Save failed: %1").arg(errMsg);
            }
            emit stateChanged();
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}
