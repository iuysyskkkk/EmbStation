#ifndef SSHVIEWMODEL_H
#define SSHVIEWMODEL_H

#include <QFile>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "core/AsyncFileWriter.h"
#include "tools/serial/SerialLogModel.h"
#include "transport/SftpClient.h"
#include "transport/SshTransport.h"
#include "transport/TerminalSessionStore.h"

class ClipboardHelper;
class ExportService;

// Dedicated ViewModel for the standalone SSH Terminal + SFTP File Browser tool.
// Operates completely independently from Serial / J-Link RTT so both can run simultaneously
// (including side-by-side in Split View).
class SshViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString connectionState READ connectionState NOTIFY connectionStateChanged)
    Q_PROPERTY(QString activeHostLabel READ activeHostLabel NOTIFY activeHostChanged)
    Q_PROPERTY(bool sshAvailable READ sshAvailable CONSTANT)
    Q_PROPERTY(QString sshExecutablePath READ sshExecutablePath CONSTANT)
    Q_PROPERTY(bool sshAwaitingPassword READ sshAwaitingPassword NOTIFY sshPromptChanged)
    Q_PROPERTY(qint64 rxBytes READ rxBytes NOTIFY statsChanged)
    Q_PROPERTY(qint64 txBytes READ txBytes NOTIFY statsChanged)
    Q_PROPERTY(QString rxRateText READ rxRateText NOTIFY rateChanged)
    Q_PROPERTY(QString txRateText READ txRateText NOTIFY rateChanged)
    Q_PROPERTY(bool capturing READ capturing NOTIFY captureChanged)
    Q_PROPERTY(QString capturePath READ capturePath NOTIFY captureChanged)
    Q_PROPERTY(bool autoSaveEnabled READ autoSaveEnabled WRITE setAutoSaveEnabled NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveDir READ autoSaveDir WRITE setAutoSaveDir NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveFilePath READ autoSaveFilePath NOTIFY autoSaveChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(SerialLogModel* logModel READ logModel CONSTANT)
    Q_PROPERTY(QVariantList savedSessions READ savedSessions NOTIFY savedSessionsChanged)

    // SFTP file browser state (bound to SftpBrowserPane)
    Q_PROPERTY(bool sftpConnected READ sftpConnected NOTIFY sftpStateChanged)
    Q_PROPERTY(bool sftpBusy READ sftpBusy NOTIFY sftpStateChanged)
    Q_PROPERTY(QString sftpStatusText READ sftpStatusText NOTIFY sftpStateChanged)
    Q_PROPERTY(QString sftpCurrentPath READ sftpCurrentPath NOTIFY sftpPathChanged)
    Q_PROPERTY(QString sftpHomePath READ sftpHomePath NOTIFY sftpPathChanged)
    Q_PROPERTY(bool sftpCanGoBack READ sftpCanGoBack NOTIFY sftpPathChanged)
    Q_PROPERTY(bool sftpCanGoForward READ sftpCanGoForward NOTIFY sftpPathChanged)
    Q_PROPERTY(QVariantList sftpEntries READ sftpEntries NOTIFY sftpEntriesChanged)
    Q_PROPERTY(QString sftpLocalDir READ sftpLocalDir WRITE setSftpLocalDir NOTIFY sftpLocalDirChanged)

public:
    explicit SshViewModel(ExportService *exportService,
                          ClipboardHelper *clipboard,
                          QObject *parent = nullptr);
    ~SshViewModel() override;

    bool connected() const { return m_connected; }
    QString connectionState() const { return m_connectionState; }
    QString activeHostLabel() const { return m_activeHostLabel; }
    bool sshAvailable() const { return !m_sshExecutablePath.isEmpty(); }
    QString sshExecutablePath() const { return m_sshExecutablePath; }
    bool sshAwaitingPassword() const { return m_sshAwaitingPassword; }

    qint64 rxBytes() const { return m_rxBytes; }
    qint64 txBytes() const { return m_txBytes; }
    QString rxRateText() const { return m_rxRateText; }
    QString txRateText() const { return m_txRateText; }
    bool capturing() const { return m_capturing; }
    QString capturePath() const { return m_capturePath; }
    bool autoSaveEnabled() const { return m_autoSaveEnabled; }
    void setAutoSaveEnabled(bool enabled);
    QString autoSaveDir() const { return m_autoSaveDir; }
    void setAutoSaveDir(const QString &dir);
    QString autoSaveFilePath() const { return m_autoSaveFilePath; }
    bool exporting() const { return m_exporting; }
    QString lastError() const { return m_lastError; }
    SerialLogModel *logModel() { return &m_logModel; }
    QVariantList savedSessions() const;

    bool sftpConnected() const { return m_sftpClient.isConnected(); }
    bool sftpBusy() const { return m_sftpBusy; }
    QString sftpStatusText() const { return m_sftpStatusText; }
    QString sftpCurrentPath() const { return m_sftpCurrentPath; }
    QString sftpHomePath() const { return m_sftpHomePath; }
    bool sftpCanGoBack() const { return m_sftpHistoryIndex > 0; }
    bool sftpCanGoForward() const { return m_sftpHistoryIndex >= 0 && m_sftpHistoryIndex < m_sftpHistory.size() - 1; }
    QVariantList sftpEntries() const { return m_sftpEntries; }
    QString sftpLocalDir() const { return m_sftpLocalDir; }
    void setSftpLocalDir(const QString &dir);

    Q_INVOKABLE bool openSsh(const QString &host,
                             int port,
                             const QString &username,
                             const QString &password,
                             const QString &keyPath,
                             bool rememberPassword = false,
                             const QString &alias = QString(),
                             const QString &extraArgs = QString());
    Q_INVOKABLE void closeSsh();
    Q_INVOKABLE QString pickSshKeyFile();
    Q_INVOKABLE bool sendControlChar(int byteVal);
    Q_INVOKABLE bool sendRawTerminalInput(const QString &rawText);
    Q_INVOKABLE void resizeTerminal(int cols, int rows);
    Q_INVOKABLE QString readClipboardText() const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

    Q_INVOKABLE void saveSessionProfile(const QVariantMap &profile,
                                        const QString &plainPassword = QString(),
                                        bool updatePassword = false);
    Q_INVOKABLE void togglePinSession(const QString &id);
    Q_INVOKABLE void renameSession(const QString &id, const QString &newName);
    Q_INVOKABLE void updateSessionMeta(const QString &id, const QString &newName, const QString &newNote);
    Q_INVOKABLE void deleteSession(const QString &id);
    Q_INVOKABLE QString revealSessionPassword(const QString &id) const;

    // SFTP file browser operations
    Q_INVOKABLE void sftpReconnect();
    Q_INVOKABLE void sftpNavigate(const QString &remotePath);
    Q_INVOKABLE void sftpRefresh();
    Q_INVOKABLE void sftpGoUp();
    Q_INVOKABLE void sftpGoBack();
    Q_INVOKABLE void sftpGoForward();
    Q_INVOKABLE void sftpGoHome();
    Q_INVOKABLE void sftpMakeDir(const QString &dirName);
    Q_INVOKABLE void sftpRename(const QString &oldName, const QString &newName);
    Q_INVOKABLE void sftpDelete(const QString &name, bool isDir);
    Q_INVOKABLE void sftpCopyRemotePath(const QString &name) const;
    Q_INVOKABLE void sftpStartNativeDrag(const QString &name, qint64 sizeBytes, bool isDir);
    Q_INVOKABLE void sftpUploadUrls(const QStringList &urlsOrPaths);
    Q_INVOKABLE void sftpPickAndUpload();
    Q_INVOKABLE void sftpDownload(const QString &name, bool isDir);
    Q_INVOKABLE void sftpDownloadAs(const QString &name, bool isDir);
    Q_INVOKABLE void sftpPickLocalDir();
    Q_INVOKABLE void sftpOpenLocalDir() const;

    // Logging / capture / export
    Q_INVOKABLE void startCapture(const QString &filePath);
    Q_INVOKABLE void stopCapture();
    Q_INVOKABLE void pickAutoSaveDir();
    Q_INVOKABLE void openAutoSaveFolder() const;
    Q_INVOKABLE void clearLog();
    Q_INVOKABLE void clearLastError() { setLastError(QString()); }
    Q_INVOKABLE void resetStats();
    Q_INVOKABLE void exportLogAsync(const QString &format, const QString &targetPath = QString());

signals:
    void connectedChanged();
    void connectionStateChanged();
    void activeHostChanged();
    void sshPromptChanged();
    void statsChanged();
    void rateChanged();
    void captureChanged();
    void autoSaveChanged();
    void exportingChanged();
    void lastErrorChanged();
    void savedSessionsChanged();
    void sftpStateChanged();
    void sftpPathChanged();
    void sftpEntriesChanged();
    void sftpLocalDirChanged();
    void sftpNotice(bool ok, const QString &message, const QString &localPath);
    void exportFinished(bool ok, const QString &path, const QString &error);

private slots:
    void onSshConnectedChanged(bool isConn);
    void onSshBytesReceived(const QByteArray &chunk);
    void onSshError(const QString &message);
    void onSshInfo(const QString &message);
    void onSshPhaseChanged(const QString &phase);
    void onSshAwaitingPasswordChanged(bool awaiting);
    void onFlushTick();
    void onRateTick();

private:
    void setLastError(const QString &error);
    void setConnectionState(const QString &state);
    void flushPendingBatch();
    void flushOpenLine();
    void clearActiveSecrets();
    void startSftpForActiveSession();
    void loadSettings();
    void saveSettings() const;
    QString defaultAutoSaveDir() const;
    QString defaultSftpLocalDir() const;
    void startAutoSaveSession(const QString &sessionTag);
    void stopAutoSaveSession();
    void writeAutoSaveEntry(const SerialLogEntry &entry);
    void recordLogEntry(const SerialLogEntry &entry);

    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
    SerialLogModel m_logModel;

    SshPtyTelemetrySource m_sshSource;
    SftpClient m_sftpClient;
    TerminalSessionStore m_sessionStore;

    QString m_sshExecutablePath;
    bool m_connected = false;
    QString m_connectionState = QStringLiteral("Idle");
    QString m_activeHostLabel;
    QString m_sessionTag;
    bool m_sshAwaitingPassword = false;

    bool m_lineOpen = false;
    bool m_currentLineDirty = false;
    int m_consecutiveBlankLines = 0;
    QByteArray m_currentLine;
    bool m_hasPendingOpenLineFinal = false;
    QByteArray m_pendingOpenLineFinal;
    QString m_pendingOpenLineTs;
    QVector<SerialLogEntry> m_pendingEntries;
    QByteArray m_pendingAutoSaveBuf;
    bool m_statsDirty = false;
    int m_termCols = 240;
    int m_termRows = 40;
    QVariantMap m_activeSshParams;
    QString m_interactivePwdBuf;

    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;
    qint64 m_rxWindowBytes = 0;
    qint64 m_txWindowBytes = 0;
    QString m_rxRateText = QStringLiteral("0 B/s");
    QString m_txRateText = QStringLiteral("0 B/s");

    bool m_capturing = false;
    QString m_capturePath;
    QFile m_captureFile;

    bool m_autoSaveEnabled = true;
    QString m_autoSaveDir;
    QString m_autoSaveFilePath;
    AsyncFileWriter m_autoSaveWriter;
    bool m_exporting = false;
    QString m_lastError;

    bool m_sftpBusy = false;
    QString m_sftpStatusText;
    QString m_sftpCurrentPath = QStringLiteral("/");
    QString m_sftpHomePath;
    QStringList m_sftpHistory;
    int m_sftpHistoryIndex = -1;
    bool m_sftpNavigatingHistory = false;
    QVariantList m_sftpEntries;
    QString m_sftpLocalDir;

    QTimer m_flushTimer;
    QTimer m_rateTimer;
};

#endif // SSHVIEWMODEL_H
