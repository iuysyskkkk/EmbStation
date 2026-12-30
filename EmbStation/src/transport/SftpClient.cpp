#include "SftpClient.h"
#include "SshTransport.h"
#include "core/ProtocolUtils.h"

#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QMetaObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

using EmbSftpHpcon = void *;
constexpr DWORD_PTR kSftpProcThreadAttrPseudoConsole = 0x00020016u;

using FnSftpCreatePseudoConsole = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, EmbSftpHpcon *);
using FnSftpClosePseudoConsole = void(WINAPI *)(EmbSftpHpcon);

struct SftpConPtyApi {
    FnSftpCreatePseudoConsole create = nullptr;
    FnSftpClosePseudoConsole close = nullptr;
    bool isValid() const { return create && close; }
};

SftpConPtyApi resolveSftpConPtyApi()
{
    static SftpConPtyApi api = []() {
        SftpConPtyApi a;
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        if (k32) {
            a.create = reinterpret_cast<FnSftpCreatePseudoConsole>(GetProcAddress(k32, "CreatePseudoConsole"));
            a.close = reinterpret_cast<FnSftpClosePseudoConsole>(GetProcAddress(k32, "ClosePseudoConsole"));
        }
        return a;
    }();
    return api;
}

bool looksLikeSftpPasswordPrompt(const QString &tailLower)
{
    const QString t = tailLower.trimmed();
    if (t.isEmpty())
        return false;
    const int pwIdx = t.lastIndexOf(QStringLiteral("password:"));
    if (pwIdx >= 0 && t.size() - pwIdx <= 32)
        return true;
    const int ppIdx = t.lastIndexOf(QStringLiteral("passphrase"));
    if (ppIdx >= 0 && t.endsWith(QLatin1Char(':')))
        return true;
    return false;
}

bool extractSftpErrorLine(const QString &output, QString *errOut)
{
    static const QStringList kErrMarkers = {
        QStringLiteral("couldn't "),
        QStringLiteral("no such file"),
        QStringLiteral("permission denied"),
        QStringLiteral("failure"),
        QStringLiteral("not a directory"),
        QStringLiteral("can't "),
        QStringLiteral("invalid "),
        QStringLiteral("remote open"),
        QStringLiteral("file not found")
    };
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        const QString low = trimmed.toLower();
        for (const QString &m : kErrMarkers) {
            if (low.contains(m)) {
                if (errOut)
                    *errOut = trimmed;
                return true;
            }
        }
    }
    return false;
}

} // namespace
#endif // Q_OS_WIN

SftpClient::SftpClient(QObject *parent)
    : QObject(parent)
{
}

SftpClient::~SftpClient()
{
    disconnectFromHost();
}

QString SftpClient::detectSftpExecutable()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("sftp"));
    if (!found.isEmpty() && QFileInfo::exists(found))
        return QDir::toNativeSeparators(found);

#ifdef Q_OS_WIN
    const QStringList candidates = {
        QStringLiteral("C:/Windows/System32/OpenSSH/sftp.exe"),
        QStringLiteral("C:/Program Files/Git/usr/bin/sftp.exe"),
        QStringLiteral("C:/Program Files (x86)/Git/usr/bin/sftp.exe")
    };
    for (const QString &cand : candidates) {
        if (QFileInfo::exists(cand))
            return QDir::toNativeSeparators(cand);
    }
#endif
    return QString();
}

QStringList SftpClient::buildSftpArguments(const QVariantMap &params)
{
    const QString host = params.value(QStringLiteral("host")).toString().trimmed();
    const int port = qBound(1, params.value(QStringLiteral("port"), 22).toInt(), 65535);
    const QString user = params.value(QStringLiteral("username")).toString().trimmed();
    const QString keyPath = params.value(QStringLiteral("keyPath")).toString().trimmed();

    QStringList args;
    args << QStringLiteral("-P") << QString::number(port);
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveInterval=15");
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveCountMax=3");
    args << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new");
    args << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=10");

    if (!keyPath.isEmpty())
        args << QStringLiteral("-i") << QDir::toNativeSeparators(keyPath);

    const QString target = user.isEmpty() ? host : (user + QLatin1Char('@') + host);
    args << target;
    return args;
}

QString SftpClient::quoteSftpPath(const QString &path, bool isLocalWindowsPath)
{
    QString s = path;
    if (isLocalWindowsPath) {
        s = QDir::fromNativeSeparators(s);
        // Strip trailing slash unless root drive like "C:/"
        while (s.size() > 3 && s.endsWith(QLatin1Char('/')))
            s.chop(1);
    }
    s.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + s + QLatin1Char('"');
}

QString SftpClient::formatFileSize(qint64 bytes)
{
    if (bytes < 0)
        return QString();
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    if (bytes < 1024LL * 1024 * 1024)
        return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
    return QStringLiteral("%1 GB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

QVariantList SftpClient::parseLsOutput(const QString &output)
{
    // Matches standard POSIX `ls -la` output produced by OpenSSH sftp:
    // drwxr-xr-x    4 root     root         4096 Dec 21 10:00 etc
    // -rw-r--r--    1 0        0           12345 Jan  5  2025 my file.bin
    // lrwxrwxrwx    1 root     root           12 Dec 21 10:00 cur -> app.bin
    static const QRegularExpression kLsRe(
        QStringLiteral("^([dlcbps-])([rwxstST-]{9}[@+.]?)\\s+\\d+\\s+\\S+\\s+\\S+\\s+(\\d+)\\s+([A-Za-z]{3}\\s+\\d{1,2}\\s+(?:\\d{2}:\\d{2}|\\d{4}))\\s+(.+)$"));

    struct ParsedRow {
        QString name;
        QString linkTarget;
        QString permissions;
        QString modified;
        qint64 size = 0;
        bool isDir = false;
        bool isSymlink = false;
    };

    QVector<ParsedRow> rows;
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QStringLiteral("sftp>"))
            || line.startsWith(QStringLiteral("ls ")) || line == QStringLiteral("ls")) {
            continue;
        }
        const QRegularExpressionMatch m = kLsRe.match(line);
        if (!m.hasMatch())
            continue;

        const QString kindChar = m.captured(1);
        const QString perms = kindChar + m.captured(2);
        const qint64 sz = m.captured(3).toLongLong();
        const QString mod = m.captured(4).simplified();
        QString namePart = m.captured(5).trimmed();

        QString linkTarget;
        const bool isLink = (kindChar == QStringLiteral("l"));
        if (isLink) {
            const int arrow = namePart.indexOf(QStringLiteral(" -> "));
            if (arrow > 0) {
                linkTarget = namePart.mid(arrow + 4).trimmed();
                namePart = namePart.left(arrow).trimmed();
            }
        }

        if (namePart.isEmpty() || namePart == QStringLiteral(".") || namePart == QStringLiteral(".."))
            continue;

        ParsedRow r;
        r.name = namePart;
        r.linkTarget = linkTarget;
        r.permissions = perms;
        r.modified = mod;
        r.size = sz;
        r.isDir = (kindChar == QStringLiteral("d"));
        r.isSymlink = isLink;
        rows.push_back(std::move(r));
    }

    std::sort(rows.begin(), rows.end(), [](const ParsedRow &a, const ParsedRow &b) {
        if (a.isDir != b.isDir)
            return a.isDir > b.isDir;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    QVariantList out;
    out.reserve(rows.size());
    for (const ParsedRow &r : rows) {
        QVariantMap item;
        item.insert(QStringLiteral("name"), r.name);
        item.insert(QStringLiteral("linkTarget"), r.linkTarget);
        item.insert(QStringLiteral("permissions"), r.permissions);
        item.insert(QStringLiteral("modified"), r.modified);
        item.insert(QStringLiteral("size"), r.size);
        item.insert(QStringLiteral("sizeText"), r.isDir ? QStringLiteral("DIR") : formatFileSize(r.size));
        item.insert(QStringLiteral("isDir"), r.isDir);
        item.insert(QStringLiteral("isSymlink"), r.isSymlink);
        out.push_back(item);
    }
    return out;
}

bool SftpClient::connectToHost(const QVariantMap &params, QString *errorOut)
{
    disconnectFromHost();

    const QString host = params.value(QStringLiteral("host")).toString().trimmed();
    if (host.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("SFTP host is empty");
        return false;
    }

#ifdef Q_OS_WIN
    const SftpConPtyApi conpty = resolveSftpConPtyApi();
    if (!conpty.isValid()) {
        if (errorOut)
            *errorOut = QStringLiteral("Windows ConPTY API unavailable");
        return false;
    }

    const QString sftpExe = detectSftpExecutable();
    if (sftpExe.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("OpenSSH sftp.exe not found");
        return false;
    }

    HANDLE hPipeInRead = nullptr;
    HANDLE hPipeInWrite = nullptr;
    HANDLE hPipeOutRead = nullptr;
    HANDLE hPipeOutWrite = nullptr;

    if (!CreatePipe(&hPipeInRead, &hPipeInWrite, nullptr, 0)
        || !CreatePipe(&hPipeOutRead, &hPipeOutWrite, nullptr, 0)) {
        if (hPipeInRead) CloseHandle(hPipeInRead);
        if (hPipeInWrite) CloseHandle(hPipeInWrite);
        if (hPipeOutRead) CloseHandle(hPipeOutRead);
        if (hPipeOutWrite) CloseHandle(hPipeOutWrite);
        if (errorOut)
            *errorOut = QStringLiteral("Failed to create SFTP ConPTY pipes");
        return false;
    }

    EmbSftpHpcon hPC = nullptr;
    // Wide 240-column PTY prevents sftp.exe from wrapping long filenames across lines
    const COORD ptySize{ 240, 40 };
    if (FAILED(conpty.create(ptySize, hPipeInRead, hPipeOutWrite, 0, &hPC)) || !hPC) {
        CloseHandle(hPipeInRead);
        CloseHandle(hPipeInWrite);
        CloseHandle(hPipeOutRead);
        CloseHandle(hPipeOutWrite);
        if (errorOut)
            *errorOut = QStringLiteral("CreatePseudoConsole failed for SFTP");
        return false;
    }

    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<BYTE> attrBuf(attrSize);
    LPPROC_THREAD_ATTRIBUTE_LIST attrList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());

    if (!InitializeProcThreadAttributeList(attrList, 1, 0, &attrSize)
        || !UpdateProcThreadAttribute(attrList, 0, kSftpProcThreadAttrPseudoConsole, hPC, sizeof(EmbSftpHpcon), nullptr, nullptr)) {
        DeleteProcThreadAttributeList(attrList);
        conpty.close(hPC);
        CloseHandle(hPipeInRead);
        CloseHandle(hPipeInWrite);
        CloseHandle(hPipeOutRead);
        CloseHandle(hPipeOutWrite);
        if (errorOut)
            *errorOut = QStringLiteral("Failed to attach SFTP ConPTY attribute");
        return false;
    }

    STARTUPINFOEXW siEx;
    ZeroMemory(&siEx, sizeof(siEx));
    siEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    siEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    siEx.StartupInfo.hStdInput = nullptr;
    siEx.StartupInfo.hStdOutput = nullptr;
    siEx.StartupInfo.hStdError = nullptr;
    siEx.lpAttributeList = attrList;

    const QString cmdLine = SshPtyTelemetrySource::buildWindowsCommandLine(sftpExe, buildSftpArguments(params));
    std::vector<wchar_t> cmdBuf(static_cast<size_t>(cmdLine.size()) + 1, L'\0');
    cmdLine.toWCharArray(cmdBuf.data());

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    const BOOL created = CreateProcessW(
        nullptr,
        cmdBuf.data(),
        nullptr,
        nullptr,
        FALSE,
        EXTENDED_STARTUPINFO_PRESENT,
        nullptr,
        nullptr,
        &siEx.StartupInfo,
        &pi);

    DeleteProcThreadAttributeList(attrList);
    CloseHandle(hPipeInRead);
    CloseHandle(hPipeOutWrite);

    if (!created) {
        conpty.close(hPC);
        CloseHandle(hPipeInWrite);
        CloseHandle(hPipeOutRead);
        if (errorOut)
            *errorOut = QStringLiteral("Failed to start sftp.exe");
        return false;
    }

    CloseHandle(pi.hThread);
    HANDLE hStopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    {
        QMutexLocker lock(&m_writeMutex);
        m_hPC = hPC;
        m_hPipeInWrite = hPipeInWrite;
        m_hPipeOutRead = hPipeOutRead;
        m_hProcess = pi.hProcess;
        m_hStopEvent = hStopEvent;
    }

    m_closing.store(false);
    m_ready.store(false);
    m_running.store(true);
    m_taskQueue.clear();
    m_hasActiveTask = false;
    m_taskOutputAccum.clear();

    emit busyChanged(true, QStringLiteral("Connecting SFTP..."));
    const QString password = params.value(QStringLiteral("password")).toString();
    m_readerThread = std::thread(&SftpClient::readerLoop, this, password);
    m_waitThread = std::thread(&SftpClient::processWatchLoop, this);
    return true;
#else
    Q_UNUSED(params)
    if (errorOut)
        *errorOut = QStringLiteral("SFTP ConPTY is supported on Windows");
    return false;
#endif
}

void SftpClient::disconnectFromHost()
{
    m_closing.store(true);
    const bool wasReady = m_ready.exchange(false);
    m_running.store(false);

#ifdef Q_OS_WIN
    void *hProc = nullptr;
    void *hPC = nullptr;
    void *hIn = nullptr;
    void *hStop = nullptr;
    {
        QMutexLocker lock(&m_writeMutex);
        hProc = m_hProcess;
        hPC = m_hPC;
        hIn = m_hPipeInWrite;
        hStop = m_hStopEvent;
        m_hPC = nullptr;
        m_hPipeInWrite = nullptr;
    }
    if (hStop)
        SetEvent(static_cast<HANDLE>(hStop));
    if (hProc) {
        DWORD code = 0;
        if (GetExitCodeProcess(static_cast<HANDLE>(hProc), &code) && code == STILL_ACTIVE)
            TerminateProcess(static_cast<HANDLE>(hProc), 0);
    }
    if (hPC) {
        const SftpConPtyApi conpty = resolveSftpConPtyApi();
        if (conpty.close)
            conpty.close(hPC);
    }
    if (hIn)
        CloseHandle(static_cast<HANDLE>(hIn));
#endif

    if (m_waitThread.joinable())
        m_waitThread.join();
    if (m_readerThread.joinable())
        m_readerThread.join();

    cleanupHandles();
    m_currentPath.clear();

    m_taskQueue.clear();
    m_hasActiveTask = false;
    m_taskOutputAccum.clear();

    if (wasReady)
        emit connectedChanged(false);
    emit busyChanged(false, QString());
}

void SftpClient::listDirectory(const QString &remotePath)
{
    if (!m_ready.load())
        return;
    const QString target = remotePath.trimmed();
    if (!target.isEmpty() && target != m_currentPath) {
        enqueueTask(Task{
            TaskKind::Cd,
            QStringLiteral("cd %1").arg(quoteSftpPath(target, false)),
            QStringLiteral("Opening %1...").arg(target),
            target,
            QString(),
            false
        });
        enqueueTask(Task{
            TaskKind::Pwd,
            QStringLiteral("pwd"),
            QStringLiteral("Reading directory..."),
            QString(),
            QString(),
            false
        });
    }
    enqueueTask(Task{
        TaskKind::List,
        QStringLiteral("ls -la"),
        QStringLiteral("Listing files..."),
        QString(),
        QString(),
        false
    });
}

void SftpClient::goUp()
{
    if (!m_ready.load())
        return;
    listDirectory(QStringLiteral(".."));
}

void SftpClient::makeDirectory(const QString &dirName)
{
    const QString clean = dirName.trimmed();
    if (!m_ready.load() || clean.isEmpty())
        return;
    enqueueTask(Task{
        TaskKind::Mkdir,
        QStringLiteral("mkdir %1").arg(quoteSftpPath(clean, false)),
        QStringLiteral("Creating folder %1...").arg(clean),
        clean,
        QString(),
        true
    });
}

void SftpClient::renameEntry(const QString &oldName, const QString &newName)
{
    const QString src = oldName.trimmed();
    const QString dst = newName.trimmed();
    if (!m_ready.load() || src.isEmpty() || dst.isEmpty() || src == dst)
        return;
    enqueueTask(Task{
        TaskKind::Rename,
        QStringLiteral("rename %1 %2").arg(quoteSftpPath(src, false), quoteSftpPath(dst, false)),
        QStringLiteral("Renaming %1 -> %2...").arg(src, dst),
        src + QStringLiteral(" → ") + dst,
        QString(),
        true
    });
}

void SftpClient::removeEntry(const QString &name, bool isDir)
{
    const QString clean = name.trimmed();
    if (!m_ready.load() || clean.isEmpty())
        return;
    enqueueTask(Task{
        TaskKind::Remove,
        QStringLiteral("%1 %2").arg(isDir ? QStringLiteral("rmdir") : QStringLiteral("rm"),
                                    quoteSftpPath(clean, false)),
        QStringLiteral("Removing %1...").arg(clean),
        clean,
        QString(),
        true
    });
}

void SftpClient::uploadLocalPaths(const QStringList &localPaths)
{
    if (!m_ready.load() || localPaths.isEmpty())
        return;

    int queued = 0;
    for (int i = 0; i < localPaths.size(); ++i) {
        const QFileInfo fi(localPaths.at(i));
        if (!fi.exists())
            continue;
        const bool isLast = (i == localPaths.size() - 1);
        const QString baseName = fi.fileName();
        if (fi.isDir()) {
            // Ensure remote target directory exists before recursive put -r
            enqueueTask(Task{
                TaskKind::Mkdir,
                QStringLiteral("mkdir %1").arg(quoteSftpPath(baseName, false)),
                QStringLiteral("Uploading folder %1...").arg(baseName),
                baseName,
                QString(),
                false
            });
            enqueueTask(Task{
                TaskKind::Upload,
                QStringLiteral("put -r %1 %2").arg(quoteSftpPath(fi.absoluteFilePath(), true),
                                                   quoteSftpPath(baseName, false)),
                QStringLiteral("Uploading folder %1...").arg(baseName),
                baseName,
                fi.absoluteFilePath(),
                isLast
            });
        } else {
            enqueueTask(Task{
                TaskKind::Upload,
                QStringLiteral("put %1").arg(quoteSftpPath(fi.absoluteFilePath(), true)),
                QStringLiteral("Uploading %1...").arg(baseName),
                baseName,
                fi.absoluteFilePath(),
                isLast
            });
        }
        ++queued;
    }

    if (queued > 0 && !m_taskQueue.isEmpty())
        m_taskQueue.last().refreshAfter = true;
}

void SftpClient::downloadRemoteEntry(const QString &name, bool isDir, const QString &localDestDir, const QString &overrideFileName)
{
    const QString cleanName = name.trimmed();
    if (!m_ready.load() || cleanName.isEmpty())
        return;

    QDir dir(localDestDir);
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));

    const QString destName = overrideFileName.trimmed().isEmpty() ? cleanName : overrideFileName.trimmed();
    const QString fullLocalPath = QDir::cleanPath(dir.filePath(destName));
    if (isDir)
        QDir().mkpath(fullLocalPath);

    enqueueTask(Task{
        TaskKind::Download,
        QStringLiteral("%1 %2 %3").arg(
            isDir ? QStringLiteral("get -r") : QStringLiteral("get"),
            quoteSftpPath(cleanName, false),
            quoteSftpPath(fullLocalPath, true)),
        QStringLiteral("Downloading %1...").arg(cleanName),
        cleanName,
        QDir::toNativeSeparators(fullLocalPath),
        false
    });
}

bool SftpClient::downloadEntryBlocking(const QString &name,
                                       bool isDir,
                                       const QString &localFullPath,
                                       QString *errorOut,
                                       int timeoutMs)
{
    const QString cleanName = name.trimmed();
    if (!m_ready.load() || cleanName.isEmpty() || localFullPath.trimmed().isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("SFTP is not connected");
        return false;
    }

    const QFileInfo fi(localFullPath);
    QDir().mkpath(isDir ? localFullPath : fi.absolutePath());

    const int token = m_nextSyncToken++;
    bool finished = false;
    bool succeeded = false;
    QString errText;

    QEventLoop loop;
    QMetaObject::Connection c1 = connect(this, &SftpClient::syncTransferDone, &loop,
        [&](int t, bool ok, const QString &err) {
            if (t == token) {
                finished = true;
                succeeded = ok;
                errText = err;
                loop.quit();
            }
        });
    QMetaObject::Connection c2 = connect(this, &SftpClient::connectedChanged, &loop,
        [&](bool ready) {
            if (!ready && !finished) {
                finished = true;
                succeeded = false;
                errText = QStringLiteral("SFTP disconnected during transfer");
                loop.quit();
            }
        });

    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, [&]() {
        if (!finished) {
            finished = true;
            succeeded = false;
            errText = QStringLiteral("SFTP download timed out");
            loop.quit();
        }
    });
    timer.start(qBound(5000, timeoutMs, 600000));

    enqueueTask(Task{
        TaskKind::Download,
        QStringLiteral("%1 %2 %3").arg(
            isDir ? QStringLiteral("get -r") : QStringLiteral("get"),
            quoteSftpPath(cleanName, false),
            quoteSftpPath(localFullPath, true)),
        QStringLiteral("Exporting %1...").arg(cleanName),
        cleanName,
        QDir::toNativeSeparators(localFullPath),
        false,
        token
    });

    if (!finished)
        loop.exec(QEventLoop::ExcludeUserInputEvents);

    disconnect(c1);
    disconnect(c2);

    if (!succeeded) {
        if (errorOut)
            *errorOut = errText.isEmpty() ? QStringLiteral("Download failed") : errText;
        return false;
    }
    return QFileInfo::exists(localFullPath);
}

void SftpClient::enqueueTask(const Task &task)
{
    m_taskQueue.enqueue(task);
    if (!m_hasActiveTask && m_ready.load())
        dispatchNextTask();
}

void SftpClient::dispatchNextTask()
{
    if (m_hasActiveTask || !m_ready.load())
        return;
    if (m_taskQueue.isEmpty()) {
        emit busyChanged(false, QString());
        return;
    }

    m_activeTask = m_taskQueue.dequeue();
    m_hasActiveTask = true;
    m_taskOutputAccum.clear();
    emit busyChanged(true, m_activeTask.statusText);

    const QByteArray line = (m_activeTask.command + QLatin1Char('\r')).toUtf8();
    if (!writeRaw(line)) {
        m_hasActiveTask = false;
        emit errorOccurred(QStringLiteral("Failed to write SFTP command"));
        emit busyChanged(false, QString());
    }
}

void SftpClient::handleTaskFinished(const Task &task, const QString &rawOutput)
{
    QString errLine;
    const bool hasErr = extractSftpErrorLine(rawOutput, &errLine);

    switch (task.kind) {
    case TaskKind::Pwd: {
        static const QRegularExpression kPwdRe(QStringLiteral("Remote working directory:\\s*(.+)"));
        const QRegularExpressionMatch m = kPwdRe.match(rawOutput);
        if (m.hasMatch()) {
            const QString nextPath = m.captured(1).trimmed();
            if (!nextPath.isEmpty() && (m_currentPath.isEmpty() || nextPath != m_currentPath)) {
                m_currentPath = nextPath;
                emit currentPathChanged(m_currentPath);
            }
        }
        break;
    }
    case TaskKind::List: {
        if (hasErr) {
            emit errorOccurred(errLine);
        } else {
            emit entriesChanged(parseLsOutput(rawOutput));
        }
        break;
    }
    case TaskKind::Cd: {
        if (hasErr)
            emit errorOccurred(errLine);
        break;
    }
    case TaskKind::Mkdir: {
        // Ignore "already exists" error when pre-creating directory for put -r
        if (hasErr && task.refreshAfter)
            emit errorOccurred(errLine);
        break;
    }
    case TaskKind::Rename: {
        if (hasErr)
            emit errorOccurred(errLine);
        else
            emit transferFinished(true, QStringLiteral("Renamed %1").arg(task.targetName), QString());
        break;
    }
    case TaskKind::Remove: {
        if (hasErr)
            emit errorOccurred(errLine);
        else
            emit transferFinished(true, QStringLiteral("Deleted %1").arg(task.targetName), QString());
        break;
    }
    case TaskKind::Upload: {
        if (hasErr)
            emit transferFinished(false, QStringLiteral("Upload failed (%1): %2").arg(task.targetName, errLine), QString());
        else
            emit transferFinished(true, QStringLiteral("Uploaded %1 -> %2").arg(task.targetName, m_currentPath), task.localPath);
        break;
    }
    case TaskKind::Download: {
        if (task.syncToken > 0) {
            emit syncTransferDone(task.syncToken, !hasErr, hasErr ? errLine : QString());
        } else {
            if (hasErr)
                emit transferFinished(false, QStringLiteral("Download failed (%1): %2").arg(task.targetName, errLine), QString());
            else
                emit transferFinished(true, QStringLiteral("Downloaded %1").arg(task.targetName), task.localPath);
        }
        break;
    }
    case TaskKind::None:
        break;
    }

    if (task.refreshAfter) {
        enqueueTask(Task{
            TaskKind::List,
            QStringLiteral("ls -la"),
            QStringLiteral("Refreshing..."),
            QString(),
            QString(),
            false
        });
    }
}

bool SftpClient::writeRaw(const QByteArray &data)
{
#ifdef Q_OS_WIN
    QMutexLocker lock(&m_writeMutex);
    if (!m_hPipeInWrite || !m_running.load())
        return false;
    const char *ptr = data.constData();
    int rem = data.size();
    while (rem > 0) {
        DWORD written = 0;
        if (!WriteFile(static_cast<HANDLE>(m_hPipeInWrite), ptr, static_cast<DWORD>(rem), &written, nullptr))
            return false;
        ptr += written;
        rem -= static_cast<int>(written);
    }
    return true;
#else
    Q_UNUSED(data)
    return false;
#endif
}

void SftpClient::readerLoop(QString initialPassword)
{
#ifdef Q_OS_WIN
    char buf[4096];
    bool passwordSubmitted = initialPassword.isEmpty();
    int lastRow = 1;
    bool lineHasContent = false;
    QByteArray pendingEsc;
    QString streamBuf;

    // Capture pipe read handle once before loop so ReadFile never competes with
    // blocking WriteFile holding m_writeMutex (prevents ConPTY pipe deadlock).
    HANDLE hRead = nullptr;
    {
        QMutexLocker lock(&m_writeMutex);
        hRead = static_cast<HANDLE>(m_hPipeOutRead);
    }
    if (!hRead)
        return;

    // Keep draining hRead until EOF even while m_closing is true so ClosePseudoConsole()
    // can always flush and return immediately without deadlocking the GUI thread.
    while (true) {
        DWORD bytesRead = 0;
        const BOOL ok = ReadFile(hRead, buf, sizeof(buf), &bytesRead, nullptr);
        if (!ok || bytesRead == 0)
            break;
        if (m_closing.load())
            continue;

        const QByteArray norm = SshPtyTelemetrySource::normalizeConPtyChunk(
            QByteArray(buf, static_cast<int>(bytesRead)), &lastRow, &pendingEsc, &lineHasContent);
        const QString plain = ProtocolUtils::formatTerminalPlainText(norm);
        if (plain.isEmpty())
            continue;

        streamBuf.append(plain);

        if (!passwordSubmitted && !m_ready.load()) {
            const QString tail = streamBuf.right(256).toLower();
            if (looksLikeSftpPasswordPrompt(tail)) {
                writeRaw((initialPassword + QLatin1Char('\r')).toUtf8());
                passwordSubmitted = true;
                initialPassword.fill(QLatin1Char('\0'));
                initialPassword.clear();
                streamBuf.clear();
                continue;
            }
        }

        // Check for interactive `sftp>` prompt boundary
        int promptIdx = streamBuf.indexOf(QStringLiteral("sftp>"));
        while (promptIdx >= 0) {
            const QString segment = streamBuf.left(promptIdx);
            // Advance past "sftp>" and optional trailing space
            int nextStart = promptIdx + 5;
            if (nextStart < streamBuf.size() && streamBuf.at(nextStart) == QLatin1Char(' '))
                ++nextStart;
            streamBuf.remove(0, nextStart);

            if (!m_ready.load()) {
                m_ready.store(true);
                QMetaObject::invokeMethod(this, [this]() {
                    emit connectedChanged(true);
                    enqueueTask(Task{ TaskKind::Pwd, QStringLiteral("pwd"), QStringLiteral("Opening home..."), {}, {}, false });
                    enqueueTask(Task{ TaskKind::List, QStringLiteral("ls -la"), QStringLiteral("Listing files..."), {}, {}, false });
                }, Qt::QueuedConnection);
            } else {
                QMetaObject::invokeMethod(this, [this, segment]() {
                    m_taskOutputAccum.append(segment);
                    if (m_hasActiveTask) {
                        const Task finished = m_activeTask;
                        const QString out = m_taskOutputAccum;
                        m_hasActiveTask = false;
                        m_taskOutputAccum.clear();
                        handleTaskFinished(finished, out);
                        dispatchNextTask();
                    }
                }, Qt::QueuedConnection);
            }

            promptIdx = streamBuf.indexOf(QStringLiteral("sftp>"));
        }

        // Keep partial output flowing into active task accumulator without losing prompt prefix
        if (m_ready.load() && streamBuf.size() > 64) {
            const QString safePrefix = streamBuf.left(streamBuf.size() - 16);
            streamBuf.remove(0, safePrefix.size());
            QMetaObject::invokeMethod(this, [this, safePrefix]() {
                if (m_hasActiveTask)
                    m_taskOutputAccum.append(safePrefix);
            }, Qt::QueuedConnection);
        }
    }

    if (!initialPassword.isEmpty()) {
        initialPassword.fill(QLatin1Char('\0'));
        initialPassword.clear();
    }

    const bool wasClosing = m_closing.load();
    const bool wasReady = m_ready.exchange(false);
    m_running.store(false);
    if (!wasClosing) {
        QMetaObject::invokeMethod(this, [this, wasReady]() {
            m_taskQueue.clear();
            m_hasActiveTask = false;
            emit busyChanged(false, QString());
            if (wasReady)
                emit connectedChanged(false);
            else
                emit errorOccurred(QStringLiteral("SFTP connection closed (verify SSH auth / SFTP subsystem)"));
        }, Qt::QueuedConnection);
    }
#else
    Q_UNUSED(initialPassword)
#endif
}

void SftpClient::processWatchLoop()
{
#ifdef Q_OS_WIN
    HANDLE hProc = nullptr;
    HANDLE hStop = nullptr;
    {
        QMutexLocker lock(&m_writeMutex);
        hProc = static_cast<HANDLE>(m_hProcess);
        hStop = static_cast<HANDLE>(m_hStopEvent);
    }
    if (!hProc)
        return;

    HANDLE handles[2] = { hProc, hStop };
    const DWORD waitRes = WaitForMultipleObjects(hStop ? 2u : 1u, handles, FALSE, INFINITE);
    if (waitRes == WAIT_OBJECT_0 && !m_closing.load()) {
        Sleep(60);
        void *hPC = nullptr;
        {
            QMutexLocker lock(&m_writeMutex);
            hPC = m_hPC;
            m_hPC = nullptr;
        }
        if (hPC) {
            const SftpConPtyApi conpty = resolveSftpConPtyApi();
            if (conpty.close)
                conpty.close(hPC);
        }
    }
#endif
}

void SftpClient::cleanupHandles()
{
#ifdef Q_OS_WIN
    void *hPC = nullptr;
    void *hIn = nullptr;
    void *hOut = nullptr;
    void *hProc = nullptr;
    void *hStop = nullptr;
    {
        QMutexLocker lock(&m_writeMutex);
        hPC = m_hPC;
        hIn = m_hPipeInWrite;
        hOut = m_hPipeOutRead;
        hProc = m_hProcess;
        hStop = m_hStopEvent;
        m_hPC = nullptr;
        m_hPipeInWrite = nullptr;
        m_hPipeOutRead = nullptr;
        m_hProcess = nullptr;
        m_hStopEvent = nullptr;
    }
    if (hProc) {
        DWORD code = 0;
        if (GetExitCodeProcess(static_cast<HANDLE>(hProc), &code) && code == STILL_ACTIVE)
            TerminateProcess(static_cast<HANDLE>(hProc), 0);
    }
    if (hPC) {
        const SftpConPtyApi conpty = resolveSftpConPtyApi();
        if (conpty.close)
            conpty.close(hPC);
    }
    if (hIn) CloseHandle(static_cast<HANDLE>(hIn));
    if (hOut) CloseHandle(static_cast<HANDLE>(hOut));
    if (hProc) CloseHandle(static_cast<HANDLE>(hProc));
    if (hStop) CloseHandle(static_cast<HANDLE>(hStop));
#endif
}
