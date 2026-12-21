#ifndef SFTPCLIENT_H
#define SFTPCLIENT_H

#include <QMutex>
#include <QObject>
#include <QQueue>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <thread>

// Persistent Windows ConPTY + OpenSSH (sftp.exe) file browser & transfer client.
// Authenticates once alongside the SSH session and executes cd/ls/put/get/mkdir/rm
// without external third-party DLLs.
class SftpClient : public QObject
{
    Q_OBJECT
public:
    explicit SftpClient(QObject *parent = nullptr);
    ~SftpClient() override;

    bool isConnected() const { return m_ready.load(); }
    bool isRunning() const { return m_running.load(); }
    QString currentPath() const { return m_currentPath; }

    bool connectToHost(const QVariantMap &params, QString *errorOut = nullptr);
    void disconnectFromHost();

    void listDirectory(const QString &remotePath = QString());
    void goUp();
    void makeDirectory(const QString &dirName);
    void renameEntry(const QString &oldName, const QString &newName);
    void removeEntry(const QString &name, bool isDir);
    void uploadLocalPaths(const QStringList &localPaths);
    void downloadRemoteEntry(const QString &name, bool isDir, const QString &localDestDir, const QString &overrideFileName = QString());
    bool downloadEntryBlocking(const QString &name, bool isDir, const QString &localFullPath, QString *errorOut = nullptr, int timeoutMs = 120000);

    static QString detectSftpExecutable();
    static QStringList buildSftpArguments(const QVariantMap &params);
    static QString quoteSftpPath(const QString &path, bool isLocalWindowsPath);
    static QVariantList parseLsOutput(const QString &output);
    static QString formatFileSize(qint64 bytes);

signals:
    void connectedChanged(bool ready);
    void currentPathChanged(const QString &path);
    void entriesChanged(const QVariantList &entries);
    void busyChanged(bool busy, const QString &statusText);
    void transferFinished(bool ok, const QString &message, const QString &localPath);
    void syncTransferDone(int token, bool ok, const QString &error);
    void errorOccurred(const QString &message);

private:
    enum class TaskKind {
        None,
        Pwd,
        List,
        Cd,
        Mkdir,
        Rename,
        Remove,
        Upload,
        Download
    };

    struct Task {
        TaskKind kind = TaskKind::None;
        QString command;
        QString statusText;
        QString targetName;
        QString localPath;
        bool refreshAfter = false;
        int syncToken = 0;
    };

    void enqueueTask(const Task &task);
    void dispatchNextTask();
    void handleTaskFinished(const Task &task, const QString &rawOutput);
    bool writeRaw(const QByteArray &data);
    void readerLoop(QString initialPassword);
    void processWatchLoop();
    void cleanupHandles();

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_ready{ false };
    std::atomic<bool> m_closing{ false };

    QString m_currentPath = QStringLiteral("/");
    QQueue<Task> m_taskQueue;
    Task m_activeTask;
    bool m_hasActiveTask = false;
    QString m_taskOutputAccum;
    int m_nextSyncToken = 1;

    mutable QMutex m_writeMutex;
    std::thread m_readerThread;
    std::thread m_waitThread;

#ifdef Q_OS_WIN
    void *m_hPC = nullptr;
    void *m_hPipeInWrite = nullptr;
    void *m_hPipeOutRead = nullptr;
    void *m_hProcess = nullptr;
    void *m_hStopEvent = nullptr;
#endif
};

#endif // SFTPCLIENT_H
