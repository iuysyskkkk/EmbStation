#include "ExportService.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#ifdef QT_GUI_LIB
#include <QGuiApplication>
#include <QWindow>
#endif
#include <QMetaObject>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#endif

namespace {
QString fallbackDocumentsDir()
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return docs.isEmpty() ? QDir::homePath() : docs;
}

#ifdef Q_OS_WIN
HWND activeTopWindowHandle()
{
#ifdef QT_GUI_LIB
    if (QWindow *w = QGuiApplication::focusWindow())
        return reinterpret_cast<HWND>(w->winId());
    const auto tops = QGuiApplication::topLevelWindows();
    for (QWindow *w : tops) {
        if (w && w->isVisible())
            return reinterpret_cast<HWND>(w->winId());
    }
#endif
    return nullptr;
}
#endif
} // namespace

ExportService::ExportService(QObject *parent)
    : QObject(parent)
{
    loadSettings();
}

void ExportService::loadSettings()
{
    QSettings s;
    s.beginGroup(QStringLiteral("Export"));
    m_defaultDir = s.value(QStringLiteral("defaultDir"), fallbackDocumentsDir()).toString().trimmed();
    if (m_defaultDir.isEmpty())
        m_defaultDir = fallbackDocumentsDir();
    m_defaultFormat = s.value(QStringLiteral("defaultFormat"), QStringLiteral("TXT")).toString().trimmed().toUpper();
    if (m_defaultFormat != QStringLiteral("TXT")
        && m_defaultFormat != QStringLiteral("CSV")
        && m_defaultFormat != QStringLiteral("JSON")) {
        m_defaultFormat = QStringLiteral("TXT");
    }
    m_filePrefix = s.value(QStringLiteral("filePrefix"), QStringLiteral("serial")).toString().trimmed();
    if (m_filePrefix.isEmpty())
        m_filePrefix = QStringLiteral("serial");
    m_includePortInName = s.value(QStringLiteral("includePortInName"), true).toBool();
    m_includeTimestamp = s.value(QStringLiteral("includeTimestamp"), true).toBool();
    s.endGroup();
}

void ExportService::saveSettings() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("Export"));
    s.setValue(QStringLiteral("defaultDir"), m_defaultDir);
    s.setValue(QStringLiteral("defaultFormat"), m_defaultFormat);
    s.setValue(QStringLiteral("filePrefix"), m_filePrefix);
    s.setValue(QStringLiteral("includePortInName"), m_includePortInName);
    s.setValue(QStringLiteral("includeTimestamp"), m_includeTimestamp);
    s.endGroup();
}

void ExportService::setDefaultDir(const QString &dir)
{
    const QString cleaned = QDir::toNativeSeparators(dir.trimmed());
    if (cleaned.isEmpty() || m_defaultDir == cleaned)
        return;
    m_defaultDir = cleaned;
    saveSettings();
    emit configChanged();
}

void ExportService::setDefaultFormat(const QString &fmt)
{
    const QString upper = fmt.trimmed().toUpper();
    if (upper != QStringLiteral("TXT") && upper != QStringLiteral("CSV") && upper != QStringLiteral("JSON"))
        return;
    if (m_defaultFormat == upper)
        return;
    m_defaultFormat = upper;
    saveSettings();
    emit configChanged();
}

void ExportService::setFilePrefix(const QString &prefix)
{
    const QString cleaned = sanitizeFileToken(prefix);
    const QString finalVal = cleaned.isEmpty() ? QStringLiteral("serial") : cleaned;
    if (m_filePrefix == finalVal)
        return;
    m_filePrefix = finalVal;
    saveSettings();
    emit configChanged();
}

void ExportService::setIncludePortInName(bool v)
{
    if (m_includePortInName == v)
        return;
    m_includePortInName = v;
    saveSettings();
    emit configChanged();
}

void ExportService::setIncludeTimestamp(bool v)
{
    if (m_includeTimestamp == v)
        return;
    m_includeTimestamp = v;
    saveSettings();
    emit configChanged();
}

QString ExportService::sanitizeFileToken(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw.trimmed()) {
        if (ch == QLatin1Char('\\') || ch == QLatin1Char('/') || ch == QLatin1Char(':')
            || ch == QLatin1Char('*') || ch == QLatin1Char('?') || ch == QLatin1Char('"')
            || ch == QLatin1Char('<') || ch == QLatin1Char('>') || ch == QLatin1Char('|')) {
            out.append(QLatin1Char('_'));
        } else if (ch.isSpace()) {
            out.append(QLatin1Char('_'));
        } else {
            out.append(ch);
        }
    }
    return out;
}

QString ExportService::buildSuggestedFileName(const QString &prefixOverride,
                                              const QString &contextTag,
                                              const QString &formatOverride) const
{
    QStringList parts;
    const QString prefix = sanitizeFileToken(prefixOverride.trimmed().isEmpty() ? m_filePrefix : prefixOverride);
    if (!prefix.isEmpty())
        parts << prefix;

    if (m_includePortInName) {
        const QString ctx = sanitizeFileToken(contextTag);
        if (!ctx.isEmpty())
            parts << ctx;
    }

    if (m_includeTimestamp)
        parts << QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));

    if (parts.isEmpty())
        parts << QStringLiteral("export");

    const QString fmt = (formatOverride.trimmed().isEmpty() ? m_defaultFormat : formatOverride.trimmed()).toUpper();
    QString ext = QStringLiteral("txt");
    if (fmt == QStringLiteral("CSV"))
        ext = QStringLiteral("csv");
    else if (fmt == QStringLiteral("JSON"))
        ext = QStringLiteral("json");
    else if (fmt == QStringLiteral("LOG"))
        ext = QStringLiteral("log");
    else if (fmt == QStringLiteral("EMBCAP"))
        ext = QStringLiteral("embcap");
    else if (fmt == QStringLiteral("BIN") || fmt == QStringLiteral("FIRMWARE_BIN"))
        ext = QStringLiteral("bin");
    else if (fmt == QStringLiteral("HEX") || fmt == QStringLiteral("FIRMWARE_HEX"))
        ext = QStringLiteral("hex");
    else if (fmt == QStringLiteral("S19") || fmt == QStringLiteral("FIRMWARE_S19"))
        ext = QStringLiteral("s19");

    return parts.join(QLatin1Char('_')) + QLatin1Char('.') + ext;
}

QString ExportService::pickSaveFile(const QString &title,
                                    const QString &suggestedName,
                                    const QString &formatHint,
                                    const QString &initialDir)
{
#ifdef Q_OS_WIN
    QString dirToUse = initialDir.trimmed().isEmpty() ? m_defaultDir : initialDir.trimmed();
    if (dirToUse.isEmpty() || !QDir(dirToUse).exists())
        dirToUse = fallbackDocumentsDir();
    dirToUse = QDir::toNativeSeparators(dirToUse);

    constexpr DWORD kFileBufLen = 4096;
    wchar_t fileBuf[kFileBufLen] = {};
    const QString initName = suggestedName.trimmed();
    if (!initName.isEmpty()) {
        const qsizetype copyLen = qMin<qsizetype>(initName.size(), static_cast<qsizetype>(kFileBufLen - 1));
        initName.left(copyLen).toWCharArray(fileBuf);
        fileBuf[copyLen] = L'\0';
    }

    const std::wstring wTitle = title.isEmpty() ? L"Export File" : title.toStdWString();
    const std::wstring wInitDir = dirToUse.toStdWString();

    const QString fmt = formatHint.trimmed().toUpper();
    DWORD filterIdx = 1;
    const wchar_t *defExt = L"txt";
    const wchar_t *filterStr =
        L"Text Files (*.txt)\0*.txt\0"
        L"CSV Files (*.csv)\0*.csv\0"
        L"JSON Files (*.json)\0*.json\0"
        L"Log Files (*.log)\0*.log\0"
        L"All Files (*.*)\0*.*\0\0";

    if (fmt == QStringLiteral("ALL")) {
        filterStr = L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
        defExt = nullptr;
    } else if (fmt == QStringLiteral("EMBCAP")) {
        filterStr =
            L"EmbStation Capture (*.embcap)\0*.embcap\0"
            L"CSV Waveform (*.csv)\0*.csv\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
        defExt = L"embcap";
    } else if (fmt == QStringLiteral("FIRMWARE_BIN") || fmt == QStringLiteral("FIRMWARE_HEX")
               || fmt == QStringLiteral("FIRMWARE_S19") || fmt == QStringLiteral("HEX")
               || fmt == QStringLiteral("S19")) {
        filterStr =
            L"Binary Files (*.bin)\0*.bin\0"
            L"Intel HEX (*.hex)\0*.hex\0"
            L"Motorola S-Record (*.s19;*.srec;*.mot)\0*.s19;*.srec;*.mot\0"
            L"All Files (*.*)\0*.*\0\0";
        if (fmt == QStringLiteral("FIRMWARE_HEX") || fmt == QStringLiteral("HEX")) {
            filterIdx = 2;
            defExt = L"hex";
        } else if (fmt == QStringLiteral("FIRMWARE_S19") || fmt == QStringLiteral("S19")) {
            filterIdx = 3;
            defExt = L"s19";
        } else {
            filterIdx = 1;
            defExt = L"bin";
        }
    } else if (fmt == QStringLiteral("BIN")) {
        filterStr =
            L"Binary Files (*.bin)\0*.bin\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
        defExt = L"bin";
    } else if (fmt == QStringLiteral("CSV")) {
        filterIdx = 2;
        defExt = L"csv";
    } else if (fmt == QStringLiteral("JSON")) {
        filterIdx = 3;
        defExt = L"json";
    } else if (fmt == QStringLiteral("LOG")) {
        filterIdx = 4;
        defExt = L"log";
    }

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = activeTopWindowHandle();
    ofn.lpstrFilter = filterStr;
    ofn.nFilterIndex = filterIdx;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = kFileBufLen;
    ofn.lpstrInitialDir = wInitDir.c_str();
    ofn.lpstrTitle = wTitle.c_str();
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;

    if (!GetSaveFileNameW(&ofn))
        return QString();

    const QString chosen = QString::fromWCharArray(fileBuf);
    // Avoid polluting the user's default export folder when picking system DLLs, codecs, or SSH keys
    if (!chosen.isEmpty()
        && fmt != QStringLiteral("DLL")
        && fmt != QStringLiteral("CODEC")
        && fmt != QStringLiteral("SSHKEY")) {
        const QString chosenDir = QFileInfo(chosen).absolutePath();
        if (!chosenDir.isEmpty())
            setDefaultDir(chosenDir);
    }
    return chosen;
#else
    Q_UNUSED(title)
    Q_UNUSED(formatHint)
    const QString dirToUse = initialDir.trimmed().isEmpty() ? m_defaultDir : initialDir.trimmed();
    return QDir(dirToUse).filePath(suggestedName);
#endif
}

QString ExportService::pickOpenFile(const QString &title,
                                    const QString &formatHint,
                                    const QString &initialDir)
{
#ifdef Q_OS_WIN
    QString dirToUse = initialDir.trimmed().isEmpty() ? m_defaultDir : initialDir.trimmed();
    if (dirToUse.isEmpty() || !QDir(dirToUse).exists())
        dirToUse = fallbackDocumentsDir();
    dirToUse = QDir::toNativeSeparators(dirToUse);

    constexpr DWORD kFileBufLen = 4096;
    wchar_t fileBuf[kFileBufLen] = {};

    const std::wstring wTitle = title.isEmpty() ? L"Open File" : title.toStdWString();
    const std::wstring wInitDir = dirToUse.toStdWString();

    const QString fmt = formatHint.trimmed().toUpper();
    DWORD filterIdx = 1;
    const wchar_t *filterStr =
        L"JSON Files (*.json)\0*.json\0"
        L"Text Files (*.txt)\0*.txt\0"
        L"CSV Files (*.csv)\0*.csv\0"
        L"All Files (*.*)\0*.*\0\0";

    if (fmt == QStringLiteral("EMBCAP")) {
        filterStr =
            L"Wave Scope Capture (*.embcap;*.csv)\0*.embcap;*.csv\0"
            L"EmbStation Capture (*.embcap)\0*.embcap\0"
            L"CSV Waveform (*.csv)\0*.csv\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("FIRMWARE")) {
        filterStr =
            L"MCU Firmware (*.bin;*.hex;*.ihex;*.ihx;*.s19;*.s28;*.s37;*.srec;*.mot;*.sx)\0*.bin;*.hex;*.ihex;*.ihx;*.s19;*.s28;*.s37;*.srec;*.mot;*.sx\0"
            L"Binary Files (*.bin)\0*.bin\0"
            L"Intel HEX (*.hex;*.ihex;*.ihx)\0*.hex;*.ihex;*.ihx\0"
            L"Motorola S-Record (*.s19;*.s28;*.s37;*.srec;*.mot;*.sx)\0*.s19;*.s28;*.s37;*.srec;*.mot;*.sx\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("DLL")) {
        filterStr =
            L"Dynamic Link Libraries (*.dll)\0*.dll\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("CODEC")) {
        filterStr =
            L"Protocol Codecs (*.json;*.dll)\0*.json;*.dll\0"
            L"JSON Codec Template (*.json)\0*.json\0"
            L"Native C-ABI Codec (*.dll)\0*.dll\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("SSHKEY")) {
        filterStr =
            L"SSH Private Keys (*;*.pem;*.key;*.ppk)\0*.*;*.pem;*.key;*.ppk\0"
            L"PEM / Key Files (*.pem;*.key)\0*.pem;*.key\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("LOG")) {
        filterStr =
            L"Log Files (*.log;*.txt)\0*.log;*.txt\0"
            L"All Files (*.*)\0*.*\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("ALL")) {
        filterStr =
            L"All Files (*.*)\0*.*\0"
            L"MCU Firmware (*.bin;*.hex;*.s19;*.srec;*.mot)\0*.bin;*.hex;*.s19;*.srec;*.mot\0\0";
        filterIdx = 1;
    } else if (fmt == QStringLiteral("TXT")) {
        filterIdx = 2;
    } else if (fmt == QStringLiteral("CSV")) {
        filterIdx = 3;
    } else if (fmt != QStringLiteral("JSON")) {
        filterIdx = 4;
    }

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = activeTopWindowHandle();
    ofn.lpstrFilter = filterStr;
    ofn.nFilterIndex = filterIdx;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = kFileBufLen;
    ofn.lpstrInitialDir = wInitDir.c_str();
    ofn.lpstrTitle = wTitle.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;

    if (!GetOpenFileNameW(&ofn))
        return QString();

    const QString chosen = QString::fromWCharArray(fileBuf);
    // Avoid polluting the user's default export folder when picking system DLLs, codecs, or SSH keys
    if (!chosen.isEmpty()
        && fmt != QStringLiteral("DLL")
        && fmt != QStringLiteral("CODEC")
        && fmt != QStringLiteral("SSHKEY")) {
        const QString chosenDir = QFileInfo(chosen).absolutePath();
        if (!chosenDir.isEmpty())
            setDefaultDir(chosenDir);
    }
    return chosen;
#else
    Q_UNUSED(title)
    Q_UNUSED(formatHint)
    Q_UNUSED(initialDir)
    return QString();
#endif
}

QString ExportService::pickDirectory(const QString &title, const QString &initialDir) const
{
#ifdef Q_OS_WIN
    QString result;
    const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool didInit = SUCCEEDED(hrInit);

    IFileOpenDialog *dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL,
                                   IID_IFileOpenDialog, reinterpret_cast<void **>(&dlg))) && dlg) {
        DWORD options = 0;
        if (SUCCEEDED(dlg->GetOptions(&options)))
            dlg->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);

        if (!title.isEmpty())
            dlg->SetTitle(reinterpret_cast<LPCWSTR>(title.utf16()));

        QString startDir = initialDir.trimmed().isEmpty() ? m_defaultDir : initialDir.trimmed();
        if (!startDir.isEmpty() && QDir(startDir).exists()) {
            IShellItem *folderItem = nullptr;
            const QString native = QDir::toNativeSeparators(startDir);
            if (SUCCEEDED(SHCreateItemFromParsingName(reinterpret_cast<LPCWSTR>(native.utf16()),
                                                      nullptr, IID_PPV_ARGS(&folderItem))) && folderItem) {
                dlg->SetFolder(folderItem);
                folderItem->Release();
            }
        }

        if (SUCCEEDED(dlg->Show(activeTopWindowHandle()))) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = QString::fromWCharArray(path);
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }

    if (didInit)
        CoUninitialize();
    return result;
#else
    Q_UNUSED(title)
    return initialDir.trimmed().isEmpty() ? m_defaultDir : initialDir.trimmed();
#endif
}

QString ExportService::detectFormatFromPath(const QString &filePath, const QString &fallbackFormat) const
{
    const QString ext = QFileInfo(filePath.trimmed()).suffix().toUpper();
    if (ext == QStringLiteral("CSV"))
        return QStringLiteral("CSV");
    if (ext == QStringLiteral("JSON"))
        return QStringLiteral("JSON");
    if (ext == QStringLiteral("EMBCAP"))
        return QStringLiteral("EMBCAP");
    if (ext == QStringLiteral("BIN"))
        return QStringLiteral("BIN");
    if (ext == QStringLiteral("HEX") || ext == QStringLiteral("IHEX") || ext == QStringLiteral("IHX"))
        return QStringLiteral("HEX");
    if (ext == QStringLiteral("S19") || ext == QStringLiteral("S28") || ext == QStringLiteral("S37")
        || ext == QStringLiteral("SREC") || ext == QStringLiteral("MOT") || ext == QStringLiteral("SX"))
        return QStringLiteral("S19");
    if (ext == QStringLiteral("TXT") || ext == QStringLiteral("LOG"))
        return QStringLiteral("TXT");
    return fallbackFormat.trimmed().isEmpty() ? m_defaultFormat : fallbackFormat.trimmed().toUpper();
}

QString ExportService::resolveFilePath(const QString &targetPath,
                                       const QString &defaultPrefix,
                                       const QString &defaultSuffix)
{
    const QString baseDir = fallbackDocumentsDir();
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));

    if (!targetPath.trimmed().isEmpty()) {
        QFileInfo info(targetPath.trimmed());
        QString dirPath = info.absolutePath();
        if (dirPath.isEmpty() || dirPath == QStringLiteral("."))
            dirPath = baseDir;
        QString fileName = info.fileName();
        if (fileName.isEmpty())
            fileName = QStringLiteral("%1_%2.%3").arg(defaultPrefix, stamp, defaultSuffix);
        else if (!fileName.contains(QLatin1Char('.')))
            fileName += QStringLiteral(".") + defaultSuffix;
        return QDir(dirPath).filePath(fileName);
    }

    return QDir(baseDir).filePath(QStringLiteral("%1_%2.%3").arg(defaultPrefix, stamp, defaultSuffix));
}

void ExportService::writeAsync(const QString &filePath,
                               ContentBuilder builder,
                               CompletionCallback onDone,
                               bool binaryMode)
{
    QThread *worker = QThread::create([this, filePath, builder = std::move(builder), onDone = std::move(onDone), binaryMode]() {
        QFileInfo info(filePath);
        QDir dir = info.absoluteDir();
        QString errMsg;
        bool ok = false;

        if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
            errMsg = QStringLiteral("Failed to create export directory");
        } else {
            const QByteArray payload = builder ? builder() : QByteArray();
            QFile file(filePath);
            const QIODevice::OpenMode mode = binaryMode
                ? (QIODevice::WriteOnly | QIODevice::Truncate)
                : (QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
            if (!file.open(mode)) {
                errMsg = file.errorString();
            } else {
                ok = (file.write(payload) == payload.size());
                file.close();
                if (!ok)
                    errMsg = QStringLiteral("Failed to write export file");
            }
        }

        QMetaObject::invokeMethod(this, [onDone, ok, filePath, errMsg]() {
            if (onDone)
                onDone(ok, ok ? filePath : QString(), errMsg);
        }, Qt::QueuedConnection);
    });

    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}
