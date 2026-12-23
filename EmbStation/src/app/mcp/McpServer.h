#ifndef MCPSERVER_H
#define MCPSERVER_H

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QVariantList>
#include <QVariantMap>

class BleViewModel;
class ClipboardHelper;
class FirmwareDiffViewModel;
class ScopeDataStore;
class ScopeViewModel;
class SerialViewModel;
class SshViewModel;
class ToolRegistry;

class McpServer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ isRunning NOTIFY stateChanged)
    Q_PROPERTY(bool autoStart READ autoStart WRITE setAutoStart NOTIFY configChanged)
    Q_PROPERTY(int port READ port WRITE setPort NOTIFY configChanged)
    Q_PROPERTY(int listeningPort READ listeningPort NOTIFY stateChanged)
    Q_PROPERTY(bool allowHardwareWrite READ allowHardwareWrite WRITE setAllowHardwareWrite NOTIFY configChanged)
    Q_PROPERTY(QString endpointUrl READ endpointUrl NOTIFY stateChanged)
    Q_PROPERTY(QString authToken READ authToken NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY stateChanged)
    Q_PROPERTY(int callCount READ callCount NOTIFY auditChanged)
    Q_PROPERTY(QVariantList auditLogs READ auditLogs NOTIFY auditChanged)

public:
    struct Dependencies {
        ToolRegistry *toolRegistry = nullptr;
        SerialViewModel *serialVm = nullptr;
        BleViewModel *bleVm = nullptr;
        ScopeViewModel *scopeVm = nullptr;
        ScopeDataStore *scopeStore = nullptr;
        FirmwareDiffViewModel *fwDiffVm = nullptr;
        ClipboardHelper *clipboard = nullptr;
        SshViewModel *sshVm = nullptr;
    };

    explicit McpServer(const Dependencies &deps, QObject *parent = nullptr);
    ~McpServer() override;

    bool isRunning() const { return m_server.isListening(); }
    bool autoStart() const { return m_autoStart; }
    void setAutoStart(bool enabled);
    int port() const { return m_desiredPort; }
    void setPort(int port);
    int listeningPort() const { return m_server.isListening() ? static_cast<int>(m_server.serverPort()) : 0; }

    bool allowHardwareWrite() const { return m_allowHardwareWrite; }
    void setAllowHardwareWrite(bool allow);

    QString endpointUrl() const;
    QString authToken() const { return m_authToken; }
    QString statusText() const;
    QString lastError() const { return m_lastError; }
    int callCount() const { return m_callCount; }
    QVariantList auditLogs() const { return m_auditLogs; }

    Q_INVOKABLE bool start(int overridePort = -1);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void regenerateToken();
    Q_INVOKABLE void clearAuditLogs();

    Q_INVOKABLE QString buildHttpConfigJson() const;
    Q_INVOKABLE QString buildStdioConfigJson() const;
    Q_INVOKABLE void copyHttpConfig() const;
    Q_INVOKABLE void copyStdioConfig() const;

    // Runs lightweight stdio JSON-RPC bridge forwarding to the running EmbStation GUI MCP endpoint
    static int runStdioBridge();
    static QString discoveryFilePath();

signals:
    void stateChanged();
    void configChanged();
    void auditChanged();
    void switchToolRequested(const QString &toolId, bool asSplit);

private slots:
    void onNewConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();

private:
    struct HttpClientState {
        QByteArray buffer;
    };

    void handleHttpRequest(QTcpSocket *socket, const QByteArray &rawRequest);
    void sendHttpResponse(QTcpSocket *socket, int statusCode, const QByteArray &statusText,
                          const QByteArray &body, const QByteArray &contentType = "application/json; charset=utf-8");

    QJsonObject handleJsonRpc(const QJsonObject &req, bool *isNotification);
    QJsonArray buildToolSchemas() const;
    QJsonArray buildResourceSchemas() const;
    QJsonObject executeToolCall(const QString &name, const QJsonObject &args, bool *isError);
    QJsonObject readResource(const QString &uri, bool *isError) const;

    // Concrete tool handlers
    QJsonObject toolAppStatus() const;
    QJsonObject toolAppSwitch(const QJsonObject &args, bool *isError);
    QJsonObject toolSerialListPorts();
    QJsonObject toolSerialOpen(const QJsonObject &args, bool *isError);
    QJsonObject toolSerialClose();
    QJsonObject toolSerialSend(const QJsonObject &args, bool *isError);
    QJsonObject toolSerialReadLogs(const QJsonObject &args) const;
    QJsonObject toolRttOpen(const QJsonObject &args, bool *isError);
    QJsonObject toolRttSetChannels(const QJsonObject &args, bool *isError);
    QJsonObject toolRttListChannels() const;
    QJsonObject toolBleScanStart();
    QJsonObject toolBleScanStop();
    QJsonObject toolBleGetDevices(const QJsonObject &args) const;
    QJsonObject toolBleGetGatt() const;
    QJsonObject toolBleConnect(const QJsonObject &args, bool *isError);
    QJsonObject toolBleDisconnect();
    QJsonObject toolBleReadChar(const QJsonObject &args, bool *isError);
    QJsonObject toolBleWriteChar(const QJsonObject &args, bool *isError);
    QJsonObject toolBleSubscribe(const QJsonObject &args, bool *isError);
    QJsonObject toolBleGetLinkInfo() const;
    QJsonObject toolBleBond(const QJsonObject &args, bool *isError);
    QJsonObject toolBleRefreshGatt();
    QJsonObject toolSshStatus() const;
    QJsonObject toolSshReadLogs(const QJsonObject &args) const;
    QJsonObject toolSshSendCommand(const QJsonObject &args, bool *isError);
    QJsonObject toolSftpListDir(const QJsonObject &args, bool *isError);
    QJsonObject toolScopeGetChannels() const;
    QJsonObject toolScopeGetStats(const QJsonObject &args) const;
    QJsonObject toolScopePushMarker(const QJsonObject &args, bool *isError);
    QJsonObject toolScopeAutoGroup();
    QJsonObject toolScopeSendCommand(const QJsonObject &args, bool *isError);
    QJsonObject toolScopeControl(const QJsonObject &args, bool *isError);
    QJsonObject toolScopeGetFft(const QJsonObject &args, bool *isError) const;
    QJsonObject toolScopeSaveCapture(const QJsonObject &args, bool *isError) const;
    QJsonObject toolDiffCompareFiles(const QJsonObject &args, bool *isError) const;
    QJsonObject toolProtocolCrc(const QJsonObject &args, bool *isError) const;
    QJsonObject toolCryptoHash(const QJsonObject &args, bool *isError) const;

    bool isWriteTool(const QString &name) const;
    void loadConfig();
    void saveConfig() const;
    void appendAudit(const QString &toolName, const QString &status, const QString &summary);
    void writeDiscoveryFile() const;
    void removeDiscoveryFile() const;
    static QString generateRandomToken();

    Dependencies m_deps;
    QTcpServer m_server;
    QHash<QTcpSocket *, HttpClientState> m_clients;

    int m_desiredPort = 27182;
    bool m_autoStart = true;
    bool m_allowHardwareWrite = false;
    QString m_authToken;
    QString m_lastError;
    int m_callCount = 0;
    QVariantList m_auditLogs;

    // Live BLE snapshots mirrored from BleViewModel signals for instant AI inspection
    QHash<QString, QVariantMap> m_bleDevices;
    QVariantList m_bleGattNodes;
    QHash<QString, QVariantMap> m_bleNodeValues;
};

#endif // MCPSERVER_H
