#ifndef PLUGINTRANSPORTCLIENTS_H
#define PLUGINTRANSPORTCLIENTS_H

#include "plugin_c/emb_serial_api.h"
#include "plugin_c/emb_jlink_api.h"
#include "plugin_c/emb_ssh_api.h"
#include "transport/JLinkSessionHub.h"
#include "transport/SftpClient.h"
#include "transport/SshTransport.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QSerialPort>
#include <QString>
#include <mutex>

// ── 1. Per-plugin isolated Serial / UART client ("serial.client") ───────────
class PluginSerialClient : public QObject
{
    Q_OBJECT
public:
    explicit PluginSerialClient(QObject *parent = nullptr);
    ~PluginSerialClient() override;

    const emb_serial_v1_t *vtable() const { return &m_vtable; }
    void clearCallbacks();

    static QByteArray listPortsJsonSnapshot();

private:
    static void cbSetCallbacks(void *ctx, const emb_serial_callbacks_v1_t *callbacks, void *userCtx);
    static int32_t cbListPortsJson(void *ctx, char *outJson, size_t outCap);
    static int cbOpen(void *ctx, const char *portNameUtf8, int baudRate, int dataBits, int parity, int stopBits, int flowControl);
    static void cbClose(void *ctx);
    static int cbWrite(void *ctx, const uint8_t *data, uint32_t len);
    static int cbSetDtrRts(void *ctx, int dtr, int rts);
    static int32_t cbGetStateJson(void *ctx, char *outJson, size_t outCap);

    void setCallbacks(const emb_serial_callbacks_v1_t *callbacks, void *userCtx);
    int openPort(const QString &portName, int baudRate, int dataBits, int parity, int stopBits, int flowControl);
    void closePort();
    int writeBytes(const QByteArray &data);
    int setDtrRts(int dtr, int rts);
    QByteArray stateJsonSnapshot() const;

    void emitState(const QString &state, const QString &detail = QString());
    void emitError(const QString &err);
    void updateSnapshotLocked();

    emb_serial_v1_t m_vtable{};
    mutable std::mutex m_cbMutex;
    emb_serial_callbacks_v1_t m_callbacks{};
    void *m_userCtx = nullptr;

    mutable std::mutex m_snapshotMutex;
    QByteArray m_cachedStateJson;

    QSerialPort m_port;
    QString m_state = QStringLiteral("Closed");
    QString m_lastDetail;
    QString m_portName;
    int m_baudRate = 115200;
};

// ── 2. Per-plugin shared J-Link RTT client ("jlink.client") ─────────────────
class PluginJLinkClient : public QObject
{
    Q_OBJECT
public:
    explicit PluginJLinkClient(QObject *parent = nullptr);
    ~PluginJLinkClient() override;

    const emb_jlink_v1_t *vtable() const { return &m_vtable; }
    void clearCallbacks();

private:
    static void cbSetCallbacks(void *ctx, const emb_jlink_callbacks_v1_t *callbacks, void *userCtx);
    static int cbOpenRtt(void *ctx, const char *deviceUtf8, const char *ifaceUtf8,
                         int speedKhz, int upChannel, int downChannel, const char *rttAddrUtf8);
    static void cbClose(void *ctx);
    static int cbWriteRtt(void *ctx, const uint8_t *data, uint32_t len);
    static int32_t cbGetStateJson(void *ctx, char *outJson, size_t outCap);

    void setCallbacks(const emb_jlink_callbacks_v1_t *callbacks, void *userCtx);
    int openRtt(const QString &device, const QString &iface, int speedKhz,
                int upChannel, int downChannel, const QString &rttAddr);
    void closeRtt();
    int writeRtt(const QByteArray &data);
    QByteArray stateJsonSnapshot() const;

    void emitState(bool connected, const QString &detail = QString());
    void updateSnapshotLocked();

    emb_jlink_v1_t m_vtable{};
    mutable std::mutex m_cbMutex;
    emb_jlink_callbacks_v1_t m_callbacks{};
    void *m_userCtx = nullptr;

    mutable std::mutex m_snapshotMutex;
    QByteArray m_cachedStateJson;

    int m_subscriberId = 0;
    bool m_connected = false;
    QString m_device;
    QString m_iface = QStringLiteral("SWD");
    int m_speedKhz = 4000;
    int m_upChannel = 0;
    int m_downChannel = 0;
    QString m_rttAddress;
    QString m_lastDetail;
};

// ── 3. Per-plugin isolated SSH / SFTP client ("ssh.client") ─────────────────
class PluginSshClient : public QObject
{
    Q_OBJECT
public:
    explicit PluginSshClient(QObject *parent = nullptr);
    ~PluginSshClient() override;

    const emb_ssh_v1_t *vtable() const { return &m_vtable; }
    void clearCallbacks();

private:
    static void cbSetCallbacks(void *ctx, const emb_ssh_callbacks_v1_t *callbacks, void *userCtx);
    static int cbConnectSsh(void *ctx, const char *paramsJsonUtf8);
    static void cbDisconnectSsh(void *ctx);
    static int cbSendSsh(void *ctx, const uint8_t *data, uint32_t len);
    static int cbConnectSftp(void *ctx, const char *paramsJsonUtf8);
    static void cbDisconnectSftp(void *ctx);
    static int cbSftpList(void *ctx, const char *remotePathUtf8);
    static int cbSftpUpload(void *ctx, const char *localPathUtf8);
    static int cbSftpDownload(void *ctx, const char *remoteNameUtf8, int isDir, const char *localDestDirUtf8);
    static int32_t cbGetStateJson(void *ctx, char *outJson, size_t outCap);

    void setCallbacks(const emb_ssh_callbacks_v1_t *callbacks, void *userCtx);
    int connectSsh(const QByteArray &paramsJson);
    void disconnectSsh();
    int sendSsh(const QByteArray &data);
    int connectSftp(const QByteArray &paramsJson);
    void disconnectSftp();
    int sftpList(const QString &remotePath);
    int sftpUpload(const QString &localPath);
    int sftpDownload(const QString &remoteName, bool isDir, const QString &localDestDir);
    QByteArray stateJsonSnapshot() const;

    void emitState(const QString &state, const QString &detail = QString());
    void emitSftpEvent(const QJsonObject &evt);
    void updateSnapshotLocked();

    emb_ssh_v1_t m_vtable{};
    mutable std::mutex m_cbMutex;
    emb_ssh_callbacks_v1_t m_callbacks{};
    void *m_userCtx = nullptr;

    mutable std::mutex m_snapshotMutex;
    QByteArray m_cachedStateJson;

    SshPtyTelemetrySource m_ssh;
    SftpClient m_sftp;
    QString m_sshState = QStringLiteral("Disconnected");
    QString m_lastDetail;
    bool m_sftpConnected = false;
    QString m_sftpPath = QStringLiteral("/");
};

#endif // PLUGINTRANSPORTCLIENTS_H
