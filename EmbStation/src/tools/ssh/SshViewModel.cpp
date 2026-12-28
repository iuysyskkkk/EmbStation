#include "SshViewModel.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"
#include "core/ProtocolUtils.h"
#include "transport/NativeFileDrag.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

namespace {
QString sshNowTimestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

enum class SshLineKind {
    Normal,
    PureBlank,
    InvisibleControl
};

SshLineKind classifySshLine(const QByteArray &line)
{
    if (line.isEmpty())
        return SshLineKind::PureBlank;
    bool hasEsc = false;
    bool hasVisible = false;
    for (int i = 0; i < line.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(line.at(i));
        if (c == 0x1B) {
            hasEsc = true;
            break;
        }
        if (c > 0x20 && c != 0x7F)
            hasVisible = true;
    }
    if (!hasEsc)
        return hasVisible ? SshLineKind::Normal : SshLineKind::PureBlank;
    return ProtocolUtils::formatTerminalPlainText(line).trimmed().isEmpty()
        ? SshLineKind::InvisibleControl
        : SshLineKind::Normal;
}

bool isInvisibleSshControlLine(const QByteArray &line)
{
    return classifySshLine(line) == SshLineKind::InvisibleControl;
}
} // namespace

SshViewModel::SshViewModel(ExportService *exportService,
                           ClipboardHelper *clipboard,
                           QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
{
    m_logModel.setViewMode(QStringLiteral("ASCII"));
    m_logModel.setShowTimestamp(false);

    m_sshExecutablePath = SshPtyTelemetrySource::detectSshExecutable();
    connect(&m_sshSource, &ITelemetrySource::connectedChanged, this, &SshViewModel::onSshConnectedChanged);
    connect(&m_sshSource, &ITelemetrySource::bytesReceived, this, &SshViewModel::onSshBytesReceived);
    connect(&m_sshSource, &ITelemetrySource::errorOccurred, this, &SshViewModel::onSshError);
    connect(&m_sshSource, &SshPtyTelemetrySource::infoMessage, this, &SshViewModel::onSshInfo);
    connect(&m_sshSource, &SshPtyTelemetrySource::phaseChanged, this, &SshViewModel::onSshPhaseChanged);
    connect(&m_sshSource, &SshPtyTelemetrySource::awaitingPasswordChanged, this, &SshViewModel::onSshAwaitingPasswordChanged);

    connect(&m_sftpClient, &SftpClient::connectedChanged, this, [this](bool ready) {
        if (!ready) {
            m_sftpEntries.clear();
            m_sftpHomePath.clear();
            m_sftpHistory.clear();
            m_sftpHistoryIndex = -1;
            emit sftpEntriesChanged();
            emit sftpPathChanged();
        }
        emit sftpStateChanged();
    });
    connect(&m_sftpClient, &SftpClient::currentPathChanged, this, [this](const QString &p) {
        m_sftpCurrentPath = p;
        if (m_sftpHomePath.isEmpty())
            m_sftpHomePath = p;
        if (!m_sftpNavigatingHistory) {
            if (m_sftpHistoryIndex < m_sftpHistory.size() - 1)
                m_sftpHistory.resize(m_sftpHistoryIndex + 1);
            if (m_sftpHistory.isEmpty() || m_sftpHistory.last() != p) {
                m_sftpHistory.push_back(p);
                if (m_sftpHistory.size() > 64)
                    m_sftpHistory.removeFirst();
                m_sftpHistoryIndex = m_sftpHistory.size() - 1;
            }
        }
        m_sftpNavigatingHistory = false;
        emit sftpPathChanged();
    });
    connect(&m_sftpClient, &SftpClient::entriesChanged, this, [this](const QVariantList &entries) {
        m_sftpEntries = entries;
        emit sftpEntriesChanged();
    });
    connect(&m_sftpClient, &SftpClient::busyChanged, this, [this](bool busy, const QString &status) {
        m_sftpBusy = busy;
        m_sftpStatusText = status;
        emit sftpStateChanged();
    });
    connect(&m_sftpClient, &SftpClient::transferFinished, this, [this](bool ok, const QString &msg, const QString &localPath) {
        m_sftpStatusText = msg;
        emit sftpStateChanged();
        emit sftpNotice(ok, msg, localPath);
        recordLogEntry(SerialLogEntry{ sshNowTimestamp(), ok ? QStringLiteral("INFO") : QStringLiteral("ERR"),
                                       {}, QStringLiteral("[SFTP] ") + msg, false });
    });
    connect(&m_sftpClient, &SftpClient::errorOccurred, this, [this](const QString &msg) {
        m_sftpNavigatingHistory = false;
        m_sftpStatusText = msg;
        emit sftpStateChanged();
        emit sftpNotice(false, msg, QString());
    });

    m_sessionStore.load();
    loadSettings();

    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(25);
    connect(&m_flushTimer, &QTimer::timeout, this, &SshViewModel::onFlushTick);

    m_rateTimer.setInterval(1000);
    connect(&m_rateTimer, &QTimer::timeout, this, &SshViewModel::onRateTick);
}

SshViewModel::~SshViewModel()
{
    m_flushTimer.stop();
    m_rateTimer.stop();
    stopAutoSaveSession();
    if (m_captureFile.isOpen())
        m_captureFile.close();
    m_sftpClient.disconnectFromHost();
    m_sshSource.close();
    clearActiveSecrets();
    // Clean up any temporary folders staged during SFTP drag-out
    const QString dragRoot = QDir::temp().filePath(QStringLiteral("EmbStation_sftp_drag"));
    if (QDir(dragRoot).exists())
        QDir(dragRoot).removeRecursively();
}

QVariantList SshViewModel::savedSessions() const
{
    QVariantList out;
    for (const QVariant &v : m_sessionStore.sessions()) {
        if (v.toMap().value(QStringLiteral("type")).toString() == QStringLiteral("SSH"))
            out.push_back(v);
    }
    return out;
}

QString SshViewModel::pickSshKeyFile()
{
    if (!m_exportService)
        return QString();
    QString initDir = QDir::cleanPath(QDir::homePath() + QStringLiteral("/.ssh"));
    if (!QDir(initDir).exists())
        initDir.clear();
    return m_exportService->pickOpenFile(
        QStringLiteral("Select SSH Private Key"), QStringLiteral("SSHKEY"), initDir);
}

bool SshViewModel::openSsh(const QString &host,
                           int port,
                           const QString &username,
                           const QString &password,
                           const QString &keyPath,
                           bool rememberPassword,
                           const QString &alias,
                           const QString &extraArgs)
{
    const QString cleanHost = host.trimmed();
    if (cleanHost.isEmpty()) {
        setLastError(QStringLiteral("Please enter SSH Host / IP"));
        return false;
    }

    const int cleanPort = qBound(1, port > 0 ? port : 22, 65535);
    const QString cleanUser = username.trimmed();
    const QString cleanKey = keyPath.trimmed();
    const QString cleanExtra = extraArgs.trimmed();

    closeSsh();

    QVariantMap params;
    params.insert(QStringLiteral("host"), cleanHost);
    params.insert(QStringLiteral("port"), cleanPort);
    params.insert(QStringLiteral("username"), cleanUser);
    params.insert(QStringLiteral("password"), password);
    params.insert(QStringLiteral("keyPath"), cleanKey);
    params.insert(QStringLiteral("extraArgs"), cleanExtra);
    params.insert(QStringLiteral("sshPath"), m_sshExecutablePath);
    params.insert(QStringLiteral("cols"), m_termCols);
    params.insert(QStringLiteral("rows"), m_termRows);

    m_activeHostLabel = QStringLiteral("%1%2:%3")
                            .arg(cleanUser.isEmpty() ? QString() : (cleanUser + QLatin1Char('@')), cleanHost)
                            .arg(cleanPort);
    m_sessionTag = QStringLiteral("SSH_%1_%2")
                       .arg(cleanUser.isEmpty() ? QStringLiteral("host") : cleanUser, cleanHost);
    m_flushTimer.stop();
    m_currentLine.clear();
    m_lineOpen = false;
    m_currentLineDirty = false;
    m_consecutiveBlankLines = 0;
    m_hasPendingOpenLineFinal = false;
    m_pendingOpenLineFinal.clear();
    m_pendingEntries.clear();
    m_pendingAutoSaveBuf.clear();
    m_statsDirty = false;
    m_interactivePwdBuf.clear();
    m_activeSshParams = params;

    // Persist into Saved / Recent SSH hosts (DPAPI-protected password if requested)
    QVariantMap sessionProfile;
    sessionProfile.insert(QStringLiteral("type"), QStringLiteral("SSH"));
    if (!alias.trimmed().isEmpty())
        sessionProfile.insert(QStringLiteral("alias"), alias.trimmed());
    sessionProfile.insert(QStringLiteral("config"), QVariantMap{
        { QStringLiteral("host"), cleanHost },
        { QStringLiteral("port"), cleanPort },
        { QStringLiteral("username"), cleanUser },
        { QStringLiteral("keyPath"), cleanKey },
        { QStringLiteral("extraArgs"), cleanExtra },
        { QStringLiteral("rememberPassword"), rememberPassword }
    });
    const bool shouldUpdatePw = !rememberPassword || !password.isEmpty();
    m_sessionStore.load();
    m_sessionStore.upsertSession(sessionProfile, password, shouldUpdatePw);
    emit savedSessionsChanged();

    QString err;
    if (!m_sshSource.open(params, &err)) {
        clearActiveSecrets();
        setLastError(err.isEmpty() ? QStringLiteral("Failed to start SSH session") : err);
        recordLogEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("ERR"), {}, m_lastError, false });
        return false;
    }

    setLastError(QString());
    return true;
}

void SshViewModel::closeSsh()
{
    if (!m_connected && !m_sshSource.isConnected() && !m_sftpClient.isRunning())
        return;

    flushOpenLine();
    if (m_captureFile.isOpen()) {
        m_captureFile.close();
        m_capturing = false;
        m_capturePath.clear();
        emit captureChanged();
    }
    m_sftpClient.disconnectFromHost();
    m_sftpEntries.clear();
    emit sftpEntriesChanged();

    const bool wasConnected = m_connected || m_sshSource.isConnected();
    m_sshSource.close();
    clearActiveSecrets();
    onSshAwaitingPasswordChanged(false);
    setConnectionState(QStringLiteral("Idle"));

    if (m_connected) {
        m_connected = false;
        m_activeHostLabel.clear();
        emit connectedChanged();
        emit activeHostChanged();
    }
    if (wasConnected)
        recordLogEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("SSH disconnected"), false });
    stopAutoSaveSession();
}

bool SshViewModel::sendControlChar(int byteVal)
{
    if (!m_connected) {
        setLastError(QStringLiteral("SSH is not connected"));
        return false;
    }
    const QByteArray data(1, static_cast<char>(byteVal & 0xFF));
    if (m_sshAwaitingPassword && (byteVal == 8 || byteVal == 127)) {
        if (!m_interactivePwdBuf.isEmpty())
            m_interactivePwdBuf.chop(1);
    }
    setLastError(QString());
    QString err;
    if (!m_sshSource.sendBytes(data, &err)) {
        setLastError(err.isEmpty() ? QStringLiteral("SSH write failed") : err);
        return false;
    }
    m_txBytes += 1;
    m_txWindowBytes += 1;
    emit statsChanged();
    return true;
}

bool SshViewModel::sendRawTerminalInput(const QString &rawText)
{
    if (!m_connected || rawText.isEmpty())
        return false;

    if (m_sshAwaitingPassword) {
        for (const QChar ch : rawText) {
            if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n')) {
                if (!m_interactivePwdBuf.isEmpty())
                    m_activeSshParams.insert(QStringLiteral("password"), m_interactivePwdBuf);
                m_interactivePwdBuf.fill(QLatin1Char('\0'));
                m_interactivePwdBuf.clear();
                onSshAwaitingPasswordChanged(false);
            } else if (ch == QLatin1Char('\b') || ch.unicode() == 0x7F) {
                if (!m_interactivePwdBuf.isEmpty())
                    m_interactivePwdBuf.chop(1);
            } else if (ch.unicode() >= 32) {
                m_interactivePwdBuf.append(ch);
            }
        }
    }

    const QByteArray payload = rawText.toUtf8();
    setLastError(QString());
    QString err;
    if (!m_sshSource.sendBytes(payload, &err)) {
        setLastError(err.isEmpty() ? QStringLiteral("SSH write failed") : err);
        return false;
    }
    m_txBytes += payload.size();
    m_txWindowBytes += payload.size();
    emit statsChanged();
    return true;
}

void SshViewModel::resizeTerminal(int cols, int rows)
{
    const int clampedCols = qBound(80, cols, 512);
    const int clampedRows = qBound(12, rows, 120);
    if (clampedCols == m_termCols && clampedRows == m_termRows)
        return;
    // When already connected, avoid calling Windows ResizePseudoConsole for minor
    // layout jitter (e.g. SFTP drawer auto-open or scrollbar toggle), because ConPTY
    // repaints the entire screen buffer into our streaming log on every resize.
    if (m_connected
        && qAbs(clampedCols - m_termCols) < 8
        && qAbs(clampedRows - m_termRows) < 3) {
        return;
    }
    m_termCols = clampedCols;
    m_termRows = clampedRows;
    if (m_connected)
        m_sshSource.resize(clampedCols, clampedRows);
}

QString SshViewModel::readClipboardText() const
{
    return m_clipboard ? m_clipboard->pasteText() : QString();
}

void SshViewModel::copyToClipboard(const QString &text) const
{
    if (m_clipboard)
        m_clipboard->copyText(text);
}

void SshViewModel::saveSessionProfile(const QVariantMap &profile,
                                      const QString &plainPassword,
                                      bool updatePassword)
{
    m_sessionStore.load();
    QVariantMap p = profile;
    p.insert(QStringLiteral("type"), QStringLiteral("SSH"));
    if (!m_sessionStore.upsertSession(p, plainPassword, updatePassword).isEmpty())
        emit savedSessionsChanged();
}

void SshViewModel::togglePinSession(const QString &id)
{
    m_sessionStore.load();
    if (m_sessionStore.togglePin(id))
        emit savedSessionsChanged();
}

void SshViewModel::renameSession(const QString &id, const QString &newName)
{
    m_sessionStore.load();
    if (m_sessionStore.rename(id, newName))
        emit savedSessionsChanged();
}

void SshViewModel::updateSessionMeta(const QString &id, const QString &newName, const QString &newNote)
{
    m_sessionStore.load();
    if (m_sessionStore.updateMeta(id, newName, newNote))
        emit savedSessionsChanged();
}

void SshViewModel::deleteSession(const QString &id)
{
    m_sessionStore.load();
    if (m_sessionStore.remove(id))
        emit savedSessionsChanged();
}

QString SshViewModel::revealSessionPassword(const QString &id) const
{
    return m_sessionStore.revealPassword(id);
}

void SshViewModel::clearActiveSecrets()
{
    if (m_activeSshParams.contains(QStringLiteral("password"))) {
        QString pw = m_activeSshParams.value(QStringLiteral("password")).toString();
        pw.fill(QLatin1Char('\0'));
        m_activeSshParams.remove(QStringLiteral("password"));
    }
    m_activeSshParams.clear();
    if (!m_interactivePwdBuf.isEmpty()) {
        m_interactivePwdBuf.fill(QLatin1Char('\0'));
        m_interactivePwdBuf.clear();
    }
}

void SshViewModel::startSftpForActiveSession()
{
    if (!m_connected || m_activeSshParams.isEmpty())
        return;
    if (m_sftpClient.isConnected() || m_sftpClient.isRunning())
        return;
    QString err;
    if (!m_sftpClient.connectToHost(m_activeSshParams, &err) && !err.isEmpty()) {
        m_sftpStatusText = err;
        emit sftpStateChanged();
    }
}

void SshViewModel::sftpReconnect()
{
    if (!m_connected || m_activeSshParams.isEmpty())
        return;
    m_sftpClient.disconnectFromHost();
    startSftpForActiveSession();
}

void SshViewModel::sftpNavigate(const QString &remotePath) { m_sftpClient.listDirectory(remotePath); }
void SshViewModel::sftpRefresh() { m_sftpClient.listDirectory(QString()); }
void SshViewModel::sftpGoUp() { m_sftpClient.goUp(); }

void SshViewModel::sftpGoBack()
{
    if (!sftpCanGoBack())
        return;
    --m_sftpHistoryIndex;
    m_sftpNavigatingHistory = true;
    emit sftpPathChanged();
    m_sftpClient.listDirectory(m_sftpHistory.at(m_sftpHistoryIndex));
}

void SshViewModel::sftpGoForward()
{
    if (!sftpCanGoForward())
        return;
    ++m_sftpHistoryIndex;
    m_sftpNavigatingHistory = true;
    emit sftpPathChanged();
    m_sftpClient.listDirectory(m_sftpHistory.at(m_sftpHistoryIndex));
}

void SshViewModel::sftpGoHome()
{
    if (!m_sftpHomePath.isEmpty())
        m_sftpClient.listDirectory(m_sftpHomePath);
}

void SshViewModel::sftpMakeDir(const QString &dirName) { m_sftpClient.makeDirectory(dirName); }
void SshViewModel::sftpRename(const QString &oldName, const QString &newName) { m_sftpClient.renameEntry(oldName, newName); }
void SshViewModel::sftpDelete(const QString &name, bool isDir) { m_sftpClient.removeEntry(name, isDir); }

void SshViewModel::sftpCopyRemotePath(const QString &name) const
{
    if (!m_clipboard || name.trimmed().isEmpty())
        return;
    QString base = m_sftpCurrentPath;
    if (!base.endsWith(QLatin1Char('/')))
        base.append(QLatin1Char('/'));
    m_clipboard->copyText(base + name.trimmed());
}

void SshViewModel::sftpStartNativeDrag(const QString &name, qint64 sizeBytes, bool isDir)
{
    const QString clean = name.trimmed();
    if (!m_sftpClient.isConnected() || clean.isEmpty())
        return;

    QString dragErr;
    if (!isDir) {
        // Delayed virtual file drag: starts in 0ms; downloads ONLY when user drops onto Desktop/Explorer!
        const auto outcome = NativeFileDrag::startVirtualFileDrag(
            clean,
            sizeBytes,
            [this, clean](const QString &tempPath, QString *errOut) -> bool {
                return m_sftpClient.downloadEntryBlocking(clean, false, tempPath, errOut);
            },
            &dragErr);

        if (outcome == NativeFileDrag::DragOutcome::Dropped) {
            emit sftpNotice(true, QStringLiteral("Exported %1").arg(clean), QString());
            recordLogEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("INFO"), {},
                                           QStringLiteral("[SFTP] Dragged out %1").arg(clean), false });
        } else if (outcome == NativeFileDrag::DragOutcome::Failed && !dragErr.isEmpty()) {
            emit sftpNotice(false, QStringLiteral("Drag export failed: %1").arg(dragErr), QString());
        }
    } else {
        // Folder drag: stage directory recursively into temp dir, then drag via native CF_HDROP
        const QString stageRoot = QDir::cleanPath(
            QDir::tempPath() + QStringLiteral("/EmbStation_sftp_drag/")
            + QUuid::createUuid().toString(QUuid::Id128).left(10));
        const QString stagedDir = QDir::cleanPath(stageRoot + QLatin1Char('/') + clean);
        QString err;
        if (!m_sftpClient.downloadEntryBlocking(clean, true, stagedDir, &err)) {
            emit sftpNotice(false, QStringLiteral("Folder export failed: %1").arg(err), QString());
            return;
        }
        const auto outcome = NativeFileDrag::startLocalPathDrag(stagedDir, &dragErr);
        if (outcome == NativeFileDrag::DragOutcome::Dropped) {
            emit sftpNotice(true, QStringLiteral("Exported folder %1").arg(clean), QString());
        } else if (outcome == NativeFileDrag::DragOutcome::Failed && !dragErr.isEmpty()) {
            emit sftpNotice(false, dragErr, QString());
        }
    }
}

void SshViewModel::sftpUploadUrls(const QStringList &urlsOrPaths)
{
    if (!m_sftpClient.isConnected()) {
        emit sftpNotice(false, QStringLiteral("SFTP is not connected yet"), QString());
        return;
    }
    QStringList localPaths;
    for (const QString &raw : urlsOrPaths) {
        const QString p = m_clipboard ? m_clipboard->urlToLocalPath(raw) : raw.trimmed();
        if (!p.isEmpty() && QFileInfo::exists(p))
            localPaths << p;
    }
    if (!localPaths.isEmpty())
        m_sftpClient.uploadLocalPaths(localPaths);
}

void SshViewModel::sftpPickAndUpload()
{
    if (!m_exportService || !m_sftpClient.isConnected())
        return;
    const QString path = m_exportService->pickOpenFile(
        QStringLiteral("Select File to Upload via SFTP"), QStringLiteral("ALL"), m_sftpLocalDir);
    if (!path.isEmpty())
        m_sftpClient.uploadLocalPaths({ path });
}

void SshViewModel::sftpDownload(const QString &name, bool isDir)
{
    if (!m_sftpClient.isConnected() || name.trimmed().isEmpty())
        return;
    const QString destDir = m_sftpLocalDir.isEmpty() ? defaultSftpLocalDir() : m_sftpLocalDir;
    m_sftpClient.downloadRemoteEntry(name, isDir, destDir);
}

void SshViewModel::sftpDownloadAs(const QString &name, bool isDir)
{
    if (!m_exportService || !m_sftpClient.isConnected() || name.trimmed().isEmpty())
        return;
    if (isDir) {
        const QString chosenDir = m_exportService->pickDirectory(
            QStringLiteral("Select Folder to Download '%1' Into").arg(name), m_sftpLocalDir);
        if (!chosenDir.isEmpty()) {
            setSftpLocalDir(chosenDir);
            m_sftpClient.downloadRemoteEntry(name, true, chosenDir);
        }
        return;
    }
    const QString savePath = m_exportService->pickSaveFile(
        QStringLiteral("Save Remote File"), name, QStringLiteral("ALL"), m_sftpLocalDir);
    if (!savePath.isEmpty()) {
        const QFileInfo fi(savePath);
        setSftpLocalDir(fi.absolutePath());
        m_sftpClient.downloadRemoteEntry(name, false, fi.absolutePath(), fi.fileName());
    }
}

QString SshViewModel::defaultSftpLocalDir() const
{
    const QString dl = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return QDir::toNativeSeparators(dl.isEmpty() ? QDir::homePath() : dl);
}

void SshViewModel::setSftpLocalDir(const QString &dir)
{
    const QString cleaned = QDir::toNativeSeparators(QDir::cleanPath(dir.trimmed()));
    if (cleaned.isEmpty() || cleaned == m_sftpLocalDir)
        return;
    m_sftpLocalDir = cleaned;
    saveSettings();
    emit sftpLocalDirChanged();
}

void SshViewModel::sftpPickLocalDir()
{
    if (!m_exportService)
        return;
    const QString chosen = m_exportService->pickDirectory(
        QStringLiteral("Select Local Download Folder"), m_sftpLocalDir);
    if (!chosen.isEmpty())
        setSftpLocalDir(chosen);
}

void SshViewModel::sftpOpenLocalDir() const
{
    const QString dirPath = m_sftpLocalDir.isEmpty() ? defaultSftpLocalDir() : m_sftpLocalDir;
    QDir dir(dirPath);
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
}

void SshViewModel::startCapture(const QString &filePath)
{
    if (m_captureFile.isOpen())
        m_captureFile.close();
    m_captureFile.setFileName(filePath);
    if (!m_captureFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
        setLastError(QStringLiteral("Failed to open capture file: %1").arg(m_captureFile.errorString()));
        return;
    }
    m_capturing = true;
    m_capturePath = filePath;
    emit captureChanged();
}

void SshViewModel::stopCapture()
{
    if (m_captureFile.isOpen())
        m_captureFile.close();
    if (m_capturing || !m_capturePath.isEmpty()) {
        m_capturing = false;
        m_capturePath.clear();
        emit captureChanged();
    }
}

QString SshViewModel::defaultAutoSaveDir() const
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString base = docs.isEmpty() ? QDir::homePath() : docs;
    return QDir::cleanPath(base + QStringLiteral("/EmbStation/logs"));
}

void SshViewModel::loadSettings()
{
    QSettings s;
    s.beginGroup(QStringLiteral("SshTools"));
    m_autoSaveEnabled = s.value(QStringLiteral("autoSaveEnabled"), true).toBool();
    m_autoSaveDir = s.value(QStringLiteral("autoSaveDir"), defaultAutoSaveDir()).toString().trimmed();
    if (m_autoSaveDir.isEmpty())
        m_autoSaveDir = defaultAutoSaveDir();
    m_sftpLocalDir = s.value(QStringLiteral("sftpLocalDir"), defaultSftpLocalDir()).toString().trimmed();
    if (m_sftpLocalDir.isEmpty())
        m_sftpLocalDir = defaultSftpLocalDir();
    s.endGroup();
}

void SshViewModel::saveSettings() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("SshTools"));
    s.setValue(QStringLiteral("autoSaveEnabled"), m_autoSaveEnabled);
    s.setValue(QStringLiteral("autoSaveDir"), m_autoSaveDir);
    s.setValue(QStringLiteral("sftpLocalDir"), m_sftpLocalDir);
    s.endGroup();
}

void SshViewModel::setAutoSaveEnabled(bool enabled)
{
    if (m_autoSaveEnabled == enabled)
        return;
    m_autoSaveEnabled = enabled;
    saveSettings();
    if (m_autoSaveEnabled) {
        if (m_connected && !m_autoSaveWriter.isOpen())
            startAutoSaveSession(m_sessionTag.isEmpty() ? QStringLiteral("SSH") : m_sessionTag);
    } else {
        stopAutoSaveSession();
    }
    emit autoSaveChanged();
}

void SshViewModel::setAutoSaveDir(const QString &dir)
{
    const QString cleaned = QDir::cleanPath(dir.trimmed());
    if (cleaned.isEmpty() || cleaned == m_autoSaveDir)
        return;
    m_autoSaveDir = cleaned;
    saveSettings();
    emit autoSaveChanged();
}

void SshViewModel::pickAutoSaveDir()
{
    if (!m_exportService)
        return;
    const QString chosen = m_exportService->pickDirectory(
        QStringLiteral("Select SSH Auto-Save Log Folder"), m_autoSaveDir);
    if (!chosen.isEmpty()) {
        setAutoSaveDir(chosen);
        if (m_autoSaveEnabled && m_connected) {
            stopAutoSaveSession();
            startAutoSaveSession(m_sessionTag.isEmpty() ? QStringLiteral("SSH") : m_sessionTag);
        }
    }
}

void SshViewModel::openAutoSaveFolder() const
{
    const QString dirPath = m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir;
    QDir dir(dirPath);
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
}

void SshViewModel::startAutoSaveSession(const QString &sessionTag)
{
    stopAutoSaveSession();
    if (!m_autoSaveEnabled)
        return;

    const QString dirPath = m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir;
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        setLastError(QStringLiteral("Failed to create SSH auto-save folder: %1").arg(dirPath));
        return;
    }

    QString safeTag = sessionTag.trimmed();
    safeTag.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("_"));
    safeTag.remove(QRegularExpression(QStringLiteral("^_+|_+$")));
    if (safeTag.isEmpty())
        safeTag = QStringLiteral("SSH");

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString fullPath = dir.filePath(QStringLiteral("%1_%2.log").arg(safeTag, stamp));

    const QString header = QStringLiteral("# EmbStation SSH Log — %1 (%2)\n")
                               .arg(m_activeHostLabel, QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!m_autoSaveWriter.open(fullPath, header.toUtf8(), true)) {
        setLastError(QStringLiteral("Failed to open SSH auto-save file: %1").arg(fullPath));
        return;
    }

    m_autoSaveFilePath = QDir::toNativeSeparators(fullPath);
    emit autoSaveChanged();
}

void SshViewModel::stopAutoSaveSession()
{
    const bool hadPath = !m_autoSaveFilePath.isEmpty();
    if (!m_pendingAutoSaveBuf.isEmpty()) {
        if (m_autoSaveWriter.isOpen())
            m_autoSaveWriter.write(m_pendingAutoSaveBuf);
        m_pendingAutoSaveBuf.clear();
    }
    m_autoSaveWriter.close();
    m_autoSaveFilePath.clear();
    if (hadPath)
        emit autoSaveChanged();
}

void SshViewModel::writeAutoSaveEntry(const SerialLogEntry &entry)
{
    if (!m_autoSaveWriter.isOpen())
        return;
    const QString line = SerialLogModel::formatFullLine(entry, QStringLiteral("ASCII"), true) + QLatin1Char('\n');
    m_pendingAutoSaveBuf.append(line.toUtf8());
    if (m_pendingAutoSaveBuf.size() >= 65536) {
        m_autoSaveWriter.write(m_pendingAutoSaveBuf);
        m_pendingAutoSaveBuf.clear();
    }
}

void SshViewModel::recordLogEntry(const SerialLogEntry &entry)
{
    flushPendingBatch();
    m_consecutiveBlankLines = 0;
    m_logModel.appendEntry(entry);
    if (m_autoSaveWriter.isOpen()) {
        const QString line = SerialLogModel::formatFullLine(entry, QStringLiteral("ASCII"), true) + QLatin1Char('\n');
        m_autoSaveWriter.write(line.toUtf8());
    }
}

void SshViewModel::clearLog()
{
    m_flushTimer.stop();
    m_lineOpen = false;
    m_currentLineDirty = false;
    m_consecutiveBlankLines = 0;
    m_currentLine.clear();
    m_hasPendingOpenLineFinal = false;
    m_pendingOpenLineFinal.clear();
    m_pendingEntries.clear();
    m_logModel.clear();
}

void SshViewModel::resetStats()
{
    m_rxBytes = 0;
    m_txBytes = 0;
    m_rxWindowBytes = 0;
    m_txWindowBytes = 0;
    m_rxRateText = QStringLiteral("0 B/s");
    m_txRateText = QStringLiteral("0 B/s");
    emit statsChanged();
    emit rateChanged();
}

void SshViewModel::exportLogAsync(const QString &format, const QString &targetPath)
{
    if (!m_exportService)
        return;
    if (m_exporting) {
        emit exportFinished(false, QString(), QStringLiteral("Export already in progress"));
        return;
    }

    const QString fmt = format.trimmed().toUpper();
    const QString suffix = (fmt == QStringLiteral("CSV")) ? QStringLiteral("csv")
                         : ((fmt == QStringLiteral("JSON")) ? QStringLiteral("json") : QStringLiteral("txt"));
    const QString filePath = ExportService::resolveFilePath(targetPath, QStringLiteral("ssh-log"), suffix);
    const QVector<SerialLogEntry> entries = m_logModel.snapshotEntries();
    const bool showTs = m_logModel.showTimestamp();

    m_exporting = true;
    emit exportingChanged();

    m_exportService->writeAsync(filePath, [entries, fmt, showTs]() -> QByteArray {
        if (fmt == QStringLiteral("JSON")) {
            QJsonArray arr;
            for (const auto &e : entries) {
                QJsonObject obj;
                obj.insert(QStringLiteral("timestamp"), e.timestamp);
                obj.insert(QStringLiteral("tag"), e.tag);
                obj.insert(QStringLiteral("text"),
                           e.hasRawBytes ? ProtocolUtils::formatTerminalPlainText(e.rawBytes) : e.message);
                arr.push_back(obj);
            }
            return QJsonDocument(arr).toJson(QJsonDocument::Indented);
        }
        if (fmt == QStringLiteral("CSV")) {
            auto csvEscape = [](QString s) {
                s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
                return QStringLiteral("\"") + s + QStringLiteral("\"");
            };
            QByteArray out = "Timestamp,Tag,Message\n";
            for (const auto &e : entries) {
                const QString text = e.hasRawBytes ? ProtocolUtils::formatTerminalPlainText(e.rawBytes) : e.message;
                out.append(csvEscape(e.timestamp).toUtf8());
                out.append(',');
                out.append(csvEscape(e.tag).toUtf8());
                out.append(',');
                out.append(csvEscape(text).toUtf8());
                out.append('\n');
            }
            return out;
        }
        QByteArray out;
        for (const auto &e : entries) {
            out.append(SerialLogModel::formatFullLine(e, QStringLiteral("ASCII"), showTs).toUtf8());
            out.append('\n');
        }
        return out;
    }, [this](bool ok, const QString &path, const QString &err) {
        m_exporting = false;
        emit exportingChanged();
        if (ok)
            setLastError(QString());
        else
            setLastError(err);
        emit exportFinished(ok, path, err);
    });
}

void SshViewModel::onSshConnectedChanged(bool isConn)
{
    m_connected = isConn;
    if (isConn) {
        if (!m_rateTimer.isActive())
            m_rateTimer.start();
        if (m_connectionState == QStringLiteral("Idle"))
            setConnectionState(QStringLiteral("Connecting"));
        setLastError(QString());
        startAutoSaveSession(m_sessionTag.isEmpty() ? QStringLiteral("SSH") : m_sessionTag);
        recordLogEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("INFO"), {},
                                       QStringLiteral("Connecting %1...").arg(m_sshSource.endpointSummary()), false });
    } else {
        m_rateTimer.stop();
        flushOpenLine();
        onRateTick();
        if (m_captureFile.isOpen()) {
            m_captureFile.close();
            m_capturing = false;
            m_capturePath.clear();
            emit captureChanged();
        }
        stopAutoSaveSession();
        m_sftpClient.disconnectFromHost();
        m_sftpEntries.clear();
        emit sftpEntriesChanged();
        clearActiveSecrets();
        m_activeHostLabel.clear();
        onSshAwaitingPasswordChanged(false);
        setConnectionState(QStringLiteral("Idle"));
    }
    emit connectedChanged();
    emit activeHostChanged();
}

void SshViewModel::onSshBytesReceived(const QByteArray &chunk)
{
    if (chunk.isEmpty())
        return;

    m_rxBytes += chunk.size();
    m_rxWindowBytes += chunk.size();
    m_statsDirty = true;

    if (m_captureFile.isOpen())
        m_captureFile.write(chunk);

    const QString ts = sshNowTimestamp();
    const int maxKeep = qMax(500, m_logModel.maxEntries());
    bool hadNewline = false;

    int start = 0;
    while (start < chunk.size()) {
        const int nl = chunk.indexOf('\n', start);
        if (nl < 0) {
            m_currentLine.append(chunk.constData() + start, chunk.size() - start);
            m_currentLineDirty = true;
            if (m_currentLine.size() > 8192) {
                if (!isInvisibleSshControlLine(m_currentLine)) {
                    const SerialLogEntry e{ ts, QStringLiteral("RX"), m_currentLine, QString(), true };
                    writeAutoSaveEntry(e);
                    if (m_lineOpen && !m_hasPendingOpenLineFinal && m_pendingEntries.isEmpty()) {
                        m_pendingOpenLineFinal = m_currentLine;
                        m_pendingOpenLineTs = ts;
                        m_hasPendingOpenLineFinal = true;
                    } else {
                        m_pendingEntries.push_back(e);
                    }
                    m_lineOpen = false;
                }
                m_currentLine.clear();
                m_currentLineDirty = false;
            }
            break;
        }

        hadNewline = true;
        if (nl > start)
            m_currentLine.append(chunk.constData() + start, nl - start);
        start = nl + 1;
        while (m_currentLine.endsWith('\r'))
            m_currentLine.chop(1);

        const SshLineKind kind = classifySshLine(m_currentLine);
        if (kind != SshLineKind::InvisibleControl) {
            const bool blankLine = (kind == SshLineKind::PureBlank);
            if (!blankLine)
                m_consecutiveBlankLines = 0;
            else
                ++m_consecutiveBlankLines;
            if (!blankLine || m_consecutiveBlankLines <= 1) {
                const SerialLogEntry finalEntry{ ts, QStringLiteral("RX"), m_currentLine, QString(), true };
                writeAutoSaveEntry(finalEntry);
                if (m_lineOpen && !m_hasPendingOpenLineFinal && m_pendingEntries.isEmpty()) {
                    m_pendingOpenLineFinal = m_currentLine;
                    m_pendingOpenLineTs = ts;
                    m_hasPendingOpenLineFinal = true;
                } else {
                    m_pendingEntries.push_back(finalEntry);
                }
            }
        }
        m_currentLine.clear();
        m_currentLineDirty = false;
        m_lineOpen = false;
    }

    // During extreme floods within a single 25 ms frame, keep only the newest maxEntries
    // for the UI ring buffer (full log is already written to autoSave/capture files).
    if (m_pendingEntries.size() > maxKeep) {
        m_pendingEntries.erase(m_pendingEntries.begin(),
                               m_pendingEntries.begin() + (m_pendingEntries.size() - maxKeep));
    }

    // Zero-latency fast path for interactive single-line typing/echo (no newline, small chunk, no backlog)
    if (!hadNewline && chunk.size() <= 256 && m_pendingEntries.isEmpty() && !m_hasPendingOpenLineFinal) {
        if (!m_currentLine.isEmpty() && !isInvisibleSshControlLine(m_currentLine)) {
            if (m_lineOpen && m_logModel.updateLastRawEntry(QStringLiteral("RX"), m_currentLine)) {
                // Live in-place terminal line update
            } else {
                m_logModel.appendEntry(SerialLogEntry{ ts, QStringLiteral("RX"), m_currentLine, QString(), true });
                m_lineOpen = true;
            }
            m_currentLineDirty = false;
        }
        if (!m_flushTimer.isActive())
            m_flushTimer.start();
        return;
    }

    if (!m_flushTimer.isActive())
        m_flushTimer.start();
}

void SshViewModel::flushPendingBatch()
{
    m_flushTimer.stop();

    if (m_hasPendingOpenLineFinal) {
        if (!m_logModel.updateLastRawEntry(QStringLiteral("RX"), m_pendingOpenLineFinal)) {
            m_logModel.appendEntry(SerialLogEntry{ m_pendingOpenLineTs, QStringLiteral("RX"),
                                                   m_pendingOpenLineFinal, QString(), true });
        }
        m_pendingOpenLineFinal.clear();
        m_pendingOpenLineTs.clear();
        m_hasPendingOpenLineFinal = false;
    }

    if (!m_pendingEntries.isEmpty()) {
        QVector<SerialLogEntry> batch;
        batch.swap(m_pendingEntries);
        m_logModel.appendEntries(batch);
    }

    if (m_currentLineDirty && !m_currentLine.isEmpty() && !isInvisibleSshControlLine(m_currentLine)) {
        if (m_lineOpen && m_logModel.updateLastRawEntry(QStringLiteral("RX"), m_currentLine)) {
            // Updated in place
        } else {
            m_logModel.appendEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("RX"),
                                                   m_currentLine, QString(), true });
            m_lineOpen = true;
        }
        m_currentLineDirty = false;
    }

    if (!m_pendingAutoSaveBuf.isEmpty() && m_autoSaveWriter.isOpen()) {
        m_autoSaveWriter.write(m_pendingAutoSaveBuf);
        m_pendingAutoSaveBuf.clear();
    }

    if (m_statsDirty) {
        m_statsDirty = false;
        emit statsChanged();
    }
}

void SshViewModel::onFlushTick()
{
    flushPendingBatch();
}

void SshViewModel::onSshError(const QString &message)
{
    setLastError(message);
    recordLogEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("ERR"), {}, message, false });
}

void SshViewModel::onSshInfo(const QString &message)
{
    if (!message.isEmpty())
        recordLogEntry(SerialLogEntry{ sshNowTimestamp(), QStringLiteral("INFO"), {}, message, false });
}

void SshViewModel::onSshPhaseChanged(const QString &phase)
{
    setConnectionState(phase);
    if (phase == QStringLiteral("Connected"))
        startSftpForActiveSession();
}

void SshViewModel::onSshAwaitingPasswordChanged(bool awaiting)
{
    if (m_sshAwaitingPassword == awaiting)
        return;
    m_sshAwaitingPassword = awaiting;
    emit sshPromptChanged();
}

void SshViewModel::flushOpenLine()
{
    flushPendingBatch();
    if (!m_currentLine.isEmpty()) {
        QByteArray rem = m_currentLine;
        while (rem.endsWith('\n') || rem.endsWith('\r'))
            rem.chop(1);
        if (!isInvisibleSshControlLine(rem)) {
            const SerialLogEntry e{ sshNowTimestamp(), QStringLiteral("RX"), rem, QString(), true };
            if (m_lineOpen)
                writeAutoSaveEntry(e);
            else
                recordLogEntry(e);
        }
        m_currentLine.clear();
        m_lineOpen = false;
    }
    if (!m_pendingAutoSaveBuf.isEmpty() && m_autoSaveWriter.isOpen()) {
        m_autoSaveWriter.write(m_pendingAutoSaveBuf);
        m_pendingAutoSaveBuf.clear();
    }
}

void SshViewModel::onRateTick()
{
    if (!m_pendingAutoSaveBuf.isEmpty() && m_autoSaveWriter.isOpen()) {
        m_autoSaveWriter.write(m_pendingAutoSaveBuf);
        m_pendingAutoSaveBuf.clear();
    }
    const QString nextRx = ProtocolUtils::formatByteRate(static_cast<double>(m_rxWindowBytes));
    const QString nextTx = ProtocolUtils::formatByteRate(static_cast<double>(m_txWindowBytes));
    m_rxWindowBytes = 0;
    m_txWindowBytes = 0;
    if (nextRx != m_rxRateText || nextTx != m_txRateText) {
        m_rxRateText = nextRx;
        m_txRateText = nextTx;
        emit rateChanged();
    }
}

void SshViewModel::setLastError(const QString &error)
{
    if (m_lastError == error)
        return;
    m_lastError = error;
    emit lastErrorChanged();
}

void SshViewModel::setConnectionState(const QString &state)
{
    if (m_connectionState == state)
        return;
    m_connectionState = state;
    emit connectionStateChanged();
}
