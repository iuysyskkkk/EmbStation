#ifndef SERIALVIEWMODEL_H
#define SERIALVIEWMODEL_H

#include <QFile>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <atomic>

#include "SerialLogModel.h"
#include "SerialWorker.h"
#include "core/AsyncFileWriter.h"
#include "transport/JLinkSessionHub.h"
#include "transport/TerminalSessionStore.h"

class ClipboardHelper;
class ExportService;

class SerialViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList availablePorts READ availablePorts NOTIFY availablePortsChanged)
    Q_PROPERTY(QStringList availablePortsDisplay READ availablePortsDisplay NOTIFY availablePortsChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString activePort READ activePort NOTIFY activePortChanged)
    Q_PROPERTY(QString activePortDescription READ activePortDescription NOTIFY activePortChanged)
    Q_PROPERTY(int activeBaudRate READ activeBaudRate NOTIFY activePortChanged)
    Q_PROPERTY(qint64 rxBytes READ rxBytes NOTIFY statsChanged)
    Q_PROPERTY(qint64 txBytes READ txBytes NOTIFY statsChanged)
    Q_PROPERTY(QString rxRateText READ rxRateText NOTIFY rateChanged)
    Q_PROPERTY(QString txRateText READ txRateText NOTIFY rateChanged)
    Q_PROPERTY(bool dtr READ dtr WRITE setDtr NOTIFY lineControlChanged)
    Q_PROPERTY(bool rts READ rts WRITE setRts NOTIFY lineControlChanged)
    Q_PROPERTY(int frameTimeoutMs READ frameTimeoutMs WRITE setFrameTimeoutMs NOTIFY settingsChanged)
    Q_PROPERTY(int batchFlushMs READ batchFlushMs WRITE setBatchFlushMs NOTIFY settingsChanged)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY settingsChanged)
    Q_PROPERTY(bool capturing READ capturing NOTIFY captureChanged)
    Q_PROPERTY(QString capturePath READ capturePath NOTIFY captureChanged)
    Q_PROPERTY(bool autoSaveEnabled READ autoSaveEnabled WRITE setAutoSaveEnabled NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveDir READ autoSaveDir WRITE setAutoSaveDir NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveFilePath READ autoSaveFilePath NOTIFY autoSaveChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(SerialLogModel* logModel READ logModel CONSTANT)
    Q_PROPERTY(QString transportMode READ transportMode WRITE setTransportMode NOTIFY transportModeChanged)
    Q_PROPERTY(QString rttDllPath READ rttDllPath WRITE setRttDllPath NOTIFY rttConfigChanged)
    Q_PROPERTY(bool rttDllDetected READ rttDllDetected NOTIFY rttConfigChanged)
    Q_PROPERTY(QString connectionState READ connectionState NOTIFY connectionStateChanged)
    Q_PROPERTY(bool waitingReconnect READ waitingReconnect NOTIFY connectionStateChanged)
    Q_PROPERTY(QString reconnectPort READ reconnectPort NOTIFY connectionStateChanged)
    Q_PROPERTY(QVariantList savedSessions READ savedSessions NOTIFY savedSessionsChanged)

public:
    explicit SerialViewModel(ExportService *exportService,
                             ClipboardHelper *clipboard,
                             QObject *parent = nullptr);
    ~SerialViewModel() override;

    QStringList availablePorts() const { return m_ports; }
    QStringList availablePortsDisplay() const { return m_portDisplay; }
    bool connected() const { return m_connected; }
    QString activePort() const { return m_activePort; }
    QString activePortDescription() const;
    int activeBaudRate() const { return m_activeBaudRate; }
    qint64 rxBytes() const { return m_rxBytes; }
    qint64 txBytes() const { return m_txBytes; }
    QString rxRateText() const { return m_rxRateText; }
    QString txRateText() const { return m_txRateText; }
    bool dtr() const { return m_dtr; }
    bool rts() const { return m_rts; }
    int frameTimeoutMs() const { return m_frameTimeoutMs; }
    int batchFlushMs() const { return m_batchFlushMs; }
    bool autoReconnect() const { return m_autoReconnect; }
    void setAutoReconnect(bool enabled);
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
    QString transportMode() const { return m_transportMode; }
    QString rttDllPath() const { return m_rttDllPath; }
    bool rttDllDetected() const { return !m_rttDllPath.isEmpty(); }
    QString connectionState() const { return m_connectionState; }
    bool waitingReconnect() const { return m_waitingReconnect; }
    QString reconnectPort() const { return m_reconnectPort; }
    QVariantList savedSessions() const;

    void setTransportMode(const QString &mode);
    void setRttDllPath(const QString &path);

    Q_INVOKABLE void refreshPorts();
    Q_INVOKABLE QString portNameAt(int index) const;
    Q_INVOKABLE int indexOfPort(const QString &portName) const;
    Q_INVOKABLE QString portDescription(const QString &portName) const;
    Q_INVOKABLE void cancelReconnect();
    Q_INVOKABLE bool openPort(const QString &portName,
                              int baudRate,
                              int dataBits,
                              int stopBits,
                              int parity,
                              int flowControl);
    Q_INVOKABLE bool openJLinkRtt(const QString &device,
                                  const QString &iface,
                                  int speedKhz,
                                  int upChannel,
                                  int downChannel,
                                  const QString &rttAddress = QString(),
                                  const QString &dllPath = QString());
    Q_INVOKABLE void setRttChannels(int upChannel, int downChannel);
    Q_INVOKABLE void pickJLinkDll();
    Q_INVOKABLE void saveSessionProfile(const QVariantMap &profile);
    Q_INVOKABLE void togglePinSession(const QString &id);
    Q_INVOKABLE void renameSession(const QString &id, const QString &newName);
    Q_INVOKABLE void updateSessionMeta(const QString &id, const QString &newName, const QString &newNote);
    Q_INVOKABLE void deleteSession(const QString &id);
    Q_INVOKABLE void closePort();
    Q_INVOKABLE bool sendText(const QString &text,
                              bool asHex,
                              const QString &newlineMode,
                              const QString &checksumMode = QStringLiteral("None"));
    Q_INVOKABLE bool validateHex(const QString &text) const;
    Q_INVOKABLE int previewByteCount(const QString &text,
                                     bool asHex,
                                     const QString &newlineMode,
                                     const QString &checksumMode = QStringLiteral("None")) const;
    Q_INVOKABLE QString previewChecksumHex(const QString &text,
                                           bool asHex,
                                           const QString &newlineMode,
                                           const QString &checksumMode) const;
    Q_INVOKABLE void setDtr(bool enabled);
    Q_INVOKABLE void setRts(bool enabled);
    Q_INVOKABLE void setFrameTimeoutMs(int ms);
    Q_INVOKABLE void setBatchFlushMs(int ms);
    Q_INVOKABLE void startCapture(const QString &filePath);
    Q_INVOKABLE void stopCapture();
    Q_INVOKABLE void pickAutoSaveDir();
    Q_INVOKABLE void openAutoSaveFolder() const;
    Q_INVOKABLE void clearLog();
    Q_INVOKABLE void resetStats();
    Q_INVOKABLE void exportLogAsync(const QString &format, const QString &targetPath = QString());
    Q_INVOKABLE QString exportQuickSendConfig(const QString &jsonContent, const QString &targetPath = QString());
    Q_INVOKABLE QString importQuickSendConfig(const QString &sourcePath);
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

signals:
    void availablePortsChanged();
    void connectedChanged();
    void activePortChanged();
    void statsChanged();
    void rateChanged();
    void lineControlChanged();
    void settingsChanged();
    void captureChanged();
    void autoSaveChanged();
    void exportingChanged();
    void lastErrorChanged();
    void transportModeChanged();
    void rttConfigChanged();
    void connectionStateChanged();
    void savedSessionsChanged();
    void exportFinished(bool ok, const QString &path, const QString &error);

private slots:
    void onWorkerOpened(const QString &portName, int baudRate);
    void onWorkerClosed(const QString &portName, const QString &reason);
    void onWorkerError(const QString &message);
    void onWorkerEntriesReady(const QVector<SerialLogEntry> &entries, qint64 rxDelta, qint64 txDelta);
    void onWorkerCaptureChanged(bool active, const QString &path, const QString &error);
    void onRttConnectedChanged(bool isConn);
    void onRttBytesReceived(const QByteArray &chunk);
    void onRttError(const QString &message);
    void onRttInfo(const QString &message);
    void onRttFlushTick();
    void onRttBatchFlush();
    void onRateTick();
    void onHotplugTick();
    void onReconnectDelayTimeout();

private:
    void setLastError(const QString &error);
    void setConnectionState(const QString &state);
    void refreshPortsAsync(bool triggerHotplugChecks = false);
    void applyEnumeratedPorts(const QStringList &nextPorts,
                              const QStringList &nextDisplay,
                              const QHash<QString, QString> &nextHints,
                              const QHash<QString, QString> &nextDescriptions,
                              bool triggerHotplugChecks);
    void updateHotplugInterval();
    QString currentAutoSaveTag() const;
    void loadAutoSaveSettings();
    void saveAutoSaveSettings() const;
    QString defaultAutoSaveDir() const;
    void startAutoSaveSession(const QString &sessionTag);
    void stopAutoSaveSession();
    void writeAutoSaveEntry(const SerialLogEntry &entry);
    void recordLogEntry(const SerialLogEntry &entry);
    void recordLogEntries(const QVector<SerialLogEntry> &entries);
    QByteArray buildPayload(const QString &text,
                            bool asHex,
                            const QString &newlineMode,
                            const QString &checksumMode,
                            bool *ok) const;

    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
    QThread m_workerThread;
    SerialWorker *m_worker = nullptr;
    SerialLogModel m_logModel;

    QStringList m_ports;
    QStringList m_portDisplay;
    QHash<QString, QString> m_portHints;
    QHash<QString, QString> m_portDescriptions;

    bool m_connected = false;
    QString m_activePort;
    int m_activeBaudRate = 115200;

    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;
    qint64 m_rxWindowBytes = 0;
    qint64 m_txWindowBytes = 0;
    QString m_rxRateText = QStringLiteral("0 B/s");
    QString m_txRateText = QStringLiteral("0 B/s");

    bool m_dtr = true;
    bool m_rts = false;
    int m_frameTimeoutMs = 25;
    int m_batchFlushMs = 25;
    bool m_autoReconnect = true;
    bool m_waitingReconnect = false;
    bool m_attemptingAutoReconnect = false;
    bool m_disconnectPending = false;
    int m_reconnectRetries = 0;
    QString m_reconnectPort;
    QVariantMap m_lastSerialConfig;
    QTimer m_reconnectDelayTimer;

    bool m_capturing = false;
    QString m_capturePath;
    bool m_autoSaveEnabled = true;
    QString m_autoSaveDir;
    QString m_autoSaveFilePath;
    AsyncFileWriter m_autoSaveWriter;
    bool m_exporting = false;
    QString m_lastError;

    QTimer m_rateTimer;
    QTimer m_hotplugTimer;
    std::atomic<bool> m_portScanRunning{false};

    // Native SEGGER J-Link RTT Viewer backend (replaces standalone RTT Viewer)
    QString m_transportMode = QStringLiteral("Serial");
    QString m_connectionState = QStringLiteral("Idle");
    QString m_rttDllPath;
    QString m_rttDeviceName;
    QString m_rttSessionLabel;
    bool m_rttActive = false;
    JLinkRttTelemetrySource m_rttSource;
    QByteArray m_rttRxBuffer;
    QVector<SerialLogEntry> m_rttPendingEntries;
    QTimer m_rttFlushTimer;
    QTimer m_rttBatchTimer;
    bool m_rttStatsDirty = false;
    QFile m_rttCaptureFile;

    // Saved & recent devices for Serial / J-Link RTT
    TerminalSessionStore m_sessionStore;
    QVariantMap m_pendingSerialConfig;
    QVariantMap m_pendingRttConfig;
    QString m_activeRttSessionId;
};

#endif // SERIALVIEWMODEL_H
