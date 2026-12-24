#ifndef SSHTRANSPORT_H
#define SSHTRANSPORT_H

#include "ITransportSource.h"

#include <QMutex>
#include <QStringList>
#include <atomic>
#include <thread>

// Native Windows ConPTY + OpenSSH (ssh.exe) interactive terminal transport.
// Zero extra third-party DLL dependencies — keeps EmbStation.exe 100% standalone.
class SshPtyTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit SshPtyTelemetrySource(QObject *parent = nullptr);
    ~SshPtyTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("ssh"); }
    bool isConnected() const override { return m_connected.load(); }
    QString endpointSummary() const override;

    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

    void resize(int cols, int rows);

    static QString detectSshExecutable();
    static QStringList buildSshArguments(const QVariantMap &params);
    static QString buildWindowsCommandLine(const QString &executable, const QStringList &args);
    static QByteArray normalizeConPtyChunk(const QByteArray &raw,
                                           int *lastRowInOut,
                                           QByteArray *pendingEscInOut = nullptr,
                                           bool *lineHasContentInOut = nullptr);

    // Native Windows DPAPI helpers for optional remembered SSH passwords (never stored plaintext).
    static QString protectSecretBase64(const QString &plain);
    static QString unprotectSecretBase64(const QString &cipher);

signals:
    void infoMessage(const QString &message);
    void phaseChanged(const QString &phase); // "Idle", "Connecting", "Authenticating", "Connected"
    void awaitingPasswordChanged(bool awaiting);

private:
    void readerLoop(QString initialPassword);
    void processWatchLoop();
    void cleanupHandles();
    void dispatchPendingRx();

    std::atomic<bool> m_connected{ false };
    std::atomic<bool> m_closing{ false };
    std::atomic<bool> m_authenticated{ false };
    std::atomic<bool> m_rxDispatchScheduled{ false };
    QString m_summary;
    mutable QMutex m_writeMutex;
    QMutex m_rxMutex;
    QByteArray m_pendingRx;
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

#endif // SSHTRANSPORT_H
