#ifndef PLUGINBLECLIENT_H
#define PLUGINBLECLIENT_H

#include "plugin_c/embstation_plugin_api.h"
#include "tools/ble/WinRtBleAdvWatcher.h"
#include "tools/ble/WinRtBleLinkManager.h"

#include <QBluetoothUuid>
#include <QByteArray>
#include <QHash>
#include <QLowEnergyCharacteristic>
#include <QLowEnergyController>
#include <QLowEnergyDescriptor>
#include <QLowEnergyService>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <mutex>

// Per-plugin isolated BLE GATT stream channel backed by EmbStation's native WinRT/Qt BLE stack.
// Exposed to external C-ABI plugins declaring the "ble.client" permission via emb_ble_host_vtable_t.
class PluginBleClient : public QObject
{
    Q_OBJECT

public:
    using WorkbenchBleHintProvider = std::function<QVariantMap()>;

    explicit PluginBleClient(WorkbenchBleHintProvider hintProvider = {}, QObject *parent = nullptr);
    ~PluginBleClient() override;

    const emb_ble_host_vtable_t *vtable() const { return &m_vtable; }

    static QBluetoothUuid parseFlexibleUuid(const QString &text, bool *ok = nullptr);
    static int chunkSizeForMtu(int mtu);

    void setCallbacks(const emb_ble_callbacks_t *callbacks, void *userCtx);
    void clearCallbacks();

    int scanStart();
    void scanStop();
    int connectChannel(const QString &mac,
                       const QString &serviceUuid,
                       const QString &writeUuid,
                       const QString &notifyUuid,
                       bool autoReconnect);
    void disconnectChannel();
    int writePayload(const QByteArray &data, bool withResponse);
    int requestConnPreset(const QString &preset);
    QByteArray stateJsonSnapshot() const;

private:
    struct QueuedFrame {
        QByteArray data;
        int offset = 0;
        bool withResponse = true;
    };

    // Pure C-ABI static trampolines
    static void cbSetCallbacks(void *ctx, const emb_ble_callbacks_t *callbacks, void *userCtx);
    static int cbScanStart(void *ctx);
    static void cbScanStop(void *ctx);
    static int cbConnectChannel(void *ctx,
                                const char *macUtf8,
                                const char *serviceUuidUtf8,
                                const char *writeUuidUtf8,
                                const char *notifyUuidUtf8,
                                int autoReconnect);
    static void cbDisconnect(void *ctx);
    static int cbWrite(void *ctx, const uint8_t *data, uint32_t len, int withResponse);
    static int cbRequestConnPreset(void *ctx, const char *presetUtf8);
    static int32_t cbGetStateJson(void *ctx, char *outJson, size_t outCap);

    void startConnectionAttempt();
    void teardownConnection(bool keepTargetForReconnect);
    void scheduleReconnect(const QString &reason);
    void emitStateChanged(const QString &state, const QString &detail = QString());
    void pumpNextWriteChunk();
    void failAllPendingWrites(const QString &error);
    void updateSnapshotLocked();
    QByteArray buildLinkJson() const;

    void onWinRtAdvertisement(const WinRtBleAdvPacket &pkt);
    void onControllerConnected();
    void onControllerDisconnected();
    void onControllerError(QLowEnergyController::Error error);
    void onControllerMtuChanged(int mtu);
    void onServiceDiscovered(const QBluetoothUuid &uuid);
    void onServiceDiscoveryFinished();
    void onServiceStateChanged(QLowEnergyService::ServiceState state);
    void onServiceError(QLowEnergyService::ServiceError error);
    void onCharacteristicChanged(const QLowEnergyCharacteristic &ch, const QByteArray &value);
    void onCharacteristicWritten(const QLowEnergyCharacteristic &ch, const QByteArray &value);
    void onDescriptorWritten(const QLowEnergyDescriptor &desc, const QByteArray &value);

    emb_ble_host_vtable_t m_vtable{};
    WorkbenchBleHintProvider m_hintProvider;

    mutable std::mutex m_cbMutex;
    emb_ble_callbacks_t m_callbacks{};
    void *m_userCtx = nullptr;

    mutable std::mutex m_snapshotMutex;
    QByteArray m_cachedStateJson;

    WinRtBleAdvWatcher m_watcher;
    WinRtBleLinkManager m_linkManager;
    QTimer m_scanPulseTimer;
    QTimer m_scanTimeoutTimer;
    QTimer m_connectTimeoutTimer;
    QTimer m_connectDelayTimer;
    QTimer m_reconnectTimer;
    QTimer m_writePaceTimer;
    QTimer m_writeTimeoutTimer;

    bool m_scanning = false;
    QHash<QString, QString> m_seenAddressTypes;
    QHash<QString, QString> m_seenNames;

    QString m_targetMac;
    QBluetoothUuid m_serviceUuid;
    QBluetoothUuid m_writeUuid;
    QBluetoothUuid m_notifyUuid;
    bool m_autoReconnect = false;
    bool m_manualDisconnect = false;
    int m_reconnectAttempts = 0;

    QPointer<QLowEnergyController> m_controller;
    QPointer<QLowEnergyService> m_service;
    QLowEnergyCharacteristic m_writeChar;
    QLowEnergyCharacteristic m_notifyChar;
    QLowEnergyDescriptor m_cccdDesc;
    bool m_serviceFound = false;
    bool m_channelReady = false;
    bool m_supportsWriteWithResp = false;
    bool m_supportsWriteWithoutResp = false;

    QString m_state = QStringLiteral("Disconnected");
    QString m_lastDetail;
    int m_mtu = 23;
    bool m_hasLinkParams = false;
    int m_connIntervalRaw = 0;
    double m_connIntervalMs = 0.0;
    int m_connLatency = 0;
    int m_supervisionTimeoutMs = 0;
    QString m_txPhy;
    QString m_rxPhy;
    QString m_preferredPreset = QStringLiteral("Default");
    QString m_presetStatus = QStringLiteral("OS Default");

    QQueue<QueuedFrame> m_writeQueue;
    bool m_writeInFlight = false;
    int m_inFlightChunkLen = 0;
};

#endif // PLUGINBLECLIENT_H
