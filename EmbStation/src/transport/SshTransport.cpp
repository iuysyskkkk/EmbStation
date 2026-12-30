#include "SshTransport.h"
#include "core/ProtocolUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QStandardPaths>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

using EmbHpcon = void *;
constexpr DWORD_PTR kProcThreadAttrPseudoConsole = 0x00020016u;

using FnCreatePseudoConsole = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, EmbHpcon *);
using FnResizePseudoConsole = HRESULT(WINAPI *)(EmbHpcon, COORD);
using FnClosePseudoConsole = void(WINAPI *)(EmbHpcon);

struct ConPtyApi {
    FnCreatePseudoConsole create = nullptr;
    FnResizePseudoConsole resize = nullptr;
    FnClosePseudoConsole close = nullptr;

    bool isValid() const { return create && resize && close; }
};

ConPtyApi resolveConPtyApi()
{
    static ConPtyApi api = []() {
        ConPtyApi a;
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        if (k32) {
            a.create = reinterpret_cast<FnCreatePseudoConsole>(GetProcAddress(k32, "CreatePseudoConsole"));
            a.resize = reinterpret_cast<FnResizePseudoConsole>(GetProcAddress(k32, "ResizePseudoConsole"));
            a.close = reinterpret_cast<FnClosePseudoConsole>(GetProcAddress(k32, "ClosePseudoConsole"));
        }
        return a;
    }();
    return api;
}

struct EmbDataBlob {
    DWORD cbData;
    BYTE *pbData;
};

using FnCryptProtectData = BOOL(WINAPI *)(EmbDataBlob *, LPCWSTR, EmbDataBlob *, PVOID, PVOID, DWORD, EmbDataBlob *);
using FnCryptUnprotectData = BOOL(WINAPI *)(EmbDataBlob *, LPWSTR *, EmbDataBlob *, PVOID, PVOID, DWORD, EmbDataBlob *);

struct DpapiApi {
    FnCryptProtectData protect = nullptr;
    FnCryptUnprotectData unprotect = nullptr;
};

DpapiApi resolveDpapiApi()
{
    static DpapiApi api = []() {
        DpapiApi a;
        HMODULE c32 = LoadLibraryW(L"crypt32.dll");
        if (c32) {
            a.protect = reinterpret_cast<FnCryptProtectData>(GetProcAddress(c32, "CryptProtectData"));
            a.unprotect = reinterpret_cast<FnCryptUnprotectData>(GetProcAddress(c32, "CryptUnprotectData"));
        }
        return a;
    }();
    return api;
}

QString quoteWindowsArg(const QString &arg)
{
    if (arg.isEmpty())
        return QStringLiteral("\"\"");
    bool needsQuote = false;
    for (const QChar c : arg) {
        if (c == QLatin1Char(' ') || c == QLatin1Char('\t') || c == QLatin1Char('"')) {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote)
        return arg;

    QString out;
    out.reserve(arg.size() + 8);
    out.append(QLatin1Char('"'));
    int backslashes = 0;
    for (const QChar c : arg) {
        if (c == QLatin1Char('\\')) {
            ++backslashes;
        } else if (c == QLatin1Char('"')) {
            out.append(QString(backslashes * 2 + 1, QLatin1Char('\\')));
            out.append(QLatin1Char('"'));
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                out.append(QString(backslashes, QLatin1Char('\\')));
                backslashes = 0;
            }
            out.append(c);
        }
    }
    if (backslashes > 0)
        out.append(QString(backslashes * 2, QLatin1Char('\\')));
    out.append(QLatin1Char('"'));
    return out;
}

QString winErrorText(DWORD err)
{
    wchar_t *msgBuf = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);
    QString text;
    if (len > 0 && msgBuf) {
        text = QString::fromWCharArray(msgBuf, static_cast<int>(len)).trimmed();
        LocalFree(msgBuf);
    }
    if (text.isEmpty())
        text = QStringLiteral("Win32 error %1").arg(err);
    return text;
}

bool looksLikePasswordPrompt(const QString &recentLower)
{
    const QString trimmed = recentLower.trimmed();
    if (trimmed.isEmpty())
        return false;
    // Match OpenSSH password / passphrase prompts such as:
    // "root@192.168.1.50's password:" or "Enter passphrase for key '...':"
    const int pwIdx = trimmed.lastIndexOf(QStringLiteral("password:"));
    if (pwIdx >= 0 && trimmed.size() - pwIdx <= 32)
        return true;
    const int ppIdx = trimmed.lastIndexOf(QStringLiteral("passphrase"));
    if (ppIdx >= 0 && trimmed.endsWith(QLatin1Char(':')))
        return true;
    return false;
}

bool looksLikeHostKeyPrompt(const QString &recentLower)
{
    return recentLower.contains(QStringLiteral("continue connecting (yes/no"))
        || recentLower.contains(QStringLiteral("fingerprint)"));
}

bool looksLikeLocalSshDiagnostic(const QString &plainLower)
{
    const QString t = plainLower.trimmed();
    if (t.isEmpty())
        return true;
    static const QStringList kDiagTokens = {
        QStringLiteral("ssh:"),
        QStringLiteral("banner exchange:"),
        QStringLiteral("connection refused"),
        QStringLiteral("connection timed out"),
        QStringLiteral("connection closed by"),
        QStringLiteral("connection reset by"),
        QStringLiteral("no route to host"),
        QStringLiteral("could not resolve"),
        QStringLiteral("permission denied"),
        QStringLiteral("authentication failed"),
        QStringLiteral("host key verification failed"),
        QStringLiteral("warning: permanently added"),
        QStringLiteral("the authenticity of host"),
        QStringLiteral("are you sure you want to continue connecting"),
        QStringLiteral("password:"),
        QStringLiteral("passphrase")
    };
    for (const QString &tok : kDiagTokens) {
        if (t.contains(tok))
            return true;
    }
    return false;
}

} // namespace
#endif // Q_OS_WIN

SshPtyTelemetrySource::SshPtyTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
}

SshPtyTelemetrySource::~SshPtyTelemetrySource()
{
    close();
}

QString SshPtyTelemetrySource::endpointSummary() const
{
    return m_summary;
}

QString SshPtyTelemetrySource::detectSshExecutable()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (!found.isEmpty() && QFileInfo::exists(found))
        return QDir::toNativeSeparators(found);

#ifdef Q_OS_WIN
    const QStringList candidates = {
        QStringLiteral("C:/Windows/System32/OpenSSH/ssh.exe"),
        QStringLiteral("C:/Program Files/Git/usr/bin/ssh.exe"),
        QStringLiteral("C:/Program Files (x86)/Git/usr/bin/ssh.exe")
    };
    for (const QString &cand : candidates) {
        if (QFileInfo::exists(cand))
            return QDir::toNativeSeparators(cand);
    }
#endif
    return QString();
}

QStringList SshPtyTelemetrySource::buildSshArguments(const QVariantMap &params)
{
    const QString host = params.value(QStringLiteral("host")).toString().trimmed();
    const int port = qBound(1, params.value(QStringLiteral("port"), 22).toInt(), 65535);
    const QString user = params.value(QStringLiteral("username")).toString().trimmed();
    const QString keyPath = params.value(QStringLiteral("keyPath")).toString().trimmed();
    const QString extraArgs = params.value(QStringLiteral("extraArgs")).toString().trimmed();

    QStringList args;
    args << QStringLiteral("-tt");
    args << QStringLiteral("-p") << QString::number(port);
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveInterval=15");
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveCountMax=3");
    args << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new");
    args << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=10");

    if (!keyPath.isEmpty())
        args << QStringLiteral("-i") << QDir::toNativeSeparators(keyPath);

    if (!extraArgs.isEmpty()) {
        // Simple whitespace split with basic quote awareness
        QString cur;
        bool inQuotes = false;
        for (const QChar ch : extraArgs) {
            if (ch == QLatin1Char('"')) {
                inQuotes = !inQuotes;
            } else if (ch.isSpace() && !inQuotes) {
                if (!cur.isEmpty()) {
                    args << cur;
                    cur.clear();
                }
            } else {
                cur.append(ch);
            }
        }
        if (!cur.isEmpty())
            args << cur;
    }

    const QString target = user.isEmpty() ? host : (user + QLatin1Char('@') + host);
    args << target;
    return args;
}

QString SshPtyTelemetrySource::buildWindowsCommandLine(const QString &executable, const QStringList &args)
{
#ifdef Q_OS_WIN
    QStringList parts;
    parts.reserve(args.size() + 1);
    parts << quoteWindowsArg(executable);
    for (const QString &a : args)
        parts << quoteWindowsArg(a);
    return parts.join(QLatin1Char(' '));
#else
    QStringList parts;
    parts << executable << args;
    return parts.join(QLatin1Char(' '));
#endif
}

QByteArray SshPtyTelemetrySource::normalizeConPtyChunk(const QByteArray &raw,
                                                       int *lastRowInOut,
                                                       QByteArray *pendingEscInOut,
                                                       bool *lineHasContentInOut)
{
    QByteArray data;
    if (pendingEscInOut && !pendingEscInOut->isEmpty()) {
        data = *pendingEscInOut;
        pendingEscInOut->clear();
        data.append(raw);
    } else {
        data = raw;
    }

    if (data.isEmpty())
        return data;

    int curRow = lastRowInOut ? *lastRowInOut : 1;
    bool lineHasContent = lineHasContentInOut ? *lineHasContentInOut : false;
    QByteArray out;
    out.reserve(data.size() + 32);

    const int n = data.size();
    for (int i = 0; i < n; ++i) {
        const unsigned char b = static_cast<unsigned char>(data.at(i));
        if (b == '\n') {
            ++curRow;
            lineHasContent = false;
            out.append('\n');
            continue;
        }
        if (b == 0x1B) {
            if (i + 1 >= n) {
                // Incomplete escape at end of chunk: carry over to next ReadFile chunk
                if (pendingEscInOut)
                    *pendingEscInOut = data.mid(i);
                break;
            }
            const unsigned char next = static_cast<unsigned char>(data.at(i + 1));
            if (next == '[') {
                int j = i + 2;
                while (j < n) {
                    const unsigned char ch = static_cast<unsigned char>(data.at(j));
                    if (ch >= 0x40 && ch <= 0x7E)
                        break;
                    ++j;
                }
                if (j >= n) {
                    // Truncated CSI across 4KB/32KB pipe read boundary: carry over cleanly
                    if (pendingEscInOut && (n - i) <= 64)
                        *pendingEscInOut = data.mid(i);
                    break;
                }
                const char cmd = data.at(j);
                const QByteArray body = data.mid(i + 2, j - (i + 2));
                const bool isPrivate = !body.isEmpty() && (body.at(0) == '?' || body.at(0) == '>' || body.at(0) == '!');

                // Convert ConPTY vertical cursor jumps (ESC[row;colH / f) into line breaks
                // so multi-line files/MOTD render line-by-line without dumping blank blocks
                // from terminal-size probes (e.g. BusyBox `resize` sending ESC[999;999H).
                if (!isPrivate && (cmd == 'H' || cmd == 'f')) {
                    int targetRow = 1;
                    int targetCol = 1;
                    if (!body.isEmpty()) {
                        const QList<QByteArray> parts = body.split(';');
                        if (!parts.isEmpty() && !parts.at(0).isEmpty())
                            targetRow = qMax(1, parts.at(0).toInt());
                        if (parts.size() >= 2 && !parts.at(1).isEmpty())
                            targetCol = qMax(1, parts.at(1).toInt());
                    }
                    if (targetRow != curRow) {
                        int breaks = 0;
                        if (targetRow > curRow) {
                            const int delta = targetRow - curRow;
                            if (delta == 1) {
                                breaks = lineHasContent ? 1 : 0;
                            } else if (delta == 2) {
                                breaks = lineHasContent ? 2 : 1;
                            } else {
                                // Large vertical jump (screen reposition / `resize` probe):
                                // finish current line only, never dump a block of blank lines.
                                breaks = lineHasContent ? 1 : 0;
                            }
                        } else if (lineHasContent) {
                            breaks = 1;
                        }
                        for (int k = 0; k < breaks; ++k)
                            out.append('\n');
                        if (breaks > 0)
                            lineHasContent = false;
                        curRow = targetRow;
                    }
                    if (targetCol > 1 && lineHasContent)
                        out.append("\x1b[" + QByteArray::number(targetCol) + "G");
                    i = j;
                    continue;
                }

                // CNL (ESC[nE): Cursor Next Line -> cap large jumps so screen probes don't dump blanks
                if (!isPrivate && cmd == 'E') {
                    const int rawCount = qMax(1, body.isEmpty() ? 1 : body.toInt());
                    const int count = (rawCount <= 2) ? rawCount : 1;
                    for (int k = 0; k < count; ++k)
                        out.append('\n');
                    curRow += rawCount;
                    lineHasContent = false;
                    i = j;
                    continue;
                }

                // Strip ConPTY full-screen erase (ESC[2J / ESC[3J) so it never wipes preceding lines
                if (!isPrivate && cmd == 'J' && (body == "2" || body == "3")) {
                    if (lineHasContent) {
                        out.append('\n');
                        lineHasContent = false;
                    }
                    i = j;
                    continue;
                }

                // Preserve other complete CSI sequences verbatim (e.g. SGR colors, EL, CHA, CUB)
                out.append(data.constData() + i, j - i + 1);
                i = j;
                continue;
            }
            if (next == ']') {
                // OSC sequence: ESC ] ... (BEL or ST)
                int j = i + 2;
                bool closed = false;
                while (j < n) {
                    const unsigned char ch = static_cast<unsigned char>(data.at(j));
                    if (ch == 0x07) {
                        closed = true;
                        break;
                    }
                    if (ch == 0x1B && j + 1 < n && data.at(j + 1) == '\\') {
                        ++j;
                        closed = true;
                        break;
                    }
                    ++j;
                }
                if (!closed) {
                    if (pendingEscInOut && (n - i) <= 256)
                        *pendingEscInOut = data.mid(i);
                    break;
                }
                // Drop OSC (window title etc.) cleanly instead of leaking into log bytes
                i = j;
                continue;
            }
        }
        if (b >= 0x20 || b == '\t')
            lineHasContent = true;
        out.append(static_cast<char>(b));
    }

    if (lastRowInOut)
        *lastRowInOut = curRow;
    if (lineHasContentInOut)
        *lineHasContentInOut = lineHasContent;
    return out;
}

QString SshPtyTelemetrySource::protectSecretBase64(const QString &plain)
{
    if (plain.isEmpty())
        return QString();
#ifdef Q_OS_WIN
    const DpapiApi api = resolveDpapiApi();
    if (!api.protect)
        return QString();

    const QByteArray utf8 = plain.toUtf8();
    const QByteArray entropyBytes("EmbStation-SSH-DPAPI-v1");

    EmbDataBlob inBlob{ static_cast<DWORD>(utf8.size()), reinterpret_cast<BYTE *>(const_cast<char *>(utf8.constData())) };
    EmbDataBlob entropy{ static_cast<DWORD>(entropyBytes.size()), reinterpret_cast<BYTE *>(const_cast<char *>(entropyBytes.constData())) };
    EmbDataBlob outBlob{ 0, nullptr };

    constexpr DWORD kCryptProtectUiForbidden = 0x01u;
    if (!api.protect(&inBlob, L"EmbStation SSH Credential", &entropy, nullptr, nullptr, kCryptProtectUiForbidden, &outBlob))
        return QString();

    QByteArray cipher(reinterpret_cast<const char *>(outBlob.pbData), static_cast<int>(outBlob.cbData));
    LocalFree(outBlob.pbData);
    return QStringLiteral("dpapi:") + QString::fromLatin1(cipher.toBase64());
#else
    return QString();
#endif
}

QString SshPtyTelemetrySource::unprotectSecretBase64(const QString &cipher)
{
    if (!cipher.startsWith(QStringLiteral("dpapi:")))
        return QString();
#ifdef Q_OS_WIN
    const DpapiApi api = resolveDpapiApi();
    if (!api.unprotect)
        return QString();

    const QByteArray raw = QByteArray::fromBase64(cipher.mid(6).toLatin1());
    if (raw.isEmpty())
        return QString();

    const QByteArray entropyBytes("EmbStation-SSH-DPAPI-v1");
    EmbDataBlob inBlob{ static_cast<DWORD>(raw.size()), reinterpret_cast<BYTE *>(const_cast<char *>(raw.constData())) };
    EmbDataBlob entropy{ static_cast<DWORD>(entropyBytes.size()), reinterpret_cast<BYTE *>(const_cast<char *>(entropyBytes.constData())) };
    EmbDataBlob outBlob{ 0, nullptr };

    constexpr DWORD kCryptProtectUiForbidden = 0x01u;
    if (!api.unprotect(&inBlob, nullptr, &entropy, nullptr, nullptr, kCryptProtectUiForbidden, &outBlob))
        return QString();

    const QString plain = QString::fromUtf8(reinterpret_cast<const char *>(outBlob.pbData), static_cast<int>(outBlob.cbData));
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return plain;
#else
    return QString();
#endif
}

bool SshPtyTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();

    const QString host = params.value(QStringLiteral("host")).toString().trimmed();
    if (host.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("SSH host / IP cannot be empty");
        return false;
    }

#ifdef Q_OS_WIN
    const ConPtyApi conpty = resolveConPtyApi();
    if (!conpty.isValid()) {
        if (errorOut)
            *errorOut = QStringLiteral("Windows ConPTY API unavailable (requires Windows 10 1809 or newer)");
        return false;
    }

    QString sshExe = params.value(QStringLiteral("sshPath")).toString().trimmed();
    if (sshExe.isEmpty())
        sshExe = detectSshExecutable();
    if (sshExe.isEmpty() || !QFileInfo::exists(sshExe)) {
        if (errorOut)
            *errorOut = QStringLiteral("OpenSSH client (ssh.exe) not found in PATH or System32\\OpenSSH");
        return false;
    }

    const int port = qBound(1, params.value(QStringLiteral("port"), 22).toInt(), 65535);
    const QString user = params.value(QStringLiteral("username")).toString().trimmed();
    const QString password = params.value(QStringLiteral("password")).toString();
    const SHORT cols = static_cast<SHORT>(qBound(80, params.value(QStringLiteral("cols"), 240).toInt(), 512));
    const SHORT rows = static_cast<SHORT>(qBound(12, params.value(QStringLiteral("rows"), 40).toInt(), 120));

    HANDLE hPipeInRead = nullptr;
    HANDLE hPipeInWrite = nullptr;
    HANDLE hPipeOutRead = nullptr;
    HANDLE hPipeOutWrite = nullptr;

    if (!CreatePipe(&hPipeInRead, &hPipeInWrite, nullptr, 0)
        || !CreatePipe(&hPipeOutRead, &hPipeOutWrite, nullptr, 0)) {
        const DWORD err = GetLastError();
        if (hPipeInRead) CloseHandle(hPipeInRead);
        if (hPipeInWrite) CloseHandle(hPipeInWrite);
        if (hPipeOutRead) CloseHandle(hPipeOutRead);
        if (hPipeOutWrite) CloseHandle(hPipeOutWrite);
        if (errorOut)
            *errorOut = QStringLiteral("Failed to create ConPTY pipes: %1").arg(winErrorText(err));
        return false;
    }

    EmbHpcon hPC = nullptr;
    const COORD ptySize{ cols, rows };
    const HRESULT hr = conpty.create(ptySize, hPipeInRead, hPipeOutWrite, 0, &hPC);
    if (FAILED(hr) || !hPC) {
        CloseHandle(hPipeInRead);
        CloseHandle(hPipeInWrite);
        CloseHandle(hPipeOutRead);
        CloseHandle(hPipeOutWrite);
        if (errorOut)
            *errorOut = QStringLiteral("CreatePseudoConsole failed (HRESULT 0x%1)")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
        return false;
    }

    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<BYTE> attrBuf(attrSize);
    LPPROC_THREAD_ATTRIBUTE_LIST attrList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());

    if (!InitializeProcThreadAttributeList(attrList, 1, 0, &attrSize)
        || !UpdateProcThreadAttribute(attrList, 0, kProcThreadAttrPseudoConsole, hPC, sizeof(EmbHpcon), nullptr, nullptr)) {
        const DWORD err = GetLastError();
        DeleteProcThreadAttributeList(attrList);
        conpty.close(hPC);
        CloseHandle(hPipeInRead);
        CloseHandle(hPipeInWrite);
        CloseHandle(hPipeOutRead);
        CloseHandle(hPipeOutWrite);
        if (errorOut)
            *errorOut = QStringLiteral("Failed to bind ConPTY process attribute: %1").arg(winErrorText(err));
        return false;
    }

    STARTUPINFOEXW siEx;
    ZeroMemory(&siEx, sizeof(siEx));
    siEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    // Explicitly null standard handles + STARTF_USESTDHANDLES so Windows wires
    // the child's stdin/stdout/stderr to the PseudoConsole instead of inheriting parent pipes.
    siEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    siEx.StartupInfo.hStdInput = nullptr;
    siEx.StartupInfo.hStdOutput = nullptr;
    siEx.StartupInfo.hStdError = nullptr;
    siEx.lpAttributeList = attrList;

    const QStringList args = buildSshArguments(params);
    const QString cmdLine = buildWindowsCommandLine(sshExe, args);
    std::vector<wchar_t> cmdBuf(static_cast<size_t>(cmdLine.size()) + 1, L'\0');
    cmdLine.toWCharArray(cmdBuf.data());

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    // NOTE: Do NOT pass CREATE_NO_WINDOW or STARTF_USESHOWWINDOW with PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE;
    // ConPTY itself is headless, and CREATE_NO_WINDOW breaks pseudo-console attachment on Windows 10/11.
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
    const DWORD createErr = GetLastError();

    DeleteProcThreadAttributeList(attrList);
    // Close our side of the child-attached pipe ends so EOF fires cleanly on exit
    CloseHandle(hPipeInRead);
    CloseHandle(hPipeOutWrite);

    if (!created) {
        conpty.close(hPC);
        CloseHandle(hPipeInWrite);
        CloseHandle(hPipeOutRead);
        if (errorOut)
            *errorOut = QStringLiteral("Failed to start ssh.exe: %1").arg(winErrorText(createErr));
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

    {
        QMutexLocker rxLock(&m_rxMutex);
        m_pendingRx.clear();
    }
    m_rxDispatchScheduled.store(false);
    m_closing.store(false);
    m_authenticated.store(false);
    m_connected.store(true);
    m_summary = QStringLiteral("SSH · %1%2:%3")
                    .arg(user.isEmpty() ? QString() : (user + QLatin1Char('@')), host)
                    .arg(port);

    emit phaseChanged(QStringLiteral("Connecting"));
    emit connectedChanged(true);
    m_readerThread = std::thread(&SshPtyTelemetrySource::readerLoop, this, password);
    m_waitThread = std::thread(&SshPtyTelemetrySource::processWatchLoop, this);
    return true;
#else
    Q_UNUSED(params)
    if (errorOut)
        *errorOut = QStringLiteral("SSH ConPTY transport is currently supported on Windows");
    return false;
#endif
}

void SshPtyTelemetrySource::dispatchPendingRx()
{
    QByteArray batch;
    {
        QMutexLocker lock(&m_rxMutex);
        batch.swap(m_pendingRx);
        m_rxDispatchScheduled.store(false);
    }
    if (!batch.isEmpty())
        emit bytesReceived(batch);
}

void SshPtyTelemetrySource::readerLoop(QString initialPassword)
{
#ifdef Q_OS_WIN
    std::vector<char> buf(32768);
    bool passwordSubmitted = initialPassword.isEmpty();
    bool awaitingInteractivePassword = false;
    int lastPtyRow = 1;
    bool lineHasContent = false;
    QByteArray pendingEsc;
    QString recentPromptTail;

    // Capture pipe read handle once before the loop so ReadFile never competes with
    // blocking WriteFile calls holding m_writeMutex (prevents ConPTY pipe deadlock).
    HANDLE hRead = nullptr;
    {
        QMutexLocker lock(&m_writeMutex);
        hRead = static_cast<HANDLE>(m_hPipeOutRead);
    }
    if (!hRead)
        return;

    // Keep draining hRead until EOF even while m_closing is true!
    // Per Microsoft ConPTY spec, ClosePseudoConsole() synchronously flushes remaining output
    // to the output pipe; stopping ReadFile early deadlocks ClosePseudoConsole() on the GUI thread.
    while (true) {
        if (!m_closing.load()) {
            // Gentle backpressure if GUI thread falls behind during extreme flood (> 1 MB queued)
            while (!m_closing.load()) {
                int pendingSize = 0;
                {
                    QMutexLocker rxLock(&m_rxMutex);
                    pendingSize = m_pendingRx.size();
                }
                if (pendingSize < 1024 * 1024)
                    break;
                Sleep(5);
            }
        }

        DWORD bytesRead = 0;
        const BOOL ok = ReadFile(hRead, buf.data(), static_cast<DWORD>(buf.size()), &bytesRead, nullptr);
        if (!ok || bytesRead == 0)
            break;

        // While closing, purely drain and discard bytes so ClosePseudoConsole() can never block
        if (m_closing.load())
            continue;

        const QByteArray rawChunk(buf.data(), static_cast<int>(bytesRead));
        const QByteArray chunk = normalizeConPtyChunk(rawChunk, &lastPtyRow, &pendingEsc, &lineHasContent);

        // Only scan for OpenSSH login/host-key prompts prior to authentication so
        // high-throughput post-login floods pay zero text-decoding overhead here.
        if (!m_authenticated.load()) {
            const QString plain = ProtocolUtils::formatTerminalPlainText(chunk);
            if (!plain.isEmpty()) {
                const QString lower = plain.toLower();
                recentPromptTail.append(lower);
                if (recentPromptTail.size() > 300)
                    recentPromptTail = recentPromptTail.right(300);

                if (looksLikePasswordPrompt(recentPromptTail)) {
                    QMetaObject::invokeMethod(this, [this]() {
                        emit phaseChanged(QStringLiteral("Authenticating"));
                    }, Qt::QueuedConnection);

                    if (!passwordSubmitted) {
                        const QByteArray pwLine = (initialPassword + QLatin1Char('\r')).toUtf8();
                        QString writeErr;
                        sendBytes(pwLine, &writeErr);
                        passwordSubmitted = true;
                        initialPassword.fill(QLatin1Char('\0'));
                        initialPassword.clear();
                        recentPromptTail.clear();
                        QMetaObject::invokeMethod(this, [this]() {
                            emit infoMessage(QStringLiteral("Authenticating with saved/entered password..."));
                        }, Qt::QueuedConnection);
                    } else if (!awaitingInteractivePassword) {
                        awaitingInteractivePassword = true;
                        recentPromptTail.clear();
                        QMetaObject::invokeMethod(this, [this]() {
                            emit awaitingPasswordChanged(true);
                            emit infoMessage(QStringLiteral("Password required — type password directly in terminal and press Enter"));
                        }, Qt::QueuedConnection);
                    }
                } else if (looksLikeHostKeyPrompt(recentPromptTail)) {
                    QMetaObject::invokeMethod(this, [this]() {
                        emit phaseChanged(QStringLiteral("Authenticating"));
                        emit infoMessage(QStringLiteral("Host key confirmation required — type yes and press Enter"));
                    }, Qt::QueuedConnection);
                } else if (!looksLikeLocalSshDiagnostic(lower)) {
                    m_authenticated.store(true);
                    awaitingInteractivePassword = false;
                    recentPromptTail.clear();
                    QMetaObject::invokeMethod(this, [this]() {
                        emit awaitingPasswordChanged(false);
                        emit phaseChanged(QStringLiteral("Connected"));
                        emit infoMessage(QStringLiteral("SSH connected — interactive shell ready"));
                    }, Qt::QueuedConnection);
                }
            }
        }

        if (!chunk.isEmpty()) {
            bool scheduleNow = false;
            {
                QMutexLocker rxLock(&m_rxMutex);
                m_pendingRx.append(chunk);
                if (!m_rxDispatchScheduled.exchange(true))
                    scheduleNow = true;
            }
            if (scheduleNow) {
                QMetaObject::invokeMethod(this, &SshPtyTelemetrySource::dispatchPendingRx, Qt::QueuedConnection);
            }
        }
    }

    // Scrub password from memory even if prompt never appeared
    if (!initialPassword.isEmpty()) {
        initialPassword.fill(QLatin1Char('\0'));
        initialPassword.clear();
    }

    DWORD exitCode = 0;
    bool hasExitCode = false;
    {
        QMutexLocker lock(&m_writeMutex);
        if (m_hProcess) {
            WaitForSingleObject(static_cast<HANDLE>(m_hProcess), 500);
            if (GetExitCodeProcess(static_cast<HANDLE>(m_hProcess), &exitCode) && exitCode != STILL_ACTIVE)
                hasExitCode = true;
        }
    }

    const bool wasClosing = m_closing.load();
    const bool wasAuth = m_authenticated.load();
    const bool wasConnected = m_connected.exchange(false);
    if (wasConnected && !wasClosing) {
        QMetaObject::invokeMethod(this, [this, hasExitCode, exitCode, wasAuth]() {
            emit awaitingPasswordChanged(false);
            emit phaseChanged(QStringLiteral("Idle"));
            if (hasExitCode && exitCode != 0 && exitCode != 130) {
                emit errorOccurred(wasAuth
                    ? QStringLiteral("SSH session terminated (exit code %1)").arg(exitCode)
                    : QStringLiteral("SSH connection failed (exit code %1) — check host, port, network, or credentials").arg(exitCode));
            } else {
                emit infoMessage(QStringLiteral("SSH session closed by remote host"));
            }
            emit connectedChanged(false);
        }, Qt::QueuedConnection);
    }
#else
    Q_UNUSED(initialPassword)
#endif
}

bool SshPtyTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (data.isEmpty())
        return true;

#ifdef Q_OS_WIN
    QMutexLocker lock(&m_writeMutex);
    if (!m_hPipeInWrite || !m_connected.load()) {
        if (errorOut)
            *errorOut = QStringLiteral("SSH session is not connected");
        return false;
    }

    const char *ptr = data.constData();
    int remaining = data.size();
    while (remaining > 0) {
        DWORD written = 0;
        if (!WriteFile(static_cast<HANDLE>(m_hPipeInWrite), ptr, static_cast<DWORD>(remaining), &written, nullptr)) {
            if (errorOut)
                *errorOut = QStringLiteral("SSH write failed: %1").arg(winErrorText(GetLastError()));
            return false;
        }
        ptr += written;
        remaining -= static_cast<int>(written);
    }
    return true;
#else
    Q_UNUSED(data)
    if (errorOut)
        *errorOut = QStringLiteral("SSH ConPTY unsupported on this platform");
    return false;
#endif
}

void SshPtyTelemetrySource::resize(int cols, int rows)
{
#ifdef Q_OS_WIN
    QMutexLocker lock(&m_writeMutex);
    if (!m_hPC)
        return;
    const ConPtyApi conpty = resolveConPtyApi();
    if (conpty.resize) {
        const COORD sz{
            static_cast<SHORT>(qBound(80, cols, 512)),
            static_cast<SHORT>(qBound(12, rows, 120))
        };
        conpty.resize(m_hPC, sz);
    }
#else
    Q_UNUSED(cols)
    Q_UNUSED(rows)
#endif
}

void SshPtyTelemetrySource::processWatchLoop()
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
    const DWORD count = hStop ? 2u : 1u;
    const DWORD waitRes = WaitForMultipleObjects(count, handles, FALSE, INFINITE);
    if (waitRes == WAIT_OBJECT_0 && !m_closing.load()) {
        // Child ssh.exe exited naturally. Give conhost.exe a brief moment to push
        // any final output into hPipeOutRead, then close the PseudoConsole so
        // ReadFile(hPipeOutRead) cleanly receives EOF instead of blocking forever.
        Sleep(80);
        void *hPC = nullptr;
        {
            QMutexLocker lock(&m_writeMutex);
            hPC = m_hPC;
            m_hPC = nullptr;
        }
        if (hPC) {
            const ConPtyApi conpty = resolveConPtyApi();
            if (conpty.close)
                conpty.close(hPC);
        }
    }
#endif
}

void SshPtyTelemetrySource::cleanupHandles()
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
        const ConPtyApi conpty = resolveConPtyApi();
        if (conpty.close)
            conpty.close(hPC);
    }
    if (hIn)
        CloseHandle(static_cast<HANDLE>(hIn));
    if (hOut)
        CloseHandle(static_cast<HANDLE>(hOut));
    if (hProc)
        CloseHandle(static_cast<HANDLE>(hProc));
    if (hStop)
        CloseHandle(static_cast<HANDLE>(hStop));
#endif
}

void SshPtyTelemetrySource::close()
{
    m_closing.store(true);
    const bool wasConnected = m_connected.exchange(false);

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
        const ConPtyApi conpty = resolveConPtyApi();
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

    if (wasConnected) {
        emit awaitingPasswordChanged(false);
        emit phaseChanged(QStringLiteral("Idle"));
        emit connectedChanged(false);
    }
}
