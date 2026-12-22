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
    Q_PROPERTY(bool pairingSupported READ pairingSupported CONSTANT)
    Q_PROPERTY(bool activeBonded READ activeBonded NOTIFY pairingStateChanged)
    Q_PROPERTY(QString activeBondProtection READ activeBondProtection NOTIFY pairingStateChanged)
    Q_PROPERTY(bool pairingBusy READ pairingBusy NOTIFY pairingStateChanged)
    Q_PROPERTY(QString pairingStatusText READ pairingStatusText NOTIFY pairingStateChanged)
    Q_PROPERTY(QVariantList bondedDevices READ bondedDevices NOTIFY bondedDevicesChanged)
    Q_PROPERTY(bool linkParamsSupported READ linkParamsSupported CONSTANT)
    Q_PROPERTY(bool hasLinkParams READ hasLinkParams NOTIFY linkParamsChanged)
    Q_PROPERTY(int connIntervalRaw READ connIntervalRaw NOTIFY linkParamsChanged)
    Q_PROPERTY(double connIntervalMs READ connIntervalMs NOTIFY linkParamsChanged)
    Q_PROPERTY(int connLatency READ connLatency NOTIFY linkParamsChanged)
    Q_PROPERTY(int supervisionTimeoutMs READ supervisionTimeoutMs NOTIFY linkParamsChanged)
    Q_PROPERTY(QString txPhy READ txPhy NOTIFY linkParamsChanged)
    Q_PROPERTY(QString rxPhy READ rxPhy NOTIFY linkParamsChanged)
    Q_PROPERTY(QString compactPhy READ compactPhy NOTIFY linkParamsChanged)
    Q_PROPERTY(QString preferredConnPreset READ preferredConnPreset NOTIFY linkParamsChanged)
    Q_PROPERTY(QString linkPresetStatus READ linkPresetStatus NOTIFY linkParamsChanged)
    Q_PROPERTY(QVariantMap linkPresetProfiles READ linkPresetProfiles CONSTANT)
    Q_PROPERTY(bool hasSecurityInfo READ hasSecurityInfo NOTIFY linkParamsChanged)
    Q_PROPERTY(bool wasSecureConnectionUsed READ wasSecureConnectionUsed NOTIFY linkParamsChanged)
    Q_PROPERTY(QVariantMap adapterCapabilities READ adapterCapabilities NOTIFY linkParamsChanged)
    Q_PROPERTY(bool gattCacheRefreshing READ gattCacheRefreshing NOTIFY linkParamsChanged)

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
    bool pairingSupported() const { return m_service->pairingSupported(); }
    bool activeBonded() const { return m_service->activeBonded(); }
    QString activeBondProtection() const { return m_service->activeBondProtection(); }
    bool pairingBusy() const { return m_service->pairingBusy(); }
    QString pairingStatusText() const { return m_service->pairingStatusText(); }
    QVariantList bondedDevices() const { return m_service->bondedDevices(); }
    bool linkParamsSupported() const { return m_service->linkParamsSupported(); }
    bool hasLinkParams() const { return m_service->hasLinkParams(); }
    int connIntervalRaw() const { return m_service->connIntervalRaw(); }
    double connIntervalMs() const { return m_service->connIntervalMs(); }
    int connLatency() const { return m_service->connLatency(); }
    int supervisionTimeoutMs() const { return m_service->supervisionTimeoutMs(); }
    QString txPhy() const { return m_service->txPhy(); }
    QString rxPhy() const { return m_service->rxPhy(); }
    QString compactPhy() const { return m_service->compactPhy(); }
    QString preferredConnPreset() const { return m_service->preferredConnPreset(); }
    QString linkPresetStatus() const { return m_service->linkPresetStatus(); }
    QVariantMap linkPresetProfiles() const { return m_service->linkPresetProfiles(); }
    bool hasSecurityInfo() const { return m_service->hasSecurityInfo(); }
    bool wasSecureConnectionUsed() const { return m_service->wasSecureConnectionUsed(); }
    QVariantMap adapterCapabilities() const { return m_service->adapterCapabilities(); }
    bool gattCacheRefreshing() const { return m_service->gattCacheRefreshing(); }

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
    Q_INVOKABLE void refreshBondedDevices();
    Q_INVOKABLE void queryPairingStatus(const QString &address = QString());
    Q_INVOKABLE void pairDevice(const QString &address = QString(),
                                const QString &protectionLevel = QStringLiteral("Default"),
                                bool autoAcceptJustWorks = true);
    Q_INVOKABLE void unpairDevice(const QString &address = QString());
    Q_INVOKABLE void respondToPairingPrompt(int requestId, bool accept, const QString &pin = QString());
    Q_INVOKABLE void cancelPairingPrompt();
    Q_INVOKABLE void refreshLinkParams();
    Q_INVOKABLE void requestConnectionPreset(const QString &preset);
    Q_INVOKABLE void refreshGattCache();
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
    void pairingStateChanged();
    void bondedDevicesChanged();
    void deviceBondChanged(const QString &address, bool bonded, const QString &protectionLevel);
    void pairingPromptRequested(int requestId,
                                const QString &address,
                                const QString &deviceName,
                                const QString &pairingKind,
                                const QString &pin);
    void pairingFinished(const QString &address,
                         bool ok,
                         const QString &status,
                         const QString &message);
    void linkParamsChanged();

private:
    BleService *m_service = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
};

#endif // BLEVIEWMODEL_H
