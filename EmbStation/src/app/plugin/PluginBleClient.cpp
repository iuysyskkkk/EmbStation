#include "PluginBleClient.h"

#include "tools/ble/BleAdvParser.h"

#include <QBluetoothAddress>
#include <QBluetoothDeviceInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <algorithm>
#include <cstring>

namespace {
constexpr int kMaxChunkBytes = 244;
constexpr int kFallbackChunkBytes = 20;
constexpr int kWriteNoRespPaceMs = 4;
constexpr int kWriteAckTimeoutMs = 5000;
constexpr int kConnectTimeoutMs = 12000;
constexpr int kMaxReconnectAttempts = 30;
constexpr int kReconnectBaseMs = 1200;
} // namespace

QBluetoothUuid PluginBleClient::parseFlexibleUuid(const QString &text, bool *ok)
{
    QString s = text.trimmed();
    if (s.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
        s = s.mid(2);
    if (s.size() == 4) {
        bool hexOk = false;
        const quint16 v16 = s.toUShort(&hexOk, 16);
        if (hexOk) {
            if (ok) *ok = true;
            return QBluetoothUuid(v16);
        }
    }
    if (s.size() == 8) {
        bool hexOk = false;
        const quint32 v32 = s.toUInt(&hexOk, 16);
        if (hexOk) {
            if (ok) *ok = true;
            return QBluetoothUuid(v32);
        }
    }
    const QBluetoothUuid uuid(s);
    if (ok) *ok = !uuid.isNull();
    return uuid;
}

int PluginBleClient::chunkSizeForMtu(int mtu)
{
    if (mtu <= 23)
        return kFallbackChunkBytes;
    return std::min(mtu - 3, kMaxChunkBytes);
}

PluginBleClient::PluginBleClient(WorkbenchBleHintProvider hintProvider, QObject *parent)
    : QObject(parent)
    , m_hintProvider(std::move(hintProvider))
    , m_watcher(this)
    , m_linkManager(this)
{
    m_vtable.version             = EMB_BLE_API_VERSION;
    m_vtable.struct_size         = sizeof(emb_ble_v1_t);
    m_vtable.set_callbacks       = &PluginBleClient::cbSetCallbacks;
    m_vtable.scan_start          = &PluginBleClient::cbScanStart;
    m_vtable.scan_stop           = &PluginBleClient::cbScanStop;
    m_vtable.connect_channel     = &PluginBleClient::cbConnectChannel;
    m_vtable.disconnect          = &PluginBleClient::cbDisconnect;
    m_vtable.write               = &PluginBleClient::cbWrite;
    m_vtable.request_conn_preset = &PluginBleClient::cbRequestConnPreset;
    m_vtable.get_state_json      = &PluginBleClient::cbGetStateJson;

    connect(&m_watcher, &WinRtBleAdvWatcher::advertisementReceived,
            this, &PluginBleClient::onWinRtAdvertisement);

    m_scanPulseTimer.setSingleShot(false);
    m_scanPulseTimer.setInterval(2500);
    connect(&m_scanPulseTimer, &QTimer::timeout, this, [this]() {
        if (!m_scanning || !m_watcher.isSupported())
            return;
        m_watcher.stop();
        QTimer::singleShot(40, this, [this]() {
            if (m_scanning)
                m_watcher.start();
        });
    });

    m_scanTimeoutTimer.setSingleShot(true);
    m_scanTimeoutTimer.setInterval(30000);
    connect(&m_scanTimeoutTimer, &QTimer::timeout, this, [this]() {
        scanStop();
    });

    m_connectTimeoutTimer.setSingleShot(true);
    m_connectTimeoutTimer.setInterval(kConnectTimeoutMs);
    connect(&m_connectTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (m_channelReady || m_manualDisconnect)
            return;
        teardownConnection(true);
        if (m_autoReconnect) {
            scheduleReconnect(QStringLiteral("Connect timeout"));
        } else {
            emitStateChanged(QStringLiteral("Error"), QStringLiteral("BLE connect timed out"));
        }
    });

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this]() {
        if (m_manualDisconnect || m_targetMac.isEmpty())
            return;
        startConnectionAttempt();
    });

    m_connectDelayTimer.setSingleShot(true);
    connect(&m_connectDelayTimer, &QTimer::timeout, this, [this]() {
        if (m_manualDisconnect || m_targetMac.isEmpty())
            return;
        startConnectionAttempt();
    });

    m_writePaceTimer.setSingleShot(true);
    m_writePaceTimer.setTimerType(Qt::PreciseTimer);
    m_writePaceTimer.setInterval(kWriteNoRespPaceMs);
    connect(&m_writePaceTimer, &QTimer::timeout, this, [this]() {
        if (!m_writeInFlight || m_writeQueue.isEmpty())
            return;
        m_writeInFlight = false;
        QueuedFrame &front = m_writeQueue.head();
        front.offset += m_inFlightChunkLen;
        m_inFlightChunkLen = 0;
        if (front.offset >= front.data.size()) {
            m_writeQueue.dequeue();
            emb_ble_callbacks_v1_t cbs{};
            void *u = nullptr;
            {
                std::lock_guard<std::mutex> lock(m_cbMutex);
                cbs = m_callbacks;
                u = m_userCtx;
            }
            if (cbs.on_write_complete)
                cbs.on_write_complete(u, 1, "");
        }
        pumpNextWriteChunk();
    });

    m_writeTimeoutTimer.setSingleShot(true);
    m_writeTimeoutTimer.setInterval(kWriteAckTimeoutMs);
    connect(&m_writeTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_writeInFlight)
            return;
        m_writeInFlight = false;
        failAllPendingWrites(QStringLiteral("BLE characteristic write timed out"));
    });

    connect(&m_linkManager, &WinRtBleLinkManager::linkParametersUpdated,
            this, [this](const QString &addr, int rawInterval, double intervalMs,
                         int latency, int timeoutMs, bool /*fromEvent*/) {
                if (addr.compare(m_targetMac, Qt::CaseInsensitive) != 0)
                    return;
                m_hasLinkParams = (rawInterval > 0);
                m_connIntervalRaw = rawInterval;
                m_connIntervalMs = intervalMs;
                m_connLatency = latency;
                m_supervisionTimeoutMs = timeoutMs;
                emitStateChanged(m_state,
                                 QStringLiteral("Link params: Interval=%1 ms, Latency=%2, Timeout=%3 ms")
                                     .arg(intervalMs, 0, 'f', 2).arg(latency).arg(timeoutMs));
            });

    connect(&m_linkManager, &WinRtBleLinkManager::phyUpdated,
            this, [this](const QString &addr, const QString &txPhy, const QString &rxPhy, bool /*fromEvent*/) {
                if (addr.compare(m_targetMac, Qt::CaseInsensitive) != 0)
                    return;
                m_txPhy = txPhy;
                m_rxPhy = rxPhy;
                emitStateChanged(m_state, QStringLiteral("PHY updated: TX=%1, RX=%2").arg(txPhy, rxPhy));
            });

    connect(&m_linkManager, &WinRtBleLinkManager::presetRequestCompleted,
            this, [this](const QString &addr, bool ok, const QString &preset,
                         const QString &status, const QString &message) {
                if (!addr.isEmpty() && addr.compare(m_targetMac, Qt::CaseInsensitive) != 0)
                    return;
                if (ok) {
                    m_preferredPreset = preset;
                    m_presetStatus = (preset == QStringLiteral("Default"))
                                         ? QStringLiteral("OS Default")
                                         : QStringLiteral("Active (%1)").arg(status);
                } else {
                    m_presetStatus = status;
                }
                emitStateChanged(m_state,
                                 message.isEmpty()
                                     ? QStringLiteral("Conn preset '%1': %2").arg(preset, m_presetStatus)
                                     : message);
            });

    {
        std::lock_guard<std::mutex> lock(m_snapshotMutex);
        updateSnapshotLocked();
    }
}

PluginBleClient::~PluginBleClient()
{
    clearCallbacks();
    scanStop();
    m_manualDisconnect = true;
    m_reconnectTimer.stop();
    teardownConnection(false);
}

void PluginBleClient::setCallbacks(const emb_ble_callbacks_v1_t *callbacks, void *userCtx)
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    if (callbacks) {
        m_callbacks = *callbacks;
        m_userCtx = userCtx;
    } else {
        m_callbacks = emb_ble_callbacks_v1_t{};
        m_userCtx = nullptr;
    }
}

void PluginBleClient::clearCallbacks()
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    m_callbacks = emb_ble_callbacks_v1_t{};
    m_userCtx = nullptr;
}

int PluginBleClient::scanStart()
{
    if (!m_watcher.isSupported()) {
        m_lastDetail = QStringLiteral("WinRT BLE watcher unsupported on this build");
        std::lock_guard<std::mutex> lock(m_snapshotMutex);
        updateSnapshotLocked();
        return -1;
    }
    if (m_scanning)
        return 0;
    m_seenAddressTypes.clear();
    m_seenNames.clear();
    QString err;
    if (!m_watcher.start(&err)) {
        m_lastDetail = err.isEmpty() ? QStringLiteral("Failed to start WinRT BLE scan") : err;
        std::lock_guard<std::mutex> lock(m_snapshotMutex);
        updateSnapshotLocked();
        return -2;
    }
    m_scanning = true;
    m_lastDetail = QStringLiteral("Scanning nearby BLE devices...");
    m_scanPulseTimer.start();
    m_scanTimeoutTimer.start();
    {
        std::lock_guard<std::mutex> lock(m_snapshotMutex);
        updateSnapshotLocked();
    }
    return 0;
}

void PluginBleClient::scanStop()
{
    m_scanPulseTimer.stop();
    m_scanTimeoutTimer.stop();
    m_watcher.stop();
    if (m_scanning) {
        m_scanning = false;
        std::lock_guard<std::mutex> lock(m_snapshotMutex);
        updateSnapshotLocked();
    }
}

int PluginBleClient::connectChannel(const QString &mac,
                                    const QString &serviceUuid,
                                    const QString &writeUuid,
                                    const QString &notifyUuid,
                                    bool autoReconnect)
{
    const QString normMac = mac.trimmed().toUpper();
    if (QBluetoothAddress(normMac).isNull())
        return -1;

    bool svcOk = false, wrOk = false, ntfOk = false;
    const QBluetoothUuid sUuid = parseFlexibleUuid(serviceUuid, &svcOk);
    const QBluetoothUuid wUuid = parseFlexibleUuid(writeUuid, &wrOk);
    const QBluetoothUuid nUuid = parseFlexibleUuid(notifyUuid, &ntfOk);
    if (!svcOk || !wrOk || !ntfOk)
        return -2;

    scanStop();
    m_manualDisconnect = false;
    m_reconnectTimer.stop();
    m_connectDelayTimer.stop();
    m_reconnectAttempts = 0;

    const bool hadActiveController = (m_controller != nullptr);
    teardownConnection(false);

    m_targetMac = normMac;
    m_serviceUuid = sUuid;
    m_writeUuid = wUuid;
    m_notifyUuid = nUuid;
    m_autoReconnect = autoReconnect;

    if (hadActiveController) {
        emitStateChanged(QStringLiteral("Connecting"),
                         QStringLiteral("Resetting previous BLE link before connecting to %1...").arg(m_targetMac));
        m_connectDelayTimer.start(150);
    } else {
        startConnectionAttempt();
    }
    return 0;
}

void PluginBleClient::disconnectChannel()
{
    m_manualDisconnect = true;
    m_reconnectTimer.stop();
    m_connectDelayTimer.stop();
    m_reconnectAttempts = 0;
    teardownConnection(false);
    m_targetMac.clear();
    emitStateChanged(QStringLiteral("Disconnected"), QStringLiteral("Disconnected by user"));
}

int PluginBleClient::writePayload(const QByteArray &data, bool withResponse)
{
    if (!m_channelReady || !m_service || !m_writeChar.isValid() || data.isEmpty())
        return -1;

    bool useResp = withResponse;
    if (useResp && !m_supportsWriteWithResp && m_supportsWriteWithoutResp)
        useResp = false;
    else if (!useResp && !m_supportsWriteWithoutResp && m_supportsWriteWithResp)
        useResp = true;

    constexpr int kMaxQueuedFrames = 256;
    if (m_writeQueue.size() >= kMaxQueuedFrames)
        return -3; // Backpressure: caller should wait for on_write_complete

    QueuedFrame frame;
    frame.data = data;
    frame.offset = 0;
    frame.withResponse = useResp;
    m_writeQueue.enqueue(std::move(frame));
    pumpNextWriteChunk();
    return 0;
}

int PluginBleClient::requestConnPreset(const QString &preset)
{
    if (!m_linkManager.isSupported() || m_targetMac.isEmpty())
        return -1;
    m_linkManager.requestPreset(preset);
    return 0;
}

QByteArray PluginBleClient::stateJsonSnapshot() const
{
    std::lock_guard<std::mutex> lock(m_snapshotMutex);
    return m_cachedStateJson;
}

void PluginBleClient::startConnectionAttempt()
{
    if (m_targetMac.isEmpty())
        return;

    const QBluetoothAddress btAddr(m_targetMac);
    const QString devName = m_seenNames.value(m_targetMac, m_targetMac);
    QBluetoothDeviceInfo info(btAddr, devName, 0);
    info.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);

    m_channelReady = false;
    m_serviceFound = false;
    m_supportsWriteWithResp = false;
    m_supportsWriteWithoutResp = false;
    m_mtu = 23;
    m_hasLinkParams = false;
    m_connIntervalRaw = 0;
    m_connIntervalMs = 0.0;
    m_connLatency = 0;
    m_supervisionTimeoutMs = 0;
    m_txPhy.clear();
    m_rxPhy.clear();
    m_preferredPreset = QStringLiteral("Default");
    m_presetStatus = QStringLiteral("OS Default");

    m_controller = QLowEnergyController::createCentral(info, this);
    connect(m_controller, &QLowEnergyController::connected, this, &PluginBleClient::onControllerConnected);
    connect(m_controller, &QLowEnergyController::disconnected, this, &PluginBleClient::onControllerDisconnected);
    connect(m_controller, &QLowEnergyController::errorOccurred, this, &PluginBleClient::onControllerError);
    connect(m_controller, &QLowEnergyController::mtuChanged, this, &PluginBleClient::onControllerMtuChanged);
    connect(m_controller, &QLowEnergyController::serviceDiscovered, this, &PluginBleClient::onServiceDiscovered);
    connect(m_controller, &QLowEnergyController::discoveryFinished, this, &PluginBleClient::onServiceDiscoveryFinished);

    emitStateChanged(m_reconnectAttempts > 0 ? QStringLiteral("Reconnecting") : QStringLiteral("Connecting"),
                     QStringLiteral("Connecting to %1...").arg(m_targetMac));
    m_connectTimeoutTimer.start();
    m_controller->connectToDevice();
}

void PluginBleClient::teardownConnection(bool keepTargetForReconnect)
{
    m_connectTimeoutTimer.stop();
    m_writePaceTimer.stop();
    m_writeTimeoutTimer.stop();
    m_writeInFlight = false;
    m_inFlightChunkLen = 0;
    failAllPendingWrites(QStringLiteral("BLE disconnected"));

    // Always release WinRT IBluetoothLEDevice6 + Request handles BEFORE disconnecting controller
    m_linkManager.detach();

    m_channelReady = false;
    m_serviceFound = false;
    m_writeChar = QLowEnergyCharacteristic();
    m_notifyChar = QLowEnergyCharacteristic();
    m_cccdDesc = QLowEnergyDescriptor();

    if (m_service) {
        QLowEnergyService *svc = m_service.data();
        m_service.clear();
        svc->disconnect(this);
        svc->deleteLater();
    }
    if (m_controller) {
        QLowEnergyController *ctrl = m_controller.data();
        m_controller.clear();
        ctrl->disconnect(this);
        if (ctrl->state() != QLowEnergyController::UnconnectedState)
            ctrl->disconnectFromDevice();
        ctrl->deleteLater();
    }

    m_hasLinkParams = false;
    m_connIntervalRaw = 0;
    m_connIntervalMs = 0.0;
    m_connLatency = 0;
    m_supervisionTimeoutMs = 0;
    m_txPhy.clear();
    m_rxPhy.clear();
    m_preferredPreset = QStringLiteral("Default");
    m_presetStatus = QStringLiteral("OS Default");

    if (!keepTargetForReconnect)
        m_autoReconnect = false;
}

void PluginBleClient::scheduleReconnect(const QString &reason)
{
    if (m_manualDisconnect || !m_autoReconnect || m_targetMac.isEmpty()) {
        emitStateChanged(QStringLiteral("Disconnected"), reason);
        return;
    }
    if (m_reconnectAttempts >= kMaxReconnectAttempts) {
        emitStateChanged(QStringLiteral("Error"),
                         QStringLiteral("Reconnect failed after %1 attempts (%2)").arg(m_reconnectAttempts).arg(reason));
        return;
    }
    ++m_reconnectAttempts;
    const int delayMs = std::min(3500, kReconnectBaseMs + (m_reconnectAttempts - 1) * 250);
    emitStateChanged(QStringLiteral("Reconnecting"),
                     QStringLiteral("%1 — retry #%2 in %3 ms").arg(reason).arg(m_reconnectAttempts).arg(delayMs));
    m_reconnectTimer.start(delayMs);
}

QByteArray PluginBleClient::buildLinkJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("address"), m_targetMac);
    obj.insert(QStringLiteral("scanning"), m_scanning);
    obj.insert(QStringLiteral("state"), m_state);
    obj.insert(QStringLiteral("detail"), m_lastDetail);
    obj.insert(QStringLiteral("ready"), m_channelReady);
    obj.insert(QStringLiteral("mtu"), m_mtu);
    obj.insert(QStringLiteral("chunkSize"), chunkSizeForMtu(m_mtu));
    obj.insert(QStringLiteral("supportsWriteWithResponse"), m_supportsWriteWithResp);
    obj.insert(QStringLiteral("supportsWriteWithoutResponse"), m_supportsWriteWithoutResp);
    obj.insert(QStringLiteral("hasLinkParams"), m_hasLinkParams);
    obj.insert(QStringLiteral("intervalRaw"), m_connIntervalRaw);
    obj.insert(QStringLiteral("intervalMs"), m_connIntervalMs);
    obj.insert(QStringLiteral("latency"), m_connLatency);
    obj.insert(QStringLiteral("timeoutMs"), m_supervisionTimeoutMs);
    obj.insert(QStringLiteral("txPhy"), m_txPhy);
    obj.insert(QStringLiteral("rxPhy"), m_rxPhy);
    obj.insert(QStringLiteral("compactPhy"), WinRtBleLinkManager::formatCompactPhy(m_txPhy, m_rxPhy));
    obj.insert(QStringLiteral("preset"), m_preferredPreset);
    obj.insert(QStringLiteral("presetStatus"), m_presetStatus);
    obj.insert(QStringLiteral("linkParamsSupported"), m_linkManager.isSupported());

    if (m_hintProvider) {
        const QVariantMap hint = m_hintProvider();
        obj.insert(QStringLiteral("workbenchBleAddress"), hint.value(QStringLiteral("address")).toString());
        obj.insert(QStringLiteral("workbenchBleName"), hint.value(QStringLiteral("name")).toString());
        obj.insert(QStringLiteral("workbenchBleState"), hint.value(QStringLiteral("state")).toString());
    }
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

void PluginBleClient::updateSnapshotLocked()
{
    m_cachedStateJson = buildLinkJson();
}

void PluginBleClient::emitStateChanged(const QString &state, const QString &detail)
{
    m_state = state;
    m_lastDetail = detail;
    QByteArray json;
    {
        std::lock_guard<std::mutex> lock(m_snapshotMutex);
        updateSnapshotLocked();
        json = m_cachedStateJson;
    }

    emb_ble_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_state_changed) {
        const QByteArray stUtf8 = state.toUtf8();
        cbs.on_state_changed(u, stUtf8.constData(), m_mtu, json.constData());
    }
}

void PluginBleClient::pumpNextWriteChunk()
{
    if (m_writeInFlight || m_writeQueue.isEmpty())
        return;
    if (!m_channelReady || !m_service || !m_writeChar.isValid()) {
        failAllPendingWrites(QStringLiteral("BLE channel not ready"));
        return;
    }

    const QueuedFrame &front = m_writeQueue.head();
    const int chunkMax = chunkSizeForMtu(m_mtu);
    const int remaining = front.data.size() - front.offset;
    if (remaining <= 0) {
        m_writeQueue.dequeue();
        pumpNextWriteChunk();
        return;
    }

    const int chunkLen = std::min(remaining, chunkMax);
    const QByteArray slice = front.data.mid(front.offset, chunkLen);

    m_writeInFlight = true;
    m_inFlightChunkLen = chunkLen;

    if (front.withResponse) {
        m_writeTimeoutTimer.start();
        m_service->writeCharacteristic(m_writeChar, slice, QLowEnergyService::WriteWithResponse);
    } else {
        m_service->writeCharacteristic(m_writeChar, slice, QLowEnergyService::WriteWithoutResponse);
        m_writePaceTimer.start();
    }
}

void PluginBleClient::failAllPendingWrites(const QString &error)
{
    if (m_writeQueue.isEmpty())
        return;
    const int count = m_writeQueue.size();
    m_writeQueue.clear();
    m_writeInFlight = false;
    m_inFlightChunkLen = 0;

    emb_ble_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_write_complete) {
        const QByteArray errUtf8 = error.toUtf8();
        for (int i = 0; i < count; ++i)
            cbs.on_write_complete(u, 0, errUtf8.constData());
    }
}

void PluginBleClient::onWinRtAdvertisement(const WinRtBleAdvPacket &pkt)
{
    if (!m_scanning)
        return;

    const QString normMac = pkt.address.trimmed().toUpper();
    if (normMac.isEmpty())
        return;
    constexpr int kMaxSeenMacs = 2048;
    if (!pkt.addressType.isEmpty() && (m_seenAddressTypes.contains(normMac) || m_seenAddressTypes.size() < kMaxSeenMacs))
        m_seenAddressTypes.insert(normMac, pkt.addressType);

    const BleParsedAdvPacket parsed = BleAdvParser::parseSections(pkt.sections);
    QString name = parsed.localName.trimmed();
    if (name.isEmpty())
        name = pkt.localName.trimmed();
    if (!name.isEmpty()) {
        if (m_seenNames.contains(normMac) || m_seenNames.size() < kMaxSeenMacs)
            m_seenNames.insert(normMac, name);
    } else {
        name = m_seenNames.value(normMac);
    }

    const bool hasFfe0 = parsed.servicesSummary.contains(QStringLiteral("FFE0"), Qt::CaseInsensitive)
                         || parsed.rawPacketHex.contains(QStringLiteral("E0 FF"), Qt::CaseInsensitive);

    QJsonObject adv;
    adv.insert(QStringLiteral("advType"), pkt.advType);
    adv.insert(QStringLiteral("addressType"), pkt.addressType);
    adv.insert(QStringLiteral("connectable"), pkt.connectable);
    adv.insert(QStringLiteral("manufacturer"), parsed.manufacturerSummary);
    adv.insert(QStringLiteral("services"), parsed.servicesSummary);
    adv.insert(QStringLiteral("hasFfe0"), hasFfe0);

    emb_ble_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_scan_device) {
        const QByteArray macUtf8 = normMac.toUtf8();
        const QByteArray nameUtf8 = name.toUtf8();
        const QByteArray advJson = QJsonDocument(adv).toJson(QJsonDocument::Compact);
        cbs.on_scan_device(u, macUtf8.constData(), nameUtf8.constData(), pkt.rssi, advJson.constData());
    }
}

void PluginBleClient::onControllerConnected()
{
    if (!m_controller)
        return;
    m_reconnectAttempts = 0;
    const int curMtu = m_controller->mtu();
    if (curMtu > 0)
        m_mtu = curMtu;

    m_linkManager.attach(m_targetMac, m_seenAddressTypes.value(m_targetMac));
    emitStateChanged(QStringLiteral("Discovering"), QStringLiteral("Connected (MTU=%1), discovering GATT...").arg(m_mtu));
    m_controller->discoverServices();
}

void PluginBleClient::onControllerDisconnected()
{
    const bool wasManual = m_manualDisconnect;
    teardownConnection(!wasManual);
    if (wasManual) {
        emitStateChanged(QStringLiteral("Disconnected"), QStringLiteral("Disconnected"));
    } else if (m_autoReconnect) {
        scheduleReconnect(QStringLiteral("Link lost"));
    } else {
        emitStateChanged(QStringLiteral("Disconnected"), QStringLiteral("Remote device disconnected"));
    }
}

void PluginBleClient::onControllerError(QLowEnergyController::Error error)
{
    const QString msg = m_controller ? m_controller->errorString() : QStringLiteral("BLE error");
    if (m_manualDisconnect || error == QLowEnergyController::NoError)
        return;
    teardownConnection(true);
    if (m_autoReconnect) {
        scheduleReconnect(msg);
    } else {
        emitStateChanged(QStringLiteral("Error"), msg);
    }
}

void PluginBleClient::onControllerMtuChanged(int mtu)
{
    if (mtu <= 0 || mtu == m_mtu)
        return;
    m_mtu = mtu;
    emitStateChanged(m_state, QStringLiteral("ATT MTU updated to %1 bytes").arg(m_mtu));
}

void PluginBleClient::onServiceDiscovered(const QBluetoothUuid &uuid)
{
    if (uuid == m_serviceUuid)
        m_serviceFound = true;
}

void PluginBleClient::onServiceDiscoveryFinished()
{
    if (!m_controller)
        return;
    if (!m_serviceFound) {
        const QList<QBluetoothUuid> all = m_controller->services();
        for (const QBluetoothUuid &u : all) {
            if (u == m_serviceUuid) {
                m_serviceFound = true;
                break;
            }
        }
    }
    if (!m_serviceFound) {
        const QString err = QStringLiteral("Target GATT service not found");
        teardownConnection(true);
        if (m_autoReconnect)
            scheduleReconnect(err);
        else
            emitStateChanged(QStringLiteral("Error"), err);
        return;
    }

    m_service = m_controller->createServiceObject(m_serviceUuid, this);
    if (!m_service) {
        teardownConnection(true);
        emitStateChanged(QStringLiteral("Error"), QStringLiteral("Failed to create GATT service object"));
        return;
    }
    connect(m_service, &QLowEnergyService::stateChanged, this, &PluginBleClient::onServiceStateChanged);
    connect(m_service, &QLowEnergyService::errorOccurred, this, &PluginBleClient::onServiceError);
    connect(m_service, &QLowEnergyService::characteristicChanged, this, &PluginBleClient::onCharacteristicChanged);
    connect(m_service, &QLowEnergyService::characteristicWritten, this, &PluginBleClient::onCharacteristicWritten);
    connect(m_service, &QLowEnergyService::descriptorWritten, this, &PluginBleClient::onDescriptorWritten);
    m_service->discoverDetails();
}

void PluginBleClient::onServiceStateChanged(QLowEnergyService::ServiceState state)
{
    if (!m_service || state != QLowEnergyService::RemoteServiceDiscovered)
        return;

    m_writeChar = m_service->characteristic(m_writeUuid);
    m_notifyChar = m_service->characteristic(m_notifyUuid);
    if (!m_writeChar.isValid() || !m_notifyChar.isValid()) {
        const QString err = QStringLiteral("Required Write/Notify GATT characteristics missing");
        teardownConnection(true);
        if (m_autoReconnect)
            scheduleReconnect(err);
        else
            emitStateChanged(QStringLiteral("Error"), err);
        return;
    }

    const auto props = m_writeChar.properties();
    m_supportsWriteWithResp = props.testFlag(QLowEnergyCharacteristic::Write);
    m_supportsWriteWithoutResp = props.testFlag(QLowEnergyCharacteristic::WriteNoResponse);

    m_cccdDesc = m_notifyChar.descriptor(QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
    if (m_cccdDesc.isValid()) {
        const bool canNotify = m_notifyChar.properties().testFlag(QLowEnergyCharacteristic::Notify);
        const QByteArray cccdVal = canNotify ? QByteArray::fromHex("0100") : QByteArray::fromHex("0200");
        m_service->writeDescriptor(m_cccdDesc, cccdVal);
    } else {
        m_connectTimeoutTimer.stop();
        m_channelReady = true;
        emitStateChanged(QStringLiteral("Ready"), QStringLiteral("GATT channel ready (MTU=%1)").arg(m_mtu));
    }
}

void PluginBleClient::onServiceError(QLowEnergyService::ServiceError error)
{
    if (error == QLowEnergyService::NoError)
        return;
    if (m_writeInFlight) {
        m_writeTimeoutTimer.stop();
        m_writePaceTimer.stop();
        failAllPendingWrites(QStringLiteral("GATT service write error (%1)").arg(static_cast<int>(error)));
    }
}

void PluginBleClient::onCharacteristicChanged(const QLowEnergyCharacteristic &ch, const QByteArray &value)
{
    if (ch.uuid() != m_notifyUuid || value.isEmpty())
        return;

    emb_ble_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_notify) {
        cbs.on_notify(u, reinterpret_cast<const uint8_t *>(value.constData()),
                      static_cast<uint32_t>(value.size()));
    }
}

void PluginBleClient::onCharacteristicWritten(const QLowEnergyCharacteristic &ch, const QByteArray & /*value*/)
{
    if (ch.uuid() != m_writeUuid || !m_writeInFlight || m_writeQueue.isEmpty())
        return;

    m_writeTimeoutTimer.stop();
    m_writeInFlight = false;

    QueuedFrame &front = m_writeQueue.head();
    front.offset += m_inFlightChunkLen;
    m_inFlightChunkLen = 0;

    if (front.offset >= front.data.size()) {
        m_writeQueue.dequeue();
        emb_ble_callbacks_v1_t cbs{};
        void *u = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_cbMutex);
            cbs = m_callbacks;
            u = m_userCtx;
        }
        if (cbs.on_write_complete)
            cbs.on_write_complete(u, 1, "");
    }
    pumpNextWriteChunk();
}

void PluginBleClient::onDescriptorWritten(const QLowEnergyDescriptor &desc, const QByteArray & /*value*/)
{
    if (desc.uuid() != QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration)
        return;
    if (!m_channelReady) {
        m_connectTimeoutTimer.stop();
        m_channelReady = true;
        emitStateChanged(QStringLiteral("Ready"), QStringLiteral("GATT channel ready (MTU=%1)").arg(m_mtu));
    }
}

// ═════════════════════════════════════════════════════════════════════════════
// Pure C-ABI Static Trampolines (thread-safe across plugin worker threads)
// ═════════════════════════════════════════════════════════════════════════════
void PluginBleClient::cbSetCallbacks(void *ctx, const emb_ble_callbacks_v1_t *callbacks, void *userCtx)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (self)
        self->setCallbacks(callbacks, userCtx);
}

int PluginBleClient::cbScanStart(void *ctx)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self) return -1;
    if (QThread::currentThread() == self->thread())
        return self->scanStart();
    QPointer<PluginBleClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->scanStart(); }, Qt::QueuedConnection);
    return 0;
}

void PluginBleClient::cbScanStop(void *ctx)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self) return;
    if (QThread::currentThread() == self->thread()) {
        self->scanStop();
        return;
    }
    QPointer<PluginBleClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->scanStop(); }, Qt::QueuedConnection);
}

int PluginBleClient::cbConnectChannel(void *ctx,
                                      const char *macUtf8,
                                      const char *serviceUuidUtf8,
                                      const char *writeUuidUtf8,
                                      const char *notifyUuidUtf8,
                                      int autoReconnect)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self || !macUtf8 || !serviceUuidUtf8 || !writeUuidUtf8 || !notifyUuidUtf8)
        return -1;
    const QString mac = QString::fromUtf8(macUtf8);
    const QString svc = QString::fromUtf8(serviceUuidUtf8);
    const QString wr  = QString::fromUtf8(writeUuidUtf8);
    const QString ntf = QString::fromUtf8(notifyUuidUtf8);
    const bool autoRec = (autoReconnect != 0);

    if (QThread::currentThread() == self->thread())
        return self->connectChannel(mac, svc, wr, ntf, autoRec);
    QPointer<PluginBleClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, mac, svc, wr, ntf, autoRec]() {
        if (guard) guard->connectChannel(mac, svc, wr, ntf, autoRec);
    }, Qt::QueuedConnection);
    return 0;
}

void PluginBleClient::cbDisconnect(void *ctx)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self) return;
    if (QThread::currentThread() == self->thread()) {
        self->disconnectChannel();
        return;
    }
    QPointer<PluginBleClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->disconnectChannel(); }, Qt::QueuedConnection);
}

int PluginBleClient::cbWrite(void *ctx, const uint8_t *data, uint32_t len, int withResponse)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self || !data || len == 0)
        return -1;
    const QByteArray payload(reinterpret_cast<const char *>(data), static_cast<int>(len));
    const bool withResp = (withResponse != 0);
    if (QThread::currentThread() == self->thread())
        return self->writePayload(payload, withResp);
    QPointer<PluginBleClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, payload, withResp]() {
        if (guard) guard->writePayload(payload, withResp);
    }, Qt::QueuedConnection);
    return 0;
}

int PluginBleClient::cbRequestConnPreset(void *ctx, const char *presetUtf8)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self || !presetUtf8)
        return -1;
    const QString preset = QString::fromUtf8(presetUtf8);
    if (QThread::currentThread() == self->thread())
        return self->requestConnPreset(preset);
    QPointer<PluginBleClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, preset]() {
        if (guard) guard->requestConnPreset(preset);
    }, Qt::QueuedConnection);
    return 0;
}

int32_t PluginBleClient::cbGetStateJson(void *ctx, char *outJson, size_t outCap)
{
    auto *self = static_cast<PluginBleClient *>(ctx);
    if (!self || !outJson || outCap == 0)
        return -1;
    const QByteArray snap = self->stateJsonSnapshot();
    const size_t copyLen = std::min<size_t>(static_cast<size_t>(snap.size()), outCap - 1);
    if (copyLen > 0)
        std::memcpy(outJson, snap.constData(), copyLen);
    outJson[copyLen] = '\0';
    return static_cast<int32_t>(snap.size());
}
