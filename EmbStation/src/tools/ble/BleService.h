#ifndef BLESERVICE_H
#define BLESERVICE_H

#include "BleAdvParser.h"
#include "WinRtBleAdvWatcher.h"
#include "WinRtBleLinkManager.h"
#include "WinRtBlePairingManager.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QElapsedTimer>
#include <QHash>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class ExportService;

class BleService : public QObject
{
    Q_OBJECT

    struct CharacteristicRef {
        QLowEnergyService *service = nullptr;
        QLowEnergyCharacteristic characteristic;
        QString serviceUuid;
    };

    struct DescriptorRef {
        QLowEnergyService *service = nullptr;
        QLowEnergyDescriptor descriptor;
        QString characteristicKey;
    };

    struct CachedAdvState {
        QMap<QString, BleAdSection> mergedSections;
        QString advType;
        QString addressType;
        bool hasScanResponse = false;
        bool connectable = true;
        bool hasConnectable = false;
        bool hasTxPower = false;
        int txPowerDbm = 0;
        int packetCount = 0;
        int lastIntervalMs = 0;
        qint64 lastSeenMs = -1;
        int lastRssi = 0;
        QString lastKnownName;
        mutable BleParsedAdvPacket parsedCache;
        mutable bool parsedDirty = true;
    };

public:
    explicit BleService(ExportService *exportService, QObject *parent = nullptr);
    ~BleService() override;

    bool isScanning() const { return m_scanning; }
    QString connectState() const { return m_connectState; }
    QString activeAddress() const { return m_activeAddress; }
    QString activeDeviceName() const { return m_activeDeviceName; }
    int mtu() const { return m_mtu; }
    bool autoReconnect() const { return m_autoReconnect; }
    int reconnectIntervalMs() const { return m_reconnectIntervalMs; }
    int maxReconnectAttempts() const { return m_maxReconnectAttempts; }
    int connectTimeoutMs() const { return m_connectTimeoutMs; }
    bool pairingSupported() const { return m_pairingManager.isSupported(); }
    bool activeBonded() const { return m_activeBonded; }
    QString activeBondProtection() const { return m_activeBondProtection; }
    bool pairingBusy() const { return m_pairingBusy; }
    QString pairingStatusText() const;
    QVariantList bondedDevices() const { return m_bondedDevices; }
    bool linkParamsSupported() const { return m_linkManager.isSupported(); }
    bool hasLinkParams() const { return m_hasLinkParams; }
    int connIntervalRaw() const { return m_connIntervalRaw; }
    double connIntervalMs() const { return m_connIntervalMs; }
    int connLatency() const { return m_connLatency; }
    int supervisionTimeoutMs() const { return m_supervisionTimeoutMs; }
    QString txPhy() const { return m_txPhy; }
    QString rxPhy() const { return m_rxPhy; }
    QString compactPhy() const { return WinRtBleLinkManager::formatCompactPhy(m_txPhy, m_rxPhy); }
    QString preferredConnPreset() const { return m_preferredConnPreset; }
    QString linkPresetStatus() const { return m_linkPresetStatus; }
    QVariantMap linkPresetProfiles() const { return m_linkManager.presetProfiles(); }
    bool wasSecureConnectionUsed() const { return m_wasSecureConnectionUsed; }
    bool hasSecurityInfo() const { return m_hasSecurityInfo; }
    QVariantMap adapterCapabilities() const { return m_adapterCapabilities; }
    bool gattCacheRefreshing() const { return m_gattCacheRefreshing; }

public slots:
    void startScan();
    void stopScan();
    void connectToDevice(const QString &address);
    void reconnectCurrentDevice();
    void disconnectCurrentDevice();
    void readNode(const QString &nodeType, const QString &nodeKey);
    void writeNode(const QString &nodeType,
                   const QString &nodeKey,
                   const QString &payload,
                   bool withResponse,
                   const QString &format);
    void subscribeNode(const QString &nodeKey, bool enableIndicate);
    void unsubscribeNode(const QString &nodeKey);

    void setAutoReconnect(bool enabled);
    void setReconnectIntervalMs(int ms);
    void setMaxReconnectAttempts(int maxAttempts);
    void setConnectTimeoutMs(int ms);

    void refreshBondedDevices();
    void queryPairingStatus(const QString &address = QString());
    void pairDevice(const QString &address = QString(),
                    const QString &protectionLevel = QStringLiteral("Default"),
                    bool autoAcceptJustWorks = true);
    void unpairDevice(const QString &address = QString());
    void respondToPairingPrompt(int requestId, bool accept, const QString &pin = QString());
    void cancelPairingPrompt();
    void refreshLinkParams();
    void requestConnectionPreset(const QString &preset);
    void refreshGattCache();

    void exportScanDevicesAsync(const QString &format,
                                const QVariantList &devices,
                                const QString &targetPath);
    void exportSessionLogsAsync(const QString &format,
                                const QVariantList &logs,
                                const QString &targetPath);

signals:
    void scanStateChanged(bool scanning);
    void deviceDiscovered(const QVariant &deviceInfo);
    void connectionStateChanged(const QString &address, const QString &state, const QString &message);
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
    QVariantMap toDeviceMap(const QBluetoothDeviceInfo &info, int advIntervalMs) const;
    QVariantMap buildAdvDeviceMap(const QString &address,
                                  const QString &fallbackName,
                                  int rssi,
                                  bool fallbackConnectable,
                                  int advIntervalMs,
                                  const QBluetoothDeviceInfo *qtInfo = nullptr) const;
    void ensureDiscoveryAgent();
    void clearServicesForAddress(const QString &address);
    void resetLinkParams();
    void updateConnectState(const QString &address, const QString &state, const QString &message);
    void scheduleReconnectIfEnabled(const QString &reason);
    CharacteristicRef findCharacteristic(const QString &nodeKey) const;
    DescriptorRef findDescriptor(const QString &nodeKey) const;
    QString findCharacteristicKey(QLowEnergyService *service, const QLowEnergyCharacteristic &ch) const;
    QString findDescriptorKey(QLowEnergyService *service, const QLowEnergyDescriptor &desc) const;
    QString findCharacteristicKeyForCccd(QLowEnergyService *service, const QLowEnergyDescriptor &desc) const;
    QByteArray encodePayload(const QString &payload, const QString &format, bool *ok) const;
    QString cachedAddressType(const QString &address) const;
    QString cachedDeviceName(const QString &address) const;
    static QString serviceErrorToText(QLowEnergyService::ServiceError error);
    static QString controllerErrorToText(QLowEnergyController::Error error);
    static QString nowTimestamp();

private slots:
    void onDeviceDiscovered(const QBluetoothDeviceInfo &info);
    void onDeviceUpdated(const QBluetoothDeviceInfo &info, QBluetoothDeviceInfo::Fields updatedFields);
    void onWinRtAdvertisement(const WinRtBleAdvPacket &pkt);
    void onDiscoveryFinished();
    void onDiscoveryError(QBluetoothDeviceDiscoveryAgent::Error error);
    void onControllerConnected();
    void onControllerDisconnected();
    void onControllerError(QLowEnergyController::Error error);
    void onControllerMtuChanged(int mtu);
    void onServiceDiscovered(const QBluetoothUuid &serviceUuid);
    void onServiceDiscoveryFinished();
    void onServiceStateChanged(QLowEnergyService::ServiceState state);
    void onServiceError(QLowEnergyService::ServiceError error);
    void onCharacteristicRead(const QLowEnergyCharacteristic &characteristic, const QByteArray &value);
    void onCharacteristicWritten(const QLowEnergyCharacteristic &characteristic, const QByteArray &value);
    void onCharacteristicChanged(const QLowEnergyCharacteristic &characteristic, const QByteArray &value);
    void onDescriptorRead(const QLowEnergyDescriptor &descriptor, const QByteArray &value);
    void onDescriptorWritten(const QLowEnergyDescriptor &descriptor, const QByteArray &value);
    void onConnectTimeout();
    void onReconnectTimer();

private:
    ExportService *m_exportService = nullptr;
    QBluetoothDeviceDiscoveryAgent *m_discoveryAgent = nullptr;
    WinRtBleAdvWatcher m_winrtWatcher;
    WinRtBlePairingManager m_pairingManager;
    WinRtBleLinkManager m_linkManager;
    bool m_hasLinkParams = false;
    int m_connIntervalRaw = 0;
    double m_connIntervalMs = 0.0;
    int m_connLatency = 0;
    int m_supervisionTimeoutMs = 0;
    QString m_txPhy;
    QString m_rxPhy;
    QString m_preferredConnPreset = QStringLiteral("Default");
    QString m_linkPresetStatus = QStringLiteral("OS Default");
    bool m_hasSecurityInfo = false;
    bool m_wasSecureConnectionUsed = false;
    bool m_gattCacheRefreshing = false;
    QVariantMap m_adapterCapabilities;
    QSet<QString> m_bondedAddresses;
    QVariantList m_bondedDevices;
    bool m_activeBonded = false;
    QString m_activeBondProtection = QStringLiteral("None");
    bool m_pairingBusy = false;
    QString m_pairingAction;
    QMap<QString, QLowEnergyController*> m_controllers;
    QMap<QString, QList<QLowEnergyService*>> m_services;
    QHash<QLowEnergyService*, QString> m_serviceToAddress;
    QHash<QLowEnergyService*, QString> m_serviceToUuid;
    QHash<QString, CharacteristicRef> m_characteristics;
    QHash<QString, DescriptorRef> m_descriptors;
    QMap<QString, QBluetoothDeviceInfo> m_discoveredDevices;
    QHash<QString, CachedAdvState> m_advCache;
    QHash<QString, qint64> m_lastSeenElapsedMs;
    QElapsedTimer m_scanClock;

    bool m_scanning = false;
    QString m_connectState = QStringLiteral("Disconnected");
    QString m_activeAddress;
    QString m_activeDeviceName;
    int m_mtu = 23;

    bool m_userInitiatedDisconnect = false;
    bool m_autoReconnect = false;
    int m_reconnectIntervalMs = 3000;
    int m_maxReconnectAttempts = 5;
    int m_reconnectAttempts = 0;
    int m_connectTimeoutMs = 12000;

    QTimer m_connectTimeoutTimer;
    QTimer m_reconnectTimer;
    QTimer m_winrtScanTimeoutTimer;
    QTimer m_winrtPulseTimer;
};

#endif // BLESERVICE_H
