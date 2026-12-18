#include "FirmwareDiffViewModel.h"

#include <QFileInfo>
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

bool FirmwareDiffViewModel::loadSide(bool isA, const QString &localPath)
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
        emit stateChanged();
        return false;
    }

    const auto res = imgRef.loadFromFile(localPath, FirmwareImage::parseFormatName(fmtRef), baseAddr);
    if (!res.ok) {
        errRef = res.error;
        m_statusMessage = QStringLiteral("File %1: %2").arg(isA ? QStringLiteral("A") : QStringLiteral("B"), res.error);
        m_statusIsError = true;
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
    m_statusMessage = QStringLiteral("Loaded %1 (%2)").arg(QFileInfo(localPath).fileName(), res.formatName);
    runComparisonIfReady();
    emit stateChanged();
    return true;
}

void FirmwareDiffViewModel::reloadAndCompare()
{
    if (!m_fileAPath.isEmpty())
        loadSide(true, m_fileAPath);
    if (!m_fileBPath.isEmpty())
        loadSide(false, m_fileBPath);
    runComparisonIfReady();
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
    std::swap(m_imageA, m_imageB);
    runComparisonIfReady();
    emit stateChanged();
}

void FirmwareDiffViewModel::clearAll()
{
    m_fileAPath.clear();
    m_fileBPath.clear();
    m_fileAError.clear();
    m_fileBError.clear();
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
    const QByteArray payload = (finalFmt == QStringLiteral("CSV"))
        ? m_model.buildCsvReport()
        : m_model.buildTextReport(fileASummary() + QStringLiteral("  [") + m_fileAPath + QStringLiteral("]"),
                                  fileBSummary() + QStringLiteral("  [") + m_fileBPath + QStringLiteral("]"),
                                  m_stats);

    m_exportService->writeAsync(
        outPath,
        [payload]() { return payload; },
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
    const QString txt = QStringLiteral("File A: %1 (%2)\nFile B: %3 (%4)\n%5")
                            .arg(m_fileAPath, fileASummary(), m_fileBPath, fileBSummary(), m_statusMessage);
    m_clipboard->copyText(txt);
    m_statusIsError = false;
    m_statusMessage = QStringLiteral("Summary copied to clipboard");
    emit stateChanged();
}
