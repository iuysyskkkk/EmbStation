#include "BleViewModel.h"
#include "core/ClipboardHelper.h"
#include "core/ProtocolUtils.h"

BleViewModel::BleViewModel(ExportService *exportService,
                           ClipboardHelper *clipboard,
                           QObject *parent)
    : QObject(parent)
    , m_service(new BleService(exportService, this))
    , m_clipboard(clipboard)
{
    connect(m_service, &BleService::scanStateChanged, this, &BleViewModel::scanStateChanged);
    connect(m_service, &BleService::deviceDiscovered, this, &BleViewModel::deviceDiscovered);
    connect(m_service, &BleService::connectionStateChanged,
            this, [this](const QString &address, const QString &state, const QString &message) {
                emit connectionStateChanged(address, state, message);
                emit statePropsChanged();
            });
    connect(m_service, &BleService::mtuChanged, this, &BleViewModel::mtuChanged);
    connect(m_service, &BleService::gattReset, this, &BleViewModel::gattReset);
    connect(m_service, &BleService::gattNodeDiscovered, this, &BleViewModel::gattNodeDiscovered);
    connect(m_service, &BleService::nodeValueUpdated, this, &BleViewModel::nodeValueUpdated);
    connect(m_service, &BleService::subscriptionChanged, this, &BleViewModel::subscriptionChanged);
    connect(m_service, &BleService::ioEvent, this, &BleViewModel::ioEvent);
    connect(m_service, &BleService::errorOccurred, this, &BleViewModel::errorOccurred);
    connect(m_service, &BleService::settingsChanged, this, &BleViewModel::settingsChanged);
    connect(m_service, &BleService::exportFinished, this, &BleViewModel::exportFinished);
    connect(m_service, &BleService::pairingStateChanged, this, &BleViewModel::pairingStateChanged);
    connect(m_service, &BleService::bondedDevicesChanged, this, &BleViewModel::bondedDevicesChanged);
    connect(m_service, &BleService::deviceBondChanged, this, &BleViewModel::deviceBondChanged);
    connect(m_service, &BleService::pairingPromptRequested, this, &BleViewModel::pairingPromptRequested);
    connect(m_service, &BleService::pairingFinished, this, &BleViewModel::pairingFinished);
    connect(m_service, &BleService::linkParamsChanged, this, &BleViewModel::linkParamsChanged);
}

void BleViewModel::startScan() { m_service->startScan(); }
void BleViewModel::stopScan() { m_service->stopScan(); }
void BleViewModel::connectToDevice(const QString &address) { m_service->connectToDevice(address); }
void BleViewModel::reconnectCurrentDevice() { m_service->reconnectCurrentDevice(); }
void BleViewModel::disconnectCurrentDevice() { m_service->disconnectCurrentDevice(); }

void BleViewModel::readNode(const QString &nodeType, const QString &nodeKey)
{
    m_service->readNode(nodeType, nodeKey);
}

void BleViewModel::writeNode(const QString &nodeType,
                             const QString &nodeKey,
                             const QString &payload,
                             bool withResponse,
                             const QString &format)
{
    m_service->writeNode(nodeType, nodeKey, payload, withResponse, format);
}

void BleViewModel::subscribeNode(const QString &nodeKey, bool enableIndicate)
{
    m_service->subscribeNode(nodeKey, enableIndicate);
}

void BleViewModel::unsubscribeNode(const QString &nodeKey) { m_service->unsubscribeNode(nodeKey); }
void BleViewModel::setAutoReconnect(bool enabled) { m_service->setAutoReconnect(enabled); }
void BleViewModel::setReconnectIntervalMs(int ms) { m_service->setReconnectIntervalMs(ms); }
void BleViewModel::setMaxReconnectAttempts(int maxAttempts) { m_service->setMaxReconnectAttempts(maxAttempts); }
void BleViewModel::setConnectTimeoutMs(int ms) { m_service->setConnectTimeoutMs(ms); }
void BleViewModel::refreshBondedDevices() { m_service->refreshBondedDevices(); }
void BleViewModel::queryPairingStatus(const QString &address) { m_service->queryPairingStatus(address); }
void BleViewModel::pairDevice(const QString &address, const QString &protectionLevel, bool autoAcceptJustWorks)
{
    m_service->pairDevice(address, protectionLevel, autoAcceptJustWorks);
}
void BleViewModel::unpairDevice(const QString &address) { m_service->unpairDevice(address); }
void BleViewModel::respondToPairingPrompt(int requestId, bool accept, const QString &pin)
{
    m_service->respondToPairingPrompt(requestId, accept, pin);
}
void BleViewModel::cancelPairingPrompt() { m_service->cancelPairingPrompt(); }
void BleViewModel::refreshLinkParams() { m_service->refreshLinkParams(); }
void BleViewModel::requestConnectionPreset(const QString &preset) { m_service->requestConnectionPreset(preset); }
void BleViewModel::refreshGattCache() { m_service->refreshGattCache(); }

void BleViewModel::exportScanDevicesAsync(const QString &format,
                                          const QVariantList &devices,
                                          const QString &targetPath)
{
    m_service->exportScanDevicesAsync(format, devices, targetPath);
}

void BleViewModel::exportSessionLogsAsync(const QString &format,
                                          const QVariantList &logs,
                                          const QString &targetPath)
{
    m_service->exportSessionLogsAsync(format, logs, targetPath);
}

bool BleViewModel::validateHex(const QString &text) const
{
    bool ok = true;
    ProtocolUtils::parseHexPayload(text, &ok);
    return ok;
}

int BleViewModel::payloadByteCount(const QString &text, const QString &format) const
{
    if (format.compare(QStringLiteral("HEX"), Qt::CaseInsensitive) == 0) {
        bool ok = true;
        const QByteArray b = ProtocolUtils::parseHexPayload(text, &ok);
        return ok ? b.size() : -1;
    }
    return text.toUtf8().size();
}

void BleViewModel::copyToClipboard(const QString &text) const
{
    if (m_clipboard)
        m_clipboard->copyText(text);
}
