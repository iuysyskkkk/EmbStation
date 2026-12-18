#ifndef BLEVIEWMODEL_H
#define BLEVIEWMODEL_H

#include <QObject>
#include <QVariantList>

#include "BleService.h"

class ClipboardHelper;
class ExportService;

class BleViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool scanning READ isScanning NOTIFY scanStateChanged)
    Q_PROPERTY(QString connectState READ connectState NOTIFY statePropsChanged)
    Q_PROPERTY(QString activeAddress READ activeAddress NOTIFY statePropsChanged)
    Q_PROPERTY(QString activeDeviceName READ activeDeviceName NOTIFY statePropsChanged)
    Q_PROPERTY(int mtu READ mtu NOTIFY mtuChanged)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY settingsChanged)
    Q_PROPERTY(int reconnectIntervalMs READ reconnectIntervalMs WRITE setReconnectIntervalMs NOTIFY settingsChanged)
    Q_PROPERTY(int maxReconnectAttempts READ maxReconnectAttempts WRITE setMaxReconnectAttempts NOTIFY settingsChanged)
    Q_PROPERTY(int connectTimeoutMs READ connectTimeoutMs WRITE setConnectTimeoutMs NOTIFY settingsChanged)

public:
    explicit BleViewModel(ExportService *exportService,
                          ClipboardHelper *clipboard,
                          QObject *parent = nullptr);

    bool isScanning() const { return m_service->isScanning(); }
    QString connectState() const { return m_service->connectState(); }
    QString activeAddress() const { return m_service->activeAddress(); }
    QString activeDeviceName() const { return m_service->activeDeviceName(); }
    int mtu() const { return m_service->mtu(); }
    bool autoReconnect() const { return m_service->autoReconnect(); }
    int reconnectIntervalMs() const { return m_service->reconnectIntervalMs(); }
    int maxReconnectAttempts() const { return m_service->maxReconnectAttempts(); }
    int connectTimeoutMs() const { return m_service->connectTimeoutMs(); }

    Q_INVOKABLE void startScan();
    Q_INVOKABLE void stopScan();
    Q_INVOKABLE void connectToDevice(const QString &address);
    Q_INVOKABLE void reconnectCurrentDevice();
    Q_INVOKABLE void disconnectCurrentDevice();
    Q_INVOKABLE void readNode(const QString &nodeType, const QString &nodeKey);
    Q_INVOKABLE void writeNode(const QString &nodeType,
                               const QString &nodeKey,
                               const QString &payload,
                               bool withResponse,
                               const QString &format);
    Q_INVOKABLE void subscribeNode(const QString &nodeKey, bool enableIndicate);
    Q_INVOKABLE void unsubscribeNode(const QString &nodeKey);
    Q_INVOKABLE void setAutoReconnect(bool enabled);
    Q_INVOKABLE void setReconnectIntervalMs(int ms);
    Q_INVOKABLE void setMaxReconnectAttempts(int maxAttempts);
    Q_INVOKABLE void setConnectTimeoutMs(int ms);
    Q_INVOKABLE void exportScanDevicesAsync(const QString &format,
                                            const QVariantList &devices,
                                            const QString &targetPath = QString());
    Q_INVOKABLE void exportSessionLogsAsync(const QString &format,
                                            const QVariantList &logs,
                                            const QString &targetPath = QString());
    Q_INVOKABLE bool validateHex(const QString &text) const;
    Q_INVOKABLE int payloadByteCount(const QString &text, const QString &format) const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

signals:
    void scanStateChanged(bool scanning);
    void deviceDiscovered(const QVariant &deviceInfo);
    void connectionStateChanged(const QString &address, const QString &state, const QString &message);
    void statePropsChanged();
    void mtuChanged(int mtu);
    void gattReset();
    void gattNodeDiscovered(const QVariant &nodeInfo);
    void nodeValueUpdated(const QString &nodeKey,
                          const QString &displayUuid,
                          const QString &hexValue,
                          const QString &asciiValue,
                          const QString &timestamp);
    void subscriptionChanged(const QString &characteristicKey, const QString &mode);
    void ioEvent(const QString &direction,
                 const QString &objectType,
                 const QString &operation,
                 const QString &status,
                 const QString &payload);
    void errorOccurred(const QString &message);
    void settingsChanged();
    void exportFinished(bool ok, const QString &path, const QString &error);

private:
    BleService *m_service = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
};

#endif // BLEVIEWMODEL_H
