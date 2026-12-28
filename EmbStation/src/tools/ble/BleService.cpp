#include "BleService.h"
#include "GattUuidRegistry.h"
#include "core/ExportService.h"
#include "core/ProtocolUtils.h"

#include <QBluetoothAddress>
#include <QBluetoothUuid>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

namespace {
bool maybeLeDevice(const QBluetoothDeviceInfo &info)
{
    const auto cfg = info.coreConfigurations();
    if (cfg & QBluetoothDeviceInfo::LowEnergyCoreConfiguration)
        return true;
    if (cfg == QBluetoothDeviceInfo::UnknownCoreConfiguration)
        return true;
    return false;
}

QString propertiesToText(QLowEnergyCharacteristic::PropertyTypes props)
{
    QStringList out;
    if (props & QLowEnergyCharacteristic::Read) out << QStringLiteral("R");
    if (props & QLowEnergyCharacteristic::Write) out << QStringLiteral("W");
    if (props & QLowEnergyCharacteristic::WriteNoResponse) out << QStringLiteral("WWR");
    if (props & QLowEnergyCharacteristic::Notify) out << QStringLiteral("N");
    if (props & QLowEnergyCharacteristic::Indicate) out << QStringLiteral("I");
    return out.join(QStringLiteral(","));
}

QString descriptorPropertiesToText(const QLowEnergyDescriptor &descriptor)
{
    bool ok = false;
    const quint16 shortUuid = descriptor.uuid().toUInt16(&ok);
    if (!ok)
        return QStringLiteral("R,W");

    switch (shortUuid) {
    case 0x2900:
    case 0x2904:
    case 0x2905:
    case 0x2906:
    case 0x2907:
    case 0x2908:
        return QStringLiteral("R");
    default:
        return QStringLiteral("R,W");
    }
}

QString characteristicNodeKey(const QString &serviceUuid,
                              const QLowEnergyCharacteristic &ch,
                              int characteristicIndex)
{
    return QStringLiteral("CH|%1|%2|%3")
        .arg(serviceUuid,
             GattUuidRegistry::formatUuidFull(ch.uuid()),
             QString::number(characteristicIndex));
}

QString descriptorNodeKey(const QString &characteristicKey,
                          const QLowEnergyDescriptor &desc,
                          int descriptorIndex)
{
    return QStringLiteral("DS|%1|%2|%3")
        .arg(characteristicKey,
             GattUuidRegistry::formatUuidFull(desc.uuid()),
             QString::number(descriptorIndex));
}

QString deviceDisplayName(const QBluetoothDeviceInfo &info)
{
    return info.name().trimmed().isEmpty() ? QStringLiteral("N/A") : info.name().trimmed();
}

QString deviceKey(const QBluetoothDeviceInfo &info)
{
    if (!info.deviceUuid().isNull())
        return QStringLiteral("UUID:") + info.deviceUuid().toString(QUuid::WithoutBraces);
    const QString address = info.address().toString();
    if (!address.isEmpty())
        return QStringLiteral("ADDR:") + address;
    return QStringLiteral("NAME:") + deviceDisplayName(info);
}

QString deviceDisplayAddress(const QBluetoothDeviceInfo &info)
{
    const QString address = info.address().toString();
    if (!address.isEmpty())
        return address;
    if (!info.deviceUuid().isNull())
        return info.deviceUuid().toString(QUuid::WithoutBraces);
    return QStringLiteral("UNKNOWN");
}

QString coreConfigToText(QBluetoothDeviceInfo::CoreConfigurations cfg)
{
    QStringList out;
    if (cfg & QBluetoothDeviceInfo::BaseRateCoreConfiguration) out << QStringLiteral("BR/EDR");
    if (cfg & QBluetoothDeviceInfo::LowEnergyCoreConfiguration) out << QStringLiteral("LE");
    if (cfg == QBluetoothDeviceInfo::UnknownCoreConfiguration) out << QStringLiteral("Unknown");
    return out.isEmpty() ? QStringLiteral("None") : out.join(QStringLiteral("|"));
}

QString discoveryMethodsToText(QBluetoothDeviceDiscoveryAgent::DiscoveryMethods methods)
{
    QStringList out;
    if (methods & QBluetoothDeviceDiscoveryAgent::ClassicMethod) out << QStringLiteral("Classic");
    if (methods & QBluetoothDeviceDiscoveryAgent::LowEnergyMethod) out << QStringLiteral("LE");
    return out.isEmpty() ? QStringLiteral("None") : out.join(QStringLiteral("|"));
}

// Keep AD sections ordered by AD type while preserving multiple 0xFF (per Company ID) and 0x16/0x20/0x21 (per Service UUID)
QString adSectionMergeKey(const BleAdSection &sec)
{
    const QString typePrefix = QStringLiteral("%1").arg(sec.type, 2, 16, QLatin1Char('0'));
    if (sec.type == 0xFFu && sec.data.size() >= 2)
        return typePrefix + QLatin1Char(':') + QString::fromLatin1(sec.data.left(2).toHex());
    if (sec.type == 0x16u && sec.data.size() >= 2)
        return typePrefix + QLatin1Char(':') + QString::fromLatin1(sec.data.left(2).toHex());
    if (sec.type == 0x20u && sec.data.size() >= 4)
        return typePrefix + QLatin1Char(':') + QString::fromLatin1(sec.data.left(4).toHex());
    if (sec.type == 0x21u && sec.data.size() >= 16)
        return typePrefix + QLatin1Char(':') + QString::fromLatin1(sec.data.left(16).toHex());
    return typePrefix;
}
} // namespace

BleService::BleService(ExportService *exportService, QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_winrtWatcher(this)
    , m_pairingManager(this)
    , m_linkManager(this)
{
    ensureDiscoveryAgent();
    connect(&m_winrtWatcher, &WinRtBleAdvWatcher::advertisementReceived,
            this, &BleService::onWinRtAdvertisement);

    connect(&m_pairingManager, &WinRtBlePairingManager::bondedAddressesUpdated,
            this, [this](const QStringList &addresses) {
                const QSet<QString> prev = m_bondedAddresses;
                m_bondedAddresses.clear();
                for (const QString &a : addresses)
                    m_bondedAddresses.insert(a.trimmed().toUpper());

                const QString activeNorm = m_activeAddress.trimmed().toUpper();
                if (!activeNorm.isEmpty()) {
                    const bool nowBonded = m_bondedAddresses.contains(activeNorm);
                    if (nowBonded != m_activeBonded) {
                        m_activeBonded = nowBonded;
                        if (!nowBonded)
                            m_activeBondProtection = QStringLiteral("None");
                        emit pairingStateChanged();
                    }
                }
                for (const QString &a : m_bondedAddresses) {
                    if (!prev.contains(a))
                        emit deviceBondChanged(a, true, QStringLiteral("Default"));
                }
                for (const QString &a : prev) {
                    if (!m_bondedAddresses.contains(a))
                        emit deviceBondChanged(a, false, QStringLiteral("None"));
                }
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::bondedDevicesUpdated,
            this, [this](const QVariantList &devices) {
                if (m_bondedDevices != devices) {
                    m_bondedDevices = devices;
                    emit bondedDevicesChanged();
                }
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::pairingStatusChanged,
            this, [this](const QString &address, bool paired, bool /*canPair*/, const QString &protectionLevel) {
                const QString norm = address.trimmed().toUpper();
                if (paired)
                    m_bondedAddresses.insert(norm);
                else
                    m_bondedAddresses.remove(norm);

                if (norm == m_activeAddress.trimmed().toUpper()) {
                    m_activeBonded = paired;
                    m_activeBondProtection = paired ? protectionLevel : QStringLiteral("None");
                    emit pairingStateChanged();
                }
                emit deviceBondChanged(norm, paired, paired ? protectionLevel : QStringLiteral("None"));
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::pairingBusyChanged,
            this, [this](const QString & /*address*/, bool busy, const QString &action) {
                m_pairingBusy = busy;
                m_pairingAction = action;
                emit pairingStateChanged();
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::pairingPromptRequested,
            this, [this](int requestId, const QString &address, const QString &pairingKind, const QString &pin) {
                emit pairingPromptRequested(requestId, address, cachedDeviceName(address), pairingKind, pin);
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::pairingCompleted,
            this, [this](const QString &address, bool ok, const QString &status, const QString &protectionLevel, const QString &message) {
                emit ioEvent(QStringLiteral("Event"), QStringLiteral("SMP"), QStringLiteral("Bond"),
                             ok ? QStringLiteral("OK") : QStringLiteral("ERROR"), message);
                if (!ok)
                    emit errorOccurred(message);
                emit pairingFinished(address, ok, status, message);
                Q_UNUSED(protectionLevel)
                m_pairingManager.refreshBondedAddressesAsync();
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::unpairingCompleted,
            this, [this](const QString &address, bool ok, const QString &status, const QString &message) {
                emit ioEvent(QStringLiteral("Event"), QStringLiteral("SMP"), QStringLiteral("Unbond"),
                             ok ? QStringLiteral("OK") : QStringLiteral("ERROR"), message);
                if (!ok)
                    emit errorOccurred(message);
                emit pairingFinished(address, ok, status, message);
                m_pairingManager.refreshBondedAddressesAsync();
            });

    connect(&m_pairingManager, &WinRtBlePairingManager::pairingLog,
            this, [this](const QString &operation, const QString &status, const QString &message) {
                emit ioEvent(QStringLiteral("Event"), QStringLiteral("SMP"), operation, status, message);
            });

    connect(&m_linkManager, &WinRtBleLinkManager::linkParametersUpdated,
            this, [this](const QString &address, int rawInterval, double intervalMs,
                         int latency, int timeoutMs, bool fromEvent) {
                if (address.compare(m_activeAddress, Qt::CaseInsensitive) != 0)
                    return;
                const bool changed = !m_hasLinkParams
                                     || m_connIntervalRaw != rawInterval
                                     || m_connLatency != latency
                                     || m_supervisionTimeoutMs != timeoutMs;
                m_hasLinkParams = (rawInterval > 0);
                m_connIntervalRaw = rawInterval;
                m_connIntervalMs = intervalMs;
                m_connLatency = latency;
                m_supervisionTimeoutMs = timeoutMs;
                emit linkParamsChanged();
                if (changed || fromEvent) {
                    emit ioEvent(QStringLiteral("Event"), QStringLiteral("LL"),
                                 fromEvent ? QStringLiteral("ConnParamsChanged") : QStringLiteral("ConnParams"),
                                 QStringLiteral("OK"),
                                 QStringLiteral("Interval=%1 ms (%2x1.25ms), Latency=%3, Timeout=%4 ms")
                                     .arg(intervalMs, 0, 'f', 2)
                                     .arg(rawInterval)
                                     .arg(latency)
                                     .arg(timeoutMs));
                }
            });

    connect(&m_linkManager, &WinRtBleLinkManager::phyUpdated,
            this, [this](const QString &address, const QString &txPhy, const QString &rxPhy, bool fromEvent) {
                if (address.compare(m_activeAddress, Qt::CaseInsensitive) != 0)
                    return;
                const bool changed = (m_txPhy != txPhy || m_rxPhy != rxPhy);
                m_txPhy = txPhy;
                m_rxPhy = rxPhy;
                emit linkParamsChanged();
                if (changed || fromEvent) {
                    emit ioEvent(QStringLiteral("Event"), QStringLiteral("LL"),
                                 fromEvent ? QStringLiteral("PhyChanged") : QStringLiteral("PHY"),
                                 QStringLiteral("OK"),
                                 QStringLiteral("TX=%1, RX=%2").arg(txPhy, rxPhy));
                }
            });

    connect(&m_linkManager, &WinRtBleLinkManager::presetRequestCompleted,
            this, [this](const QString &address, bool ok, const QString &preset,
                         const QString &status, const QString &message) {
                if (!address.isEmpty() && address.compare(m_activeAddress, Qt::CaseInsensitive) != 0)
                    return;
                if (ok) {
                    m_preferredConnPreset = preset;
                    m_linkPresetStatus = (preset == QStringLiteral("Default"))
                                             ? QStringLiteral("OS Default")
                                             : QStringLiteral("Active (%1)").arg(status);
                } else {
                    m_linkPresetStatus = status;
                }
                emit linkParamsChanged();
                emit ioEvent(QStringLiteral("Event"), QStringLiteral("LL"), QStringLiteral("ConnPreset"),
                             ok ? QStringLiteral("OK") : QStringLiteral("ERROR"), message);
                if (!ok)
                    emit errorOccurred(message);
            });

    connect(&m_linkManager, &WinRtBleLinkManager::securityInfoUpdated,
            this, [this](const QString &address, bool wasLesc) {
                if (address.compare(m_activeAddress, Qt::CaseInsensitive) != 0)
                    return;
                m_hasSecurityInfo = true;
                m_wasSecureConnectionUsed = wasLesc;
                emit linkParamsChanged();
            });

    connect(&m_linkManager, &WinRtBleLinkManager::adapterCapabilitiesUpdated,
            this, [this](const QVariantMap &caps) {
                m_adapterCapabilities = caps;
                emit linkParamsChanged();
            });

    connect(&m_linkManager, &WinRtBleLinkManager::gattCacheRefreshed,
            this, [this](const QString &address, bool ok, int serviceCount, const QString &message) {
                m_gattCacheRefreshing = false;
                emit linkParamsChanged();
                emit ioEvent(QStringLiteral("Event"), QStringLiteral("GATT"), QStringLiteral("RefreshCache"),
                             ok ? QStringLiteral("OK") : QStringLiteral("ERROR"), message);
                Q_UNUSED(serviceCount)
                if (!ok) {
                    emit errorOccurred(message);
                    return;
                }
                if (address.compare(m_activeAddress, Qt::CaseInsensitive) != 0)
                    return;
                auto *controller = m_controllers.value(m_activeAddress, nullptr);
                if (controller && (controller->state() == QLowEnergyController::ConnectedState
                                   || controller->state() == QLowEnergyController::DiscoveredState)) {
                    clearServicesForAddress(m_activeAddress);
                    emit gattReset();
                    updateConnectState(m_activeAddress, QStringLiteral("Discovering"),
                                       QStringLiteral("GATT cache refreshed, re-discovering services..."));
                    controller->discoverServices();
                }
            });

    m_adapterCapabilities = m_linkManager.adapterCapabilities();

    m_pairingManager.refreshBondedAddressesAsync();

    m_connectTimeoutTimer.setSingleShot(true);
    m_connectTimeoutTimer.setInterval(m_connectTimeoutMs);
    connect(&m_connectTimeoutTimer, &QTimer::timeout, this, &BleService::onConnectTimeout);

    m_reconnectTimer.setSingleShot(true);
    m_reconnectTimer.setInterval(m_reconnectIntervalMs);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &BleService::onReconnectTimer);

    m_winrtScanTimeoutTimer.setSingleShot(true);
    m_winrtScanTimeoutTimer.setInterval(30000);
    connect(&m_winrtScanTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_scanning)
            return;
        m_winrtPulseTimer.stop();
        m_winrtWatcher.stop();
        m_scanning = false;
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanFinished"), QStringLiteral("OK"),
                     QStringLiteral("discovered=%1 (WinRT Active Scan 30s)").arg(m_advCache.size()));
        emit scanStateChanged(false);
    });

    // Periodic 40ms Stop/Start pulse every 2.5s flushes Windows BLE HCI Filter_Duplicates &
    // SCAN_REQ backoff table in dense RF environments (~2x higher SCAN_RSP capture rate)
    m_winrtPulseTimer.setSingleShot(false);
    m_winrtPulseTimer.setInterval(2500);
    connect(&m_winrtPulseTimer, &QTimer::timeout, this, [this]() {
        if (!m_scanning || !m_winrtWatcher.isSupported())
            return;
        m_winrtWatcher.stop();
        QTimer::singleShot(40, this, [this]() {
            if (!m_scanning)
                return;
            m_winrtWatcher.start();
        });
    });
}

BleService::~BleService()
{
    m_connectTimeoutTimer.stop();
    m_reconnectTimer.stop();
    m_winrtPulseTimer.stop();
    m_winrtScanTimeoutTimer.stop();
    m_winrtWatcher.stop();
    m_linkManager.detach();
    if (m_discoveryAgent && m_discoveryAgent->isActive())
        m_discoveryAgent->stop();
}

QString BleService::nowTimestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

void BleService::startScan()
{
    if (m_discoveryAgent && m_discoveryAgent->isActive())
        m_discoveryAgent->stop();
    m_winrtPulseTimer.stop();
    m_winrtScanTimeoutTimer.stop();
    m_winrtWatcher.stop();

    m_discoveredDevices.clear();
    m_advCache.clear();
    m_lastSeenElapsedMs.clear();
    m_scanClock.restart();
    m_pairingManager.refreshBondedAddressesAsync();

    // On Windows MSVC, run ONLY the native WinRT Active BLE Advertisement Watcher.
    // Running QBluetoothDeviceDiscoveryAgent in parallel starves HCI SCAN_REQ/SCAN_RSP cycles
    // (~10x fewer SCAN_RSP packets) and injects stale RSSI=0 Windows paired-device cache entries.
    if (m_winrtWatcher.isSupported()) {
        QString winrtErr;
        if (m_winrtWatcher.start(&winrtErr)) {
            m_scanning = true;
            m_winrtScanTimeoutTimer.start(30000);
            m_winrtPulseTimer.start();
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("WinRTAdvWatcher"),
                         QStringLiteral("OK"), QStringLiteral("Active WinRT scan started (ADV + pulsed SCAN_RSP, 30s timeout)"));
            emit scanStateChanged(true);
            return;
        }
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("WinRTAdvWatcher"),
                     QStringLiteral("INFO"), QStringLiteral("Fallback to Qt discovery (%1)").arg(winrtErr));
    }

    ensureDiscoveryAgent();
    if (!m_discoveryAgent)
        return;

    const auto methods = m_discoveryAgent->supportedDiscoveryMethods();
    if (methods == QBluetoothDeviceDiscoveryAgent::NoMethod) {
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanConfig"),
                     QStringLiteral("ERROR"),
                     QStringLiteral("No Bluetooth discovery method available (use MSVC 2022 WinRT build)."));
        emit errorOccurred(QStringLiteral("Bluetooth adapter unavailable: no discovery method."));
        m_scanning = false;
        emit scanStateChanged(false);
        return;
    }

    emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanConfig"),
                 QStringLiteral("INFO"),
                 QStringLiteral("timeoutMs=%1 supported=%2")
                     .arg(m_discoveryAgent->lowEnergyDiscoveryTimeout())
                     .arg(discoveryMethodsToText(methods)));

    if (methods & QBluetoothDeviceDiscoveryAgent::LowEnergyMethod) {
        m_discoveryAgent->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
    } else {
        m_discoveryAgent->start();
        emit errorOccurred(QStringLiteral("LE-only scan unsupported; falling back to generic scan"));
    }

    m_scanning = true;
    emit scanStateChanged(true);
}

void BleService::stopScan()
{
    m_winrtPulseTimer.stop();
    m_winrtScanTimeoutTimer.stop();
    m_winrtWatcher.stop();
    if (m_discoveryAgent && m_discoveryAgent->isActive())
        m_discoveryAgent->stop();
    if (m_scanning) {
        m_scanning = false;
        emit scanStateChanged(false);
    }
}

void BleService::connectToDevice(const QString &address)
{
    m_winrtPulseTimer.stop();
    m_winrtScanTimeoutTimer.stop();
    m_winrtWatcher.stop();
    if (m_discoveryAgent && m_discoveryAgent->isActive()) {
        m_discoveryAgent->stop();
    }
    if (m_scanning) {
        m_scanning = false;
        emit scanStateChanged(false);
    }

    m_reconnectTimer.stop();
    m_connectTimeoutTimer.stop();
    m_userInitiatedDisconnect = false;

    QString matchKey;
    if (m_discoveredDevices.contains(address)) {
        matchKey = address;
    } else {
        for (auto it = m_discoveredDevices.cbegin(); it != m_discoveredDevices.cend(); ++it) {
            const QBluetoothDeviceInfo &info = it.value();
            if (deviceDisplayAddress(info).compare(address, Qt::CaseInsensitive) == 0
                || info.address().toString().compare(address, Qt::CaseInsensitive) == 0
                || (!info.deviceUuid().isNull()
                    && info.deviceUuid().toString(QUuid::WithoutBraces).compare(address, Qt::CaseInsensitive) == 0)) {
                matchKey = it.key();
                break;
            }
        }
    }

    QBluetoothDeviceInfo info;
    if (!matchKey.isEmpty()) {
        info = m_discoveredDevices.value(matchKey);
    } else {
        // Fallback for devices captured by WinRtBleAdvWatcher before Qt discovery reported them
        const QBluetoothAddress btAddr(address);
        if (btAddr.isNull()) {
            const QString msg = QStringLiteral("Device not found in scan cache: %1").arg(address);
            updateConnectState(address, QStringLiteral("Disconnected"), msg);
            emit errorOccurred(msg);
            return;
        }
        const auto cached = m_advCache.value(address.toUpper());
        QString fallbackName = cached.lastKnownName;
        if (fallbackName.isEmpty() || fallbackName == QStringLiteral("N/A")) {
            const QString bondedName = cachedDeviceName(address);
            if (!bondedName.isEmpty() && bondedName != address)
                fallbackName = bondedName;
        }
        info = QBluetoothDeviceInfo(btAddr,
                                    fallbackName.isEmpty() ? address : fallbackName,
                                    0);
        info.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    }
    const QString canonicalAddress = deviceDisplayAddress(info);

    if (!m_activeAddress.isEmpty() && m_activeAddress != canonicalAddress && m_controllers.contains(m_activeAddress)) {
        auto *prev = m_controllers.take(m_activeAddress);
        clearServicesForAddress(m_activeAddress);
        prev->disconnect(this);
        prev->disconnectFromDevice();
        prev->deleteLater();
    }

    if (m_controllers.contains(canonicalAddress)) {
        auto *existing = m_controllers.take(canonicalAddress);
        clearServicesForAddress(canonicalAddress);
        existing->disconnect(this);
        existing->disconnectFromDevice();
        existing->deleteLater();
    }

    auto *controller = QLowEnergyController::createCentral(info, this);
    m_controllers.insert(canonicalAddress, controller);
    m_activeAddress = canonicalAddress;
    m_activeDeviceName = deviceDisplayName(info);
    m_mtu = 23;
    m_linkManager.detach();
    resetLinkParams();
    m_activeBonded = m_bondedAddresses.contains(canonicalAddress.trimmed().toUpper());
    m_activeBondProtection = m_activeBonded ? QStringLiteral("Default") : QStringLiteral("None");
    emit mtuChanged(m_mtu);
    emit pairingStateChanged();
    m_pairingManager.queryPairingStatus(canonicalAddress, cachedAddressType(canonicalAddress));

    connect(controller, &QLowEnergyController::connected, this, &BleService::onControllerConnected);
    connect(controller, &QLowEnergyController::disconnected, this, &BleService::onControllerDisconnected);
    connect(controller, &QLowEnergyController::errorOccurred, this, &BleService::onControllerError);
    connect(controller, &QLowEnergyController::mtuChanged, this, &BleService::onControllerMtuChanged);
    connect(controller, &QLowEnergyController::serviceDiscovered, this, &BleService::onServiceDiscovered);
    connect(controller, &QLowEnergyController::discoveryFinished, this, &BleService::onServiceDiscoveryFinished);

    emit gattReset();
    updateConnectState(canonicalAddress, QStringLiteral("Connecting"),
                       QStringLiteral("Connecting to %1...").arg(m_activeDeviceName));
    m_connectTimeoutTimer.start(m_connectTimeoutMs);
    controller->connectToDevice();
}

void BleService::reconnectCurrentDevice()
{
    if (m_activeAddress.isEmpty()) {
        emit errorOccurred(QStringLiteral("No active BLE device to reconnect"));
        return;
    }
    m_reconnectAttempts = 0;
    connectToDevice(m_activeAddress);
}

void BleService::disconnectCurrentDevice()
{
    m_userInitiatedDisconnect = true;
    m_connectTimeoutTimer.stop();
    m_reconnectTimer.stop();
    m_reconnectAttempts = 0;

    if (m_activeAddress.isEmpty())
        return;

    // Release WinRT IBluetoothLEDevice6 + PreferredConnectionParametersRequest BEFORE disconnecting
    // so Windows does not keep the underlying ACL link alive.
    m_linkManager.detach();
    resetLinkParams();

    auto *controller = m_controllers.value(m_activeAddress, nullptr);
    if (controller && controller->state() != QLowEnergyController::UnconnectedState)
        controller->disconnectFromDevice();
    else
        updateConnectState(m_activeAddress, QStringLiteral("Disconnected"), QStringLiteral("Disconnected"));
}

void BleService::refreshLinkParams()
{
    if (!m_linkManager.isSupported() || m_activeAddress.isEmpty())
        return;
    m_linkManager.refresh();
}

void BleService::requestConnectionPreset(const QString &preset)
{
    const QString norm = WinRtBleLinkManager::normalizePresetName(preset);
    if (!m_linkManager.isSupported()) {
        emit errorOccurred(QStringLiteral("Connection interval presets require Windows 11 / 10 (v21H2+) WinRT build"));
        return;
    }
    if (m_activeAddress.isEmpty() || m_connectState == QStringLiteral("Disconnected")) {
        emit errorOccurred(QStringLiteral("Connect to a BLE peripheral before changing connection interval"));
        return;
    }
    m_linkPresetStatus = QStringLiteral("Requesting %1...").arg(norm);
    emit linkParamsChanged();
    m_linkManager.requestPreset(norm);
}

void BleService::refreshGattCache()
{
    if (m_gattCacheRefreshing)
        return;
    if (m_activeAddress.isEmpty() || m_connectState == QStringLiteral("Disconnected")) {
        emit errorOccurred(QStringLiteral("Connect to a BLE peripheral before refreshing GATT cache"));
        return;
    }
    m_gattCacheRefreshing = true;
    emit linkParamsChanged();
    if (m_linkManager.isSupported()) {
        m_linkManager.refreshGattCache();
    } else {
        m_gattCacheRefreshing = false;
        emit linkParamsChanged();
        auto *controller = m_controllers.value(m_activeAddress, nullptr);
        if (controller && (controller->state() == QLowEnergyController::ConnectedState
                           || controller->state() == QLowEnergyController::DiscoveredState)) {
            clearServicesForAddress(m_activeAddress);
            emit gattReset();
            updateConnectState(m_activeAddress, QStringLiteral("Discovering"),
                               QStringLiteral("Re-discovering GATT services..."));
            controller->discoverServices();
        }
    }
}

void BleService::resetLinkParams()
{
    const bool hadAny = m_hasLinkParams || m_connIntervalRaw != 0 || !m_txPhy.isEmpty()
                        || !m_rxPhy.isEmpty() || m_preferredConnPreset != QStringLiteral("Default")
                        || m_linkPresetStatus != QStringLiteral("OS Default")
                        || m_hasSecurityInfo || m_gattCacheRefreshing;
    m_hasLinkParams = false;
    m_connIntervalRaw = 0;
    m_connIntervalMs = 0.0;
    m_connLatency = 0;
    m_supervisionTimeoutMs = 0;
    m_txPhy.clear();
    m_rxPhy.clear();
    m_preferredConnPreset = QStringLiteral("Default");
    m_linkPresetStatus = QStringLiteral("OS Default");
    m_hasSecurityInfo = false;
    m_wasSecureConnectionUsed = false;
    m_gattCacheRefreshing = false;
    if (hadAny)
        emit linkParamsChanged();
}

void BleService::readNode(const QString &nodeType, const QString &nodeKey)
{
    if (nodeType == QStringLiteral("Characteristic")) {
        const auto ref = findCharacteristic(nodeKey);
        if (!ref.service || !ref.characteristic.isValid()) {
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Read"),
                         QStringLiteral("ERROR"), QStringLiteral("Characteristic not found"));
            return;
        }
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Read"),
                     QStringLiteral("RUNNING"), GattUuidRegistry::formatUuidShort(ref.characteristic.uuid()));
        ref.service->readCharacteristic(ref.characteristic);
        return;
    }

    if (nodeType == QStringLiteral("Descriptor")) {
        const auto ref = findDescriptor(nodeKey);
        if (!ref.service || !ref.descriptor.isValid()) {
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("Descriptor"), QStringLiteral("DescRead"),
                         QStringLiteral("ERROR"), QStringLiteral("Descriptor not found"));
            return;
        }
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("Descriptor"), QStringLiteral("DescRead"),
                     QStringLiteral("RUNNING"), GattUuidRegistry::formatUuidShort(ref.descriptor.uuid()));
        ref.service->readDescriptor(ref.descriptor);
        return;
    }
}

void BleService::writeNode(const QString &nodeType,
                           const QString &nodeKey,
                           const QString &payload,
                           bool withResponse,
                           const QString &format)
{
    bool ok = true;
    const QByteArray bytes = encodePayload(payload, format, &ok);
    if (!ok) {
        emit ioEvent(QStringLiteral("Event"), nodeType, QStringLiteral("Write"),
                     QStringLiteral("ERROR"), QStringLiteral("Invalid %1 payload").arg(format));
        emit errorOccurred(QStringLiteral("Invalid %1 payload").arg(format));
        return;
    }

    if (nodeType == QStringLiteral("Characteristic")) {
        const auto ref = findCharacteristic(nodeKey);
        if (!ref.service || !ref.characteristic.isValid()) {
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Write"),
                         QStringLiteral("ERROR"), QStringLiteral("Characteristic not found"));
            return;
        }
        const auto mode = withResponse
            ? QLowEnergyService::WriteWithResponse
            : QLowEnergyService::WriteWithoutResponse;
        const QString shortId = GattUuidRegistry::formatUuidShort(ref.characteristic.uuid());
        emit ioEvent(QStringLiteral("TX"), QStringLiteral("Characteristic"),
                     withResponse ? QStringLiteral("WriteReq") : QStringLiteral("WriteCmd"),
                     withResponse ? QStringLiteral("RUNNING") : QStringLiteral("OK"),
                     shortId + QStringLiteral(" <- ") + ProtocolUtils::formatHex(bytes));
        ref.service->writeCharacteristic(ref.characteristic, bytes, mode);
        return;
    }

    if (nodeType == QStringLiteral("Descriptor")) {
        const auto ref = findDescriptor(nodeKey);
        if (!ref.service || !ref.descriptor.isValid()) {
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("Descriptor"), QStringLiteral("DescWrite"),
                         QStringLiteral("ERROR"), QStringLiteral("Descriptor not found"));
            return;
        }
        const QString shortId = GattUuidRegistry::formatUuidShort(ref.descriptor.uuid());
        emit ioEvent(QStringLiteral("TX"), QStringLiteral("Descriptor"), QStringLiteral("DescWrite"),
                     QStringLiteral("RUNNING"), shortId + QStringLiteral(" <- ") + ProtocolUtils::formatHex(bytes));
        ref.service->writeDescriptor(ref.descriptor, bytes);
    }
}

void BleService::subscribeNode(const QString &nodeKey, bool enableIndicate)
{
    const auto ref = findCharacteristic(nodeKey);
    if (!ref.service || !ref.characteristic.isValid()) {
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Subscribe"),
                     QStringLiteral("ERROR"), QStringLiteral("Characteristic not found"));
        return;
    }
    auto cccd = ref.characteristic.clientCharacteristicConfiguration();
    if (!cccd.isValid())
        cccd = ref.characteristic.descriptor(QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
    if (!cccd.isValid()) {
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Subscribe"),
                     QStringLiteral("ERROR"), QStringLiteral("CCCD (0x2902) not found"));
        return;
    }
    const QByteArray value = enableIndicate
        ? QLowEnergyCharacteristic::CCCDEnableIndication
        : QLowEnergyCharacteristic::CCCDEnableNotification;
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Subscribe"),
                 QStringLiteral("RUNNING"),
                 GattUuidRegistry::formatUuidShort(ref.characteristic.uuid())
                     + QStringLiteral(" mode=") + (enableIndicate ? QStringLiteral("Indicate") : QStringLiteral("Notify")));
    ref.service->writeDescriptor(cccd, value);
}

void BleService::unsubscribeNode(const QString &nodeKey)
{
    const auto ref = findCharacteristic(nodeKey);
    if (!ref.service || !ref.characteristic.isValid())
        return;
    auto cccd = ref.characteristic.clientCharacteristicConfiguration();
    if (!cccd.isValid())
        cccd = ref.characteristic.descriptor(QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
    if (!cccd.isValid())
        return;
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("Characteristic"), QStringLiteral("Unsubscribe"),
                 QStringLiteral("RUNNING"), GattUuidRegistry::formatUuidShort(ref.characteristic.uuid()));
    ref.service->writeDescriptor(cccd, QLowEnergyCharacteristic::CCCDDisable);
}

void BleService::setAutoReconnect(bool enabled)
{
    if (m_autoReconnect == enabled) return;
    m_autoReconnect = enabled;
    if (!m_autoReconnect) m_reconnectTimer.stop();
    emit settingsChanged();
}

void BleService::setReconnectIntervalMs(int ms)
{
    const int clamped = qBound(1000, ms, 60000);
    if (m_reconnectIntervalMs == clamped) return;
    m_reconnectIntervalMs = clamped;
    m_reconnectTimer.setInterval(m_reconnectIntervalMs);
    emit settingsChanged();
}

void BleService::setMaxReconnectAttempts(int maxAttempts)
{
    const int clamped = qBound(1, maxAttempts, 50);
    if (m_maxReconnectAttempts == clamped) return;
    m_maxReconnectAttempts = clamped;
    emit settingsChanged();
}

void BleService::setConnectTimeoutMs(int ms)
{
    const int clamped = qBound(3000, ms, 60000);
    if (m_connectTimeoutMs == clamped) return;
    m_connectTimeoutMs = clamped;
    m_connectTimeoutTimer.setInterval(m_connectTimeoutMs);
    emit settingsChanged();
}

QString BleService::pairingStatusText() const
{
    if (m_pairingBusy)
        return m_pairingAction.isEmpty() ? QStringLiteral("Bonding...") : (m_pairingAction + QStringLiteral("..."));
    if (m_activeBonded) {
        if (m_activeBondProtection == QStringLiteral("Encryption + MITM"))
            return QStringLiteral("Bonded (MITM)");
        return QStringLiteral("Bonded");
    }
    return QStringLiteral("Not Bonded");
}

QString BleService::cachedAddressType(const QString &address) const
{
    const auto it = m_advCache.constFind(address.trimmed().toUpper());
    if (it != m_advCache.constEnd())
        return it->addressType;
    return QString();
}

QString BleService::cachedDeviceName(const QString &address) const
{
    const QString norm = address.trimmed().toUpper();
    if (!m_activeAddress.isEmpty() && norm == m_activeAddress.trimmed().toUpper() && !m_activeDeviceName.isEmpty())
        return m_activeDeviceName;
    const auto it = m_advCache.constFind(norm);
    if (it != m_advCache.constEnd() && !it->lastKnownName.isEmpty())
        return it->lastKnownName;
    for (const QVariant &v : m_bondedDevices) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("address")).toString().trimmed().toUpper() == norm) {
            const QString n = m.value(QStringLiteral("name")).toString().trimmed();
            if (!n.isEmpty() && n != QStringLiteral("N/A"))
                return n;
        }
    }
    return address;
}

void BleService::refreshBondedDevices()
{
    m_pairingManager.refreshBondedAddressesAsync();
    if (!m_activeAddress.isEmpty())
        m_pairingManager.queryPairingStatus(m_activeAddress, cachedAddressType(m_activeAddress));
}

void BleService::queryPairingStatus(const QString &address)
{
    const QString target = address.trimmed().isEmpty() ? m_activeAddress : address.trimmed();
    if (target.isEmpty())
        return;
    m_pairingManager.queryPairingStatus(target, cachedAddressType(target));
}

void BleService::pairDevice(const QString &address, const QString &protectionLevel, bool autoAcceptJustWorks)
{
    const QString target = address.trimmed().isEmpty() ? m_activeAddress : address.trimmed();
    if (target.isEmpty()) {
        emit errorOccurred(QStringLiteral("No BLE device selected to bond"));
        return;
    }
    m_pairingManager.pairDevice(target, cachedAddressType(target), protectionLevel, autoAcceptJustWorks);
}

void BleService::unpairDevice(const QString &address)
{
    const QString target = address.trimmed().isEmpty() ? m_activeAddress : address.trimmed();
    if (target.isEmpty()) {
        emit errorOccurred(QStringLiteral("No BLE device selected to unbond"));
        return;
    }
    m_pairingManager.unpairDevice(target, cachedAddressType(target));
}

void BleService::respondToPairingPrompt(int requestId, bool accept, const QString &pin)
{
    m_pairingManager.respondToPairingPrompt(requestId, accept, pin);
}

void BleService::cancelPairingPrompt()
{
    m_pairingManager.cancelPendingPrompt();
}

void BleService::exportScanDevicesAsync(const QString &format,
                                        const QVariantList &devices,
                                        const QString &targetPath)
{
    if (!m_exportService)
        return;

    const QString fmt = format.trimmed().toUpper();
    const QString suffix = (fmt == QStringLiteral("JSON")) ? QStringLiteral("json") : QStringLiteral("csv");
    const QString filePath = ExportService::resolveFilePath(targetPath, QStringLiteral("ble-scan"), suffix);

    m_exportService->writeAsync(filePath, [fmt, devices]() -> QByteArray {
        if (fmt == QStringLiteral("JSON")) {
            QJsonArray arr;
            for (const QVariant &v : devices)
                arr.push_back(QJsonObject::fromVariantMap(v.toMap()));
            return QJsonDocument(arr).toJson(QJsonDocument::Indented);
        }
        QByteArray out;
        out.append("name,address,rssi,connectable,manufacturer,advIntervalMs,updatedAt,services\n");
        for (const QVariant &v : devices) {
            const QVariantMap m = v.toMap();
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("name")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("address")).toString()).toUtf8());
            out.append(',');
            out.append(QByteArray::number(m.value(QStringLiteral("rssi")).toInt()));
            out.append(',');
            out.append(m.value(QStringLiteral("connectable")).toBool() ? "true" : "false");
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("manufacturer")).toString()).toUtf8());
            out.append(',');
            out.append(QByteArray::number(m.value(QStringLiteral("lastSeenMs")).toInt()));
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("updatedAt")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("servicesSummary")).toString()).toUtf8());
            out.append('\n');
        }
        return out;
    }, [this](bool ok, const QString &path, const QString &err) {
        if (ok)
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ExportScan"), QStringLiteral("OK"), path);
        else
            emit errorOccurred(err);
        emit exportFinished(ok, path, err);
    });
}

void BleService::exportSessionLogsAsync(const QString &format,
                                        const QVariantList &logs,
                                        const QString &targetPath)
{
    if (!m_exportService)
        return;

    const QString fmt = format.trimmed().toUpper();
    const QString suffix = (fmt == QStringLiteral("JSON")) ? QStringLiteral("json") : QStringLiteral("csv");
    const QString filePath = ExportService::resolveFilePath(targetPath, QStringLiteral("ble-session-log"), suffix);

    m_exportService->writeAsync(filePath, [fmt, logs]() -> QByteArray {
        if (fmt == QStringLiteral("JSON")) {
            QJsonArray arr;
            for (const QVariant &v : logs)
                arr.push_back(QJsonObject::fromVariantMap(v.toMap()));
            return QJsonDocument(arr).toJson(QJsonDocument::Indented);
        }
        QByteArray out;
        out.append("timestamp,direction,objectType,operation,status,payload\n");
        for (const QVariant &v : logs) {
            const QVariantMap m = v.toMap();
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("timestamp")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("direction")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("objectType")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("operation")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("status")).toString()).toUtf8());
            out.append(',');
            out.append(ProtocolUtils::makeCsvField(m.value(QStringLiteral("payload")).toString()).toUtf8());
            out.append('\n');
        }
        return out;
    }, [this](bool ok, const QString &path, const QString &err) {
        if (ok)
            emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ExportLog"), QStringLiteral("OK"), path);
        else
            emit errorOccurred(err);
        emit exportFinished(ok, path, err);
    });
}

void BleService::clearServicesForAddress(const QString &address)
{
    m_characteristics.clear();
    m_descriptors.clear();
    if (!m_services.contains(address))
        return;
    const auto list = m_services.take(address);
    for (auto *svc : list) {
        if (!svc) continue;
        m_serviceToAddress.remove(svc);
        m_serviceToUuid.remove(svc);
        svc->disconnect(this);
        svc->deleteLater();
    }
}

void BleService::updateConnectState(const QString &address, const QString &state, const QString &message)
{
    m_connectState = state;
    emit connectionStateChanged(address, state, message);
}

void BleService::scheduleReconnectIfEnabled(const QString &reason)
{
    if (!m_autoReconnect || m_userInitiatedDisconnect || m_activeAddress.isEmpty())
        return;
    if (m_reconnectAttempts >= m_maxReconnectAttempts) {
        emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("AutoReconnect"),
                     QStringLiteral("ERROR"), QStringLiteral("Max reconnect attempts (%1) reached").arg(m_maxReconnectAttempts));
        return;
    }
    ++m_reconnectAttempts;
    updateConnectState(m_activeAddress, QStringLiteral("Reconnecting"),
                       QStringLiteral("%1 — retry %2/%3").arg(reason).arg(m_reconnectAttempts).arg(m_maxReconnectAttempts));
    m_reconnectTimer.start(m_reconnectIntervalMs);
}

BleService::CharacteristicRef BleService::findCharacteristic(const QString &nodeKey) const
{
    return m_characteristics.value(nodeKey);
}

BleService::DescriptorRef BleService::findDescriptor(const QString &nodeKey) const
{
    return m_descriptors.value(nodeKey);
}

QString BleService::findCharacteristicKey(QLowEnergyService *service, const QLowEnergyCharacteristic &ch) const
{
    for (auto it = m_characteristics.cbegin(); it != m_characteristics.cend(); ++it) {
        if (it.value().service == service && it.value().characteristic == ch)
            return it.key();
    }
    for (auto it = m_characteristics.cbegin(); it != m_characteristics.cend(); ++it) {
        if (it.value().service == service && it.value().characteristic.uuid() == ch.uuid())
            return it.key();
    }
    return QString();
}

QString BleService::findDescriptorKey(QLowEnergyService *service, const QLowEnergyDescriptor &desc) const
{
    for (auto it = m_descriptors.cbegin(); it != m_descriptors.cend(); ++it) {
        if (it.value().service == service && it.value().descriptor == desc)
            return it.key();
    }
    for (auto it = m_descriptors.cbegin(); it != m_descriptors.cend(); ++it) {
        if (it.value().service == service && it.value().descriptor.uuid() == desc.uuid())
            return it.key();
    }
    return QString();
}

QString BleService::findCharacteristicKeyForCccd(QLowEnergyService *service, const QLowEnergyDescriptor &desc) const
{
    for (auto it = m_descriptors.cbegin(); it != m_descriptors.cend(); ++it) {
        if (it.value().service == service && it.value().descriptor == desc)
            return it.value().characteristicKey;
    }
    return QString();
}

QByteArray BleService::encodePayload(const QString &payload, const QString &format, bool *ok) const
{
    if (ok) *ok = true;
    if (format.compare(QStringLiteral("HEX"), Qt::CaseInsensitive) == 0)
        return ProtocolUtils::parseHexPayload(payload, ok);
    return payload.toUtf8();
}

QString BleService::serviceErrorToText(QLowEnergyService::ServiceError error)
{
    switch (error) {
    case QLowEnergyService::NoError:
        return QStringLiteral("NoError");
    case QLowEnergyService::OperationError:
        return QStringLiteral("OperationError (invalid service state or unsupported operation)");
    case QLowEnergyService::CharacteristicWriteError:
        return QStringLiteral("CharacteristicWriteError (rejected: check pairing/encryption, permissions, or payload length)");
    case QLowEnergyService::DescriptorWriteError:
        return QStringLiteral("DescriptorWriteError (rejected: device likely requires BLE bonding/encryption — click Bond in the header)");
    case QLowEnergyService::CharacteristicReadError:
        return QStringLiteral("CharacteristicReadError (rejected: device may require pairing/encryption or read is not permitted)");
    case QLowEnergyService::DescriptorReadError:
        return QStringLiteral("DescriptorReadError (rejected: check pairing/encryption or descriptor permissions)");
    default:
        return QStringLiteral("ServiceError(%1)").arg(static_cast<int>(error));
    }
}

QString BleService::controllerErrorToText(QLowEnergyController::Error error)
{
    switch (error) {
    case QLowEnergyController::NoError: return QStringLiteral("NoError");
    case QLowEnergyController::UnknownRemoteDeviceError: return QStringLiteral("UnknownRemoteDeviceError");
    case QLowEnergyController::NetworkError: return QStringLiteral("NetworkError");
    case QLowEnergyController::InvalidBluetoothAdapterError: return QStringLiteral("InvalidBluetoothAdapterError");
    case QLowEnergyController::ConnectionError: return QStringLiteral("ConnectionError");
    case QLowEnergyController::RemoteHostClosedError: return QStringLiteral("RemoteHostClosedError");
    case QLowEnergyController::AuthorizationError: return QStringLiteral("AuthorizationError");
    case QLowEnergyController::MissingPermissionsError: return QStringLiteral("MissingPermissionsError");
    default: return QStringLiteral("ControllerError(%1)").arg(static_cast<int>(error));
    }
}

QVariantMap BleService::buildAdvDeviceMap(const QString &address,
                                          const QString &fallbackName,
                                          int rssi,
                                          bool fallbackConnectable,
                                          int advIntervalMs,
                                          const QBluetoothDeviceInfo *qtInfo) const
{
    const QString normAddr = address.toUpper();
    const auto cacheIt = m_advCache.constFind(normAddr);
    const bool hasLiveWinRt = (cacheIt != m_advCache.constEnd() && cacheIt->packetCount > 0);

    // Never let QBluetoothDeviceDiscoveryAgent's cached rssi==0 clobber a real WinRT RSSI (< 0 dBm)
    int effectiveRssi = rssi;
    if (effectiveRssi == 0 && hasLiveWinRt && cacheIt->lastRssi < 0)
        effectiveRssi = cacheIt->lastRssi;

    QMap<QString, BleAdSection> combinedMap;
    if (hasLiveWinRt) {
        combinedMap = cacheIt->mergedSections;
        if (qtInfo) {
            // Fill in any Manufacturer / Service Data from Qt if not yet received via WinRT
            const auto qtSecs = BleAdvParser::sectionsFromDeviceInfo(*qtInfo);
            for (const BleAdSection &qs : qtSecs) {
                if (qs.type == 0xFFu || qs.type == 0x16u) {
                    const QString k = adSectionMergeKey(qs);
                    if (!combinedMap.contains(k))
                        combinedMap.insert(k, qs);
                }
            }
        }
    } else if (qtInfo) {
        const auto qtSecs = BleAdvParser::sectionsFromDeviceInfo(*qtInfo);
        for (const BleAdSection &qs : qtSecs)
            combinedMap.insert(adSectionMergeKey(qs), qs);
    }

    BleParsedAdvPacket parsed;
    if (hasLiveWinRt && !qtInfo && !cacheIt->parsedDirty) {
        // Fast path: raw AD bytes unchanged (RSSI-only update) — skip full AD decode & hex formatting!
        parsed = cacheIt->parsedCache;
    } else {
        QVector<BleAdSection> sections;
        sections.reserve(combinedMap.size());
        for (auto sit = combinedMap.cbegin(); sit != combinedMap.cend(); ++sit)
            sections.push_back(sit.value());

        parsed = BleAdvParser::parseSections(sections);
        if (hasLiveWinRt && !qtInfo) {
            cacheIt->parsedCache = parsed;
            cacheIt->parsedDirty = false;
        }
    }

    QString resolvedName = !parsed.localName.isEmpty() ? parsed.localName : fallbackName;
    if ((resolvedName.isEmpty() || resolvedName == QStringLiteral("N/A")) && hasLiveWinRt && !cacheIt->lastKnownName.isEmpty())
        resolvedName = cacheIt->lastKnownName;
    if (resolvedName.isEmpty())
        resolvedName = QStringLiteral("N/A");

    const bool isConnectable = (hasLiveWinRt && cacheIt->hasConnectable)
                                   ? cacheIt->connectable
                                   : fallbackConnectable;
    const int effectiveInterval = (hasLiveWinRt && cacheIt->lastIntervalMs > 0)
                                      ? cacheIt->lastIntervalMs
                                      : advIntervalMs;

    QString txPowerText = parsed.txPowerText;
    if (txPowerText.isEmpty() && hasLiveWinRt && cacheIt->hasTxPower)
        txPowerText = QStringLiteral("%1 dBm").arg(cacheIt->txPowerDbm);

    const bool isWindowsCachedOnly = (!hasLiveWinRt && effectiveRssi == 0);

    QString advType;
    if (hasLiveWinRt && !cacheIt->advType.isEmpty()) {
        advType = cacheIt->advType;
        if (cacheIt->hasScanResponse && advType != QStringLiteral("SCAN_RSP"))
            advType += QStringLiteral(" + SCAN_RSP");
    } else if (isWindowsCachedOnly) {
        advType = QStringLiteral("Cached (Windows)");
    } else {
        advType = QStringLiteral("LE Adv");
    }

    const QString addressType = (hasLiveWinRt && !cacheIt->addressType.isEmpty())
                                    ? cacheIt->addressType
                                    : (isWindowsCachedOnly ? QStringLiteral("Paired/Cached") : QStringLiteral("LE"));

    QVariantMap device;
    device.insert(QStringLiteral("name"), resolvedName);
    device.insert(QStringLiteral("address"), address);
    device.insert(QStringLiteral("rssi"), effectiveRssi);
    device.insert(QStringLiteral("bonded"), m_bondedAddresses.contains(normAddr));
    device.insert(QStringLiteral("connectable"), isConnectable);
    device.insert(QStringLiteral("lastSeenMs"), effectiveInterval);
    device.insert(QStringLiteral("updatedAt"), nowTimestamp());
    device.insert(QStringLiteral("manufacturer"), parsed.manufacturerSummary);
    device.insert(QStringLiteral("advDataHex"), parsed.advDataPreview);
    device.insert(QStringLiteral("rawAdvHex"), parsed.rawPacketHex);
    device.insert(QStringLiteral("adRecords"), parsed.adRecords);
    device.insert(QStringLiteral("serviceCount"), parsed.serviceCount);
    device.insert(QStringLiteral("servicesSummary"), parsed.servicesSummary);
    device.insert(QStringLiteral("advType"), advType);
    device.insert(QStringLiteral("addressType"), addressType);
    device.insert(QStringLiteral("txPower"), txPowerText);
    device.insert(QStringLiteral("flagsText"), parsed.flagsText);
    device.insert(QStringLiteral("isIBeacon"), parsed.isIBeacon);
    device.insert(QStringLiteral("packetCount"),
                  hasLiveWinRt ? cacheIt->packetCount : (isWindowsCachedOnly ? 0 : 1));
    return device;
}

QVariantMap BleService::toDeviceMap(const QBluetoothDeviceInfo &info, int advIntervalMs) const
{
    return buildAdvDeviceMap(deviceDisplayAddress(info),
                             deviceDisplayName(info),
                             info.rssi(),
                             maybeLeDevice(info),
                             advIntervalMs,
                             &info);
}

void BleService::onWinRtAdvertisement(const WinRtBleAdvPacket &pkt)
{
    if (!m_scanning || pkt.address.isEmpty())
        return;

    const QString normAddr = pkt.address.toUpper();
    if (!m_advCache.contains(normAddr) && m_advCache.size() >= 2048)
        return;
    const qint64 nowMs = m_scanClock.isValid() ? m_scanClock.elapsed() : 0;

    CachedAdvState &st = m_advCache[normAddr];
    if (st.lastSeenMs >= 0) {
        const int delta = static_cast<int>(qMax<qint64>(0, nowMs - st.lastSeenMs));
        if (delta > 0)
            st.lastIntervalMs = delta;
    }
    st.lastSeenMs = nowMs;
    st.lastRssi = pkt.rssi;
    st.packetCount += qMax(1, pkt.coalescedCount);

    if (pkt.advType == QStringLiteral("SCAN_RSP")) {
        st.hasScanResponse = true;
        if (st.advType.isEmpty())
            st.advType = pkt.advType;
    } else if (!pkt.advType.isEmpty()) {
        st.advType = pkt.advType;
    }

    if (!pkt.addressType.isEmpty())
        st.addressType = pkt.addressType;
    if (pkt.hasConnectableFlag) {
        st.connectable = pkt.connectable;
        st.hasConnectable = true;
    }
    if (pkt.hasTxPower) {
        st.hasTxPower = true;
        st.txPowerDbm = pkt.txPowerDbm;
    }

    if (!pkt.localName.isEmpty())
        st.lastKnownName = pkt.localName;

    const bool isScanRsp = (pkt.advType == QStringLiteral("SCAN_RSP"));
    for (BleAdSection sec : pkt.sections) {
        sec.fromScanResponse = isScanRsp;
        const QString mergeKey = adSectionMergeKey(sec);
        const auto existingIt = st.mergedSections.constFind(mergeKey);
        if (existingIt == st.mergedSections.constEnd()
            || existingIt->type != sec.type
            || existingIt->fromScanResponse != sec.fromScanResponse
            || existingIt->data != sec.data) {
            st.mergedSections.insert(mergeKey, sec);
            st.parsedDirty = true;
        }
        if (sec.type == 0x09u || (sec.type == 0x08u && st.lastKnownName.isEmpty())) {
            const QString nm = QString::fromUtf8(sec.data).trimmed();
            if (!nm.isEmpty())
                st.lastKnownName = nm;
        }
    }

    emit deviceDiscovered(QVariant(buildAdvDeviceMap(pkt.address,
                                                     st.lastKnownName,
                                                     pkt.rssi,
                                                     st.hasConnectable ? st.connectable : true,
                                                     st.lastIntervalMs,
                                                     nullptr)));
}

void BleService::ensureDiscoveryAgent()
{
    if (m_discoveryAgent)
        return;
    m_discoveryAgent = new QBluetoothDeviceDiscoveryAgent(this);
    m_discoveryAgent->setLowEnergyDiscoveryTimeout(20000);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this, &BleService::onDeviceDiscovered);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::deviceUpdated, this, &BleService::onDeviceUpdated);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::finished, this, &BleService::onDiscoveryFinished);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this, &BleService::onDiscoveryError);
}

void BleService::onDeviceDiscovered(const QBluetoothDeviceInfo &info)
{
    const QString key = deviceKey(info);
    const qint64 nowMs = m_scanClock.isValid() ? m_scanClock.elapsed() : 0;
    const int intervalMs = m_lastSeenElapsedMs.contains(key)
        ? static_cast<int>(qMax<qint64>(0, nowMs - m_lastSeenElapsedMs.value(key))) : 0;
    m_lastSeenElapsedMs.insert(key, nowMs);
    m_discoveredDevices.insert(key, info);

    emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanDevice"), QStringLiteral("OK"),
                 QStringLiteral("name=%1 addr=%2 rssi=%3 cfg=%4")
                     .arg(deviceDisplayName(info), deviceDisplayAddress(info))
                     .arg(info.rssi())
                     .arg(coreConfigToText(info.coreConfigurations())));
    emit deviceDiscovered(QVariant(toDeviceMap(info, intervalMs)));
}

void BleService::onDeviceUpdated(const QBluetoothDeviceInfo &info, QBluetoothDeviceInfo::Fields updatedFields)
{
    const QString key = deviceKey(info);
    const qint64 nowMs = m_scanClock.isValid() ? m_scanClock.elapsed() : 0;
    const int intervalMs = m_lastSeenElapsedMs.contains(key)
        ? static_cast<int>(qMax<qint64>(0, nowMs - m_lastSeenElapsedMs.value(key))) : 0;
    m_lastSeenElapsedMs.insert(key, nowMs);
    m_discoveredDevices.insert(key, info);

    emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanUpdate"), QStringLiteral("INFO"),
                 QStringLiteral("name=%1 addr=%2 rssi=%3 fields=0x%4")
                     .arg(deviceDisplayName(info), deviceDisplayAddress(info))
                     .arg(info.rssi())
                     .arg(static_cast<quint32>(updatedFields), 0, 16));
    emit deviceDiscovered(QVariant(toDeviceMap(info, intervalMs)));
}

void BleService::onDiscoveryFinished()
{
    m_winrtWatcher.stop();
    m_scanning = false;
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanFinished"), QStringLiteral("OK"),
                 QStringLiteral("discovered=%1").arg(qMax(m_discoveredDevices.size(), m_advCache.size())));
    emit scanStateChanged(false);
}

void BleService::onDiscoveryError(QBluetoothDeviceDiscoveryAgent::Error error)
{
    m_scanning = false;
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("ScanError"), QStringLiteral("ERROR"),
                 QStringLiteral("code=%1").arg(static_cast<int>(error)));
    emit scanStateChanged(false);
    if (m_discoveryAgent)
        emit errorOccurred(m_discoveryAgent->errorString());
}

void BleService::onControllerConnected()
{
    auto *controller = qobject_cast<QLowEnergyController*>(sender());
    if (!controller) return;

    m_connectTimeoutTimer.stop();
    m_reconnectTimer.stop();
    m_reconnectAttempts = 0;

    const int currentMtu = controller->mtu();
    if (currentMtu > 0 && currentMtu != m_mtu) {
        m_mtu = currentMtu;
        emit mtuChanged(m_mtu);
    }

    const QString connAddr = controller->remoteAddress().toString();
    m_pairingManager.queryPairingStatus(connAddr, cachedAddressType(connAddr));
    m_linkManager.attach(connAddr, cachedAddressType(connAddr));
    updateConnectState(connAddr, QStringLiteral("Discovering"),
                       QStringLiteral("Connected (MTU=%1), discovering services...").arg(m_mtu));
    controller->discoverServices();
}

void BleService::onControllerDisconnected()
{
    auto *controller = qobject_cast<QLowEnergyController*>(sender());
    if (!controller) return;

    m_connectTimeoutTimer.stop();
    m_linkManager.detach();
    resetLinkParams();
    const QString address = controller->remoteAddress().toString();
    clearServicesForAddress(address);
    emit gattReset();
    updateConnectState(address, QStringLiteral("Disconnected"),
                       m_userInitiatedDisconnect ? QStringLiteral("Disconnected by user")
                                                 : QStringLiteral("Remote device disconnected"));
    if (!m_userInitiatedDisconnect)
        scheduleReconnectIfEnabled(QStringLiteral("Link lost"));
}

void BleService::onControllerError(QLowEnergyController::Error error)
{
    auto *controller = qobject_cast<QLowEnergyController*>(sender());
    if (!controller) return;

    m_connectTimeoutTimer.stop();
    const QString address = controller->remoteAddress().toString();
    const QString detail = QStringLiteral("%1: %2").arg(controllerErrorToText(error), controller->errorString());
    updateConnectState(address, QStringLiteral("Error"), detail);
    emit errorOccurred(detail);
    if (!m_userInitiatedDisconnect && error != QLowEnergyController::NoError)
        scheduleReconnectIfEnabled(controllerErrorToText(error));
}

void BleService::onControllerMtuChanged(int mtu)
{
    if (mtu <= 0 || mtu == m_mtu) return;
    m_mtu = mtu;
    emit mtuChanged(m_mtu);
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("BLE"), QStringLiteral("MTU"),
                 QStringLiteral("OK"), QStringLiteral("ATT MTU updated to %1 bytes").arg(m_mtu));
}

void BleService::onServiceDiscovered(const QBluetoothUuid &serviceUuid)
{
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("Service"), QStringLiteral("Discover"), QStringLiteral("INFO"),
                 QStringLiteral("%1 (%2)").arg(GattUuidRegistry::serviceName(serviceUuid),
                                               GattUuidRegistry::formatUuidShort(serviceUuid)));
}

void BleService::onServiceDiscoveryFinished()
{
    auto *controller = qobject_cast<QLowEnergyController*>(sender());
    if (!controller) return;

    const QString address = controller->remoteAddress().toString();
    clearServicesForAddress(address);

    const auto serviceUuids = controller->services();
    for (const auto &serviceUuid : serviceUuids) {
        auto *service = controller->createServiceObject(serviceUuid, this);
        if (!service) continue;

        const QString fullSvcUuid = GattUuidRegistry::formatUuidFull(serviceUuid);
        m_services[address].append(service);
        m_serviceToAddress.insert(service, address);
        m_serviceToUuid.insert(service, fullSvcUuid);

        connect(service, &QLowEnergyService::stateChanged, this, &BleService::onServiceStateChanged);
        connect(service, &QLowEnergyService::errorOccurred, this, &BleService::onServiceError);
        connect(service, &QLowEnergyService::characteristicRead, this, &BleService::onCharacteristicRead);
        connect(service, &QLowEnergyService::characteristicWritten, this, &BleService::onCharacteristicWritten);
        connect(service, &QLowEnergyService::characteristicChanged, this, &BleService::onCharacteristicChanged);
        connect(service, &QLowEnergyService::descriptorRead, this, &BleService::onDescriptorRead);
        connect(service, &QLowEnergyService::descriptorWritten, this, &BleService::onDescriptorWritten);

        QVariantMap serviceNode;
        serviceNode.insert(QStringLiteral("level"), 0);
        serviceNode.insert(QStringLiteral("nodeType"), QStringLiteral("Service"));
        serviceNode.insert(QStringLiteral("title"), GattUuidRegistry::serviceName(serviceUuid, service->serviceName()));
        serviceNode.insert(QStringLiteral("uuid"), fullSvcUuid);
        serviceNode.insert(QStringLiteral("displayUuid"), GattUuidRegistry::formatUuidShort(serviceUuid));
        serviceNode.insert(QStringLiteral("fullUuid"), fullSvcUuid);
        serviceNode.insert(QStringLiteral("properties"), QStringLiteral(""));
        serviceNode.insert(QStringLiteral("parentServiceUuid"), QStringLiteral(""));
        serviceNode.insert(QStringLiteral("parentCharacteristicUuid"), QStringLiteral(""));
        serviceNode.insert(QStringLiteral("sortHandle"), -1);
        emit gattNodeDiscovered(QVariant(serviceNode));

        service->discoverDetails();
    }

    updateConnectState(address, QStringLiteral("Ready"),
                       QStringLiteral("Discovered %1 GATT service(s)").arg(serviceUuids.size()));
}

void BleService::onServiceStateChanged(QLowEnergyService::ServiceState state)
{
    if (state != QLowEnergyService::RemoteServiceDiscovered)
        return;

    auto *service = qobject_cast<QLowEnergyService*>(sender());
    if (!service) return;

    const QString serviceUuid = m_serviceToUuid.value(service, GattUuidRegistry::formatUuidFull(service->serviceUuid()));
    const auto characteristics = service->characteristics();
    for (int chIndex = 0; chIndex < characteristics.size(); ++chIndex) {
        const auto &ch = characteristics.at(chIndex);
        const QString characteristicKey = characteristicNodeKey(serviceUuid, ch, chIndex);

        m_characteristics.insert(characteristicKey, CharacteristicRef{ service, ch, serviceUuid });

        QVariantMap chNode;
        chNode.insert(QStringLiteral("level"), 1);
        chNode.insert(QStringLiteral("nodeType"), QStringLiteral("Characteristic"));
        chNode.insert(QStringLiteral("title"), GattUuidRegistry::characteristicName(ch.uuid(), ch.name()));
        chNode.insert(QStringLiteral("uuid"), characteristicKey);
        chNode.insert(QStringLiteral("displayUuid"), GattUuidRegistry::formatUuidShort(ch.uuid()));
        chNode.insert(QStringLiteral("fullUuid"), GattUuidRegistry::formatUuidFull(ch.uuid()));
        chNode.insert(QStringLiteral("properties"), propertiesToText(ch.properties()));
        chNode.insert(QStringLiteral("parentServiceUuid"), serviceUuid);
        chNode.insert(QStringLiteral("parentCharacteristicUuid"), QStringLiteral(""));
        chNode.insert(QStringLiteral("sortHandle"), (chIndex + 1) * 1000);
        emit gattNodeDiscovered(QVariant(chNode));

        const auto descriptors = ch.descriptors();
        for (int descIndex = 0; descIndex < descriptors.size(); ++descIndex) {
            const auto &desc = descriptors.at(descIndex);
            const QString descriptorKey = descriptorNodeKey(characteristicKey, desc, descIndex);

            m_descriptors.insert(descriptorKey, DescriptorRef{ service, desc, characteristicKey });

            QVariantMap descNode;
            descNode.insert(QStringLiteral("level"), 2);
            descNode.insert(QStringLiteral("nodeType"), QStringLiteral("Descriptor"));
            descNode.insert(QStringLiteral("title"), GattUuidRegistry::descriptorName(desc.uuid(), desc.name()));
            descNode.insert(QStringLiteral("uuid"), descriptorKey);
            descNode.insert(QStringLiteral("displayUuid"), GattUuidRegistry::formatUuidShort(desc.uuid()));
            descNode.insert(QStringLiteral("fullUuid"), GattUuidRegistry::formatUuidFull(desc.uuid()));
            descNode.insert(QStringLiteral("properties"), descriptorPropertiesToText(desc));
            descNode.insert(QStringLiteral("parentServiceUuid"), serviceUuid);
            descNode.insert(QStringLiteral("parentCharacteristicUuid"), characteristicKey);
            descNode.insert(QStringLiteral("sortHandle"), (chIndex + 1) * 1000 + (descIndex + 1));
            emit gattNodeDiscovered(QVariant(descNode));
        }
    }
}

void BleService::onServiceError(QLowEnergyService::ServiceError error)
{
    if (error == QLowEnergyService::NoError) return;
    auto *service = qobject_cast<QLowEnergyService*>(sender());
    const QString svcName = service
        ? GattUuidRegistry::serviceName(service->serviceUuid(), service->serviceName())
        : QStringLiteral("Service");
    const QString msg = QStringLiteral("%1: %2").arg(svcName, serviceErrorToText(error));
    emit ioEvent(QStringLiteral("Event"), QStringLiteral("GATT"), QStringLiteral("ServiceError"), QStringLiteral("ERROR"), msg);
    emit errorOccurred(msg);
}

void BleService::onCharacteristicRead(const QLowEnergyCharacteristic &ch, const QByteArray &value)
{
    auto *service = qobject_cast<QLowEnergyService*>(sender());
    const QString nodeKey = findCharacteristicKey(service, ch);
    const QString shortId = GattUuidRegistry::formatUuidShort(ch.uuid());
    const QString hex = ProtocolUtils::formatHex(value);
    emit nodeValueUpdated(nodeKey, shortId, hex, ProtocolUtils::formatAscii(value), nowTimestamp());
    emit ioEvent(QStringLiteral("RX"), QStringLiteral("Characteristic"), QStringLiteral("Read"), QStringLiteral("OK"),
                 shortId + QStringLiteral(" -> ") + hex);
}

void BleService::onCharacteristicWritten(const QLowEnergyCharacteristic &ch, const QByteArray &value)
{
    emit ioEvent(QStringLiteral("TX"), QStringLiteral("Characteristic"), QStringLiteral("Write"), QStringLiteral("OK"),
                 GattUuidRegistry::formatUuidShort(ch.uuid()) + QStringLiteral(" <- ") + ProtocolUtils::formatHex(value));
}

void BleService::onCharacteristicChanged(const QLowEnergyCharacteristic &ch, const QByteArray &value)
{
    auto *service = qobject_cast<QLowEnergyService*>(sender());
    const QString nodeKey = findCharacteristicKey(service, ch);
    const QString shortId = GattUuidRegistry::formatUuidShort(ch.uuid());
    const QString hex = ProtocolUtils::formatHex(value);
    emit nodeValueUpdated(nodeKey, shortId, hex, ProtocolUtils::formatAscii(value), nowTimestamp());
    emit ioEvent(QStringLiteral("RX"), QStringLiteral("Characteristic"), QStringLiteral("Notify"), QStringLiteral("OK"),
                 shortId + QStringLiteral(" -> ") + hex);
}

void BleService::onDescriptorRead(const QLowEnergyDescriptor &desc, const QByteArray &value)
{
    auto *service = qobject_cast<QLowEnergyService*>(sender());
    const QString nodeKey = findDescriptorKey(service, desc);
    const QString shortId = GattUuidRegistry::formatUuidShort(desc.uuid());
    const QString hex = ProtocolUtils::formatHex(value);
    emit nodeValueUpdated(nodeKey, shortId, hex, ProtocolUtils::formatAscii(value), nowTimestamp());
    emit ioEvent(QStringLiteral("RX"), QStringLiteral("Descriptor"), QStringLiteral("DescRead"), QStringLiteral("OK"),
                 shortId + QStringLiteral(" -> ") + hex);
}

void BleService::onDescriptorWritten(const QLowEnergyDescriptor &desc, const QByteArray &value)
{
    auto *service = qobject_cast<QLowEnergyService*>(sender());
    const QString shortId = GattUuidRegistry::formatUuidShort(desc.uuid());
    const QString hex = ProtocolUtils::formatHex(value);
    const QString descKey = findDescriptorKey(service, desc);
    if (!descKey.isEmpty())
        emit nodeValueUpdated(descKey, shortId, hex, ProtocolUtils::formatAscii(value), nowTimestamp());

    bool ok = false;
    if (desc.uuid().toUInt16(&ok) == 0x2902 && ok) {
        const QString charKey = findCharacteristicKeyForCccd(service, desc);
        if (!charKey.isEmpty()) {
            QString mode;
            if (value == QByteArray::fromHex("0100")) mode = QStringLiteral("Notify");
            else if (value == QByteArray::fromHex("0200")) mode = QStringLiteral("Indicate");
            emit subscriptionChanged(charKey, mode);
        }
    }
    emit ioEvent(QStringLiteral("TX"), QStringLiteral("Descriptor"), QStringLiteral("DescWrite"), QStringLiteral("OK"),
                 shortId + QStringLiteral(" <- ") + hex);
}

void BleService::onConnectTimeout()
{
    if (m_activeAddress.isEmpty()) return;
    auto *controller = m_controllers.value(m_activeAddress, nullptr);
    if (controller && controller->state() != QLowEnergyController::ConnectedState
        && controller->state() != QLowEnergyController::DiscoveredState) {
        controller->disconnectFromDevice();
        updateConnectState(m_activeAddress, QStringLiteral("Timeout"),
                           QStringLiteral("Timed out after %1 ms").arg(m_connectTimeoutMs));
        emit errorOccurred(QStringLiteral("Connection timed out"));
        scheduleReconnectIfEnabled(QStringLiteral("Timeout"));
    }
}

void BleService::onReconnectTimer()
{
    if (m_autoReconnect && !m_userInitiatedDisconnect && !m_activeAddress.isEmpty())
        connectToDevice(m_activeAddress);
}
