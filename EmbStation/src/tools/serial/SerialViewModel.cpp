#include "SerialViewModel.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"
#include "core/ProtocolUtils.h"
#include "core/WindowAppearanceHelper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRegularExpression>
#include <QSerialPortInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

namespace {
QString nowTimestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}
} // namespace

SerialViewModel::SerialViewModel(ExportService *exportService,
                                 ClipboardHelper *clipboard,
                                 QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
{
    qRegisterMetaType<SerialLogEntry>("SerialLogEntry");
    qRegisterMetaType<QVector<SerialLogEntry>>("QVector<SerialLogEntry>");

    m_worker = new SerialWorker();
    m_worker->moveToThread(&m_workerThread);

    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &SerialWorker::portOpened, this, &SerialViewModel::onWorkerOpened, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::portClosed, this, &SerialViewModel::onWorkerClosed, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::portError, this, &SerialViewModel::onWorkerError, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::entriesReady, this, &SerialViewModel::onWorkerEntriesReady, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::captureStateChanged, this, &SerialViewModel::onWorkerCaptureChanged, Qt::QueuedConnection);

    m_workerThread.start();

    m_rttDllPath = JLinkRttTelemetrySource::detectJLinkDllPath();
    connect(&m_rttSource, &ITelemetrySource::connectedChanged, this, &SerialViewModel::onRttConnectedChanged);
    connect(&m_rttSource, &ITelemetrySource::bytesReceived, this, &SerialViewModel::onRttBytesReceived);
    connect(&m_rttSource, &ITelemetrySource::errorOccurred, this, &SerialViewModel::onRttError);
    connect(&m_rttSource, &JLinkRttTelemetrySource::infoMessage, this, &SerialViewModel::onRttInfo);

    m_rttFlushTimer.setSingleShot(true);
    connect(&m_rttFlushTimer, &QTimer::timeout, this, &SerialViewModel::onRttFlushTick);

    m_rttBatchTimer.setSingleShot(true);
    connect(&m_rttBatchTimer, &QTimer::timeout, this, &SerialViewModel::onRttBatchFlush);

    m_sessionStore.load();

    m_rateTimer.setInterval(1000);
    connect(&m_rateTimer, &QTimer::timeout, this, &SerialViewModel::onRateTick);
    m_rateTimer.start();

    m_hotplugTimer.setInterval(2000);
    connect(&m_hotplugTimer, &QTimer::timeout, this, &SerialViewModel::onHotplugTick);
    connect(this, &SerialViewModel::connectedChanged, this, &SerialViewModel::updateHotplugInterval);
    connect(this, &SerialViewModel::connectionStateChanged, this, &SerialViewModel::updateHotplugInterval);
    QTimer::singleShot(0, this, [this]() {
        if (auto *helper = WindowAppearanceHelper::activeInstance()) {
            connect(helper, &WindowAppearanceHelper::deviceTopologyChanged,
                    this, &SerialViewModel::onHotplugTick);
        }
        updateHotplugInterval();
    });

    m_reconnectDelayTimer.setSingleShot(true);
    connect(&m_reconnectDelayTimer, &QTimer::timeout, this, &SerialViewModel::onReconnectDelayTimeout);

    loadAutoSaveSettings();
    refreshPortsAsync(false);
}

SerialViewModel::~SerialViewModel()
{
    m_rateTimer.stop();
    m_hotplugTimer.stop();
    m_reconnectDelayTimer.stop();
    m_rttFlushTimer.stop();
    m_rttBatchTimer.stop();
    stopAutoSaveSession();
    if (m_rttCaptureFile.isOpen())
        m_rttCaptureFile.close();
    m_rttSource.close();
    if (m_workerThread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "stopCapture", Qt::BlockingQueuedConnection);
        QMetaObject::invokeMethod(m_worker, "closePort", Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait(3000);
    }
}

void SerialViewModel::refreshPorts()
{
    QStringList nextPorts;
    QStringList nextDisplay;
    QHash<QString, QString> nextHints;
    QHash<QString, QString> nextDescriptions;

    const auto ports = DeviceDiscovery::enumerateSerialPorts();
    nextPorts.reserve(ports.size());
    nextDisplay.reserve(ports.size());

    for (const auto &portInfo : ports) {
        nextPorts << portInfo.portName;
        nextHints.insert(portInfo.portName, portInfo.description + QStringLiteral(" ") + portInfo.manufacturer);
        nextDisplay << portInfo.displayName;

        QString desc = portInfo.description.trimmed();
        const QString mfg = portInfo.manufacturer.trimmed();
        if (desc.isEmpty()) {
            desc = mfg;
        } else if (!mfg.isEmpty()
                   && !desc.contains(mfg, Qt::CaseInsensitive)
                   && mfg.compare(QStringLiteral("Microsoft"), Qt::CaseInsensitive) != 0
                   && !mfg.startsWith(QLatin1Char('('))) {
            desc += QStringLiteral(" (%1)").arg(mfg);
        }
        nextDescriptions.insert(portInfo.portName.toUpper(), desc);
    }

    applyEnumeratedPorts(nextPorts, nextDisplay, nextHints, nextDescriptions, false);
}

void SerialViewModel::refreshPortsAsync(bool triggerHotplugChecks)
{
    if (m_portScanRunning.exchange(true))
        return;

    // Run on reusable global QThreadPool instead of spawning/destroying OS threads per poll,
    // and dispatch completion via QCoreApplication so QPointer is only dereferenced on the GUI thread.
    QPointer<SerialViewModel> guard(this);
    QThreadPool::globalInstance()->start([guard, triggerHotplugChecks]() {
        QStringList nextPorts;
        QStringList nextDisplay;
        QHash<QString, QString> nextHints;
        QHash<QString, QString> nextDescriptions;

        const auto ports = DeviceDiscovery::enumerateSerialPorts();
        nextPorts.reserve(ports.size());
        nextDisplay.reserve(ports.size());

        for (const auto &portInfo : ports) {
            nextPorts << portInfo.portName;
            nextHints.insert(portInfo.portName, portInfo.description + QStringLiteral(" ") + portInfo.manufacturer);
            nextDisplay << portInfo.displayName;

            QString desc = portInfo.description.trimmed();
            const QString mfg = portInfo.manufacturer.trimmed();
            if (desc.isEmpty()) {
                desc = mfg;
            } else if (!mfg.isEmpty()
                       && !desc.contains(mfg, Qt::CaseInsensitive)
                       && mfg.compare(QStringLiteral("Microsoft"), Qt::CaseInsensitive) != 0
                       && !mfg.startsWith(QLatin1Char('('))) {
                desc += QStringLiteral(" (%1)").arg(mfg);
            }
            nextDescriptions.insert(portInfo.portName.toUpper(), desc);
        }

        if (auto *app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(
                app,
                [guard, nextPorts, nextDisplay, nextHints, nextDescriptions, triggerHotplugChecks]() {
                    if (!guard)
                        return;
                    guard->m_portScanRunning.store(false);
                    guard->applyEnumeratedPorts(nextPorts, nextDisplay, nextHints, nextDescriptions, triggerHotplugChecks);
                },
                Qt::QueuedConnection);
        }
    });
}

void SerialViewModel::applyEnumeratedPorts(const QStringList &nextPorts,
                                           const QStringList &nextDisplay,
                                           const QHash<QString, QString> &nextHints,
                                           const QHash<QString, QString> &nextDescriptions,
                                           bool triggerHotplugChecks)
{
    const QString prevActiveDesc = (!m_rttActive && !m_activePort.isEmpty())
                                       ? m_portDescriptions.value(m_activePort.toUpper())
                                       : QString();

    m_portHints = nextHints;
    if (nextPorts != m_ports || nextDisplay != m_portDisplay || nextDescriptions != m_portDescriptions) {
        m_ports = nextPorts;
        m_portDisplay = nextDisplay;
        m_portDescriptions = nextDescriptions;
        emit availablePortsChanged();
        emit savedSessionsChanged();
        if (!m_rttActive && !m_activePort.isEmpty()
            && m_portDescriptions.value(m_activePort.toUpper()) != prevActiveDesc) {
            emit activePortChanged();
        }
    }

    if (!triggerHotplugChecks)
        return;

    // Active COM link monitor: detect USB-UART/CDC unplug even when driver doesn't fail ClearCommError
    if (m_connected && !m_rttActive && !m_activePort.isEmpty()) {
        if (indexOfPort(m_activePort) < 0 && !m_disconnectPending) {
            m_disconnectPending = true;
            QMetaObject::invokeMethod(
                m_worker, "forceCloseExternal", Qt::QueuedConnection,
                Q_ARG(QString, QStringLiteral("%1 disconnected (device removed)").arg(m_activePort)));
        }
        return;
    }

    // Auto-reconnect monitor: wait for the lost COM port to re-enumerate
    if (m_waitingReconnect && !m_connected && !m_rttActive && !m_attemptingAutoReconnect && !m_reconnectPort.isEmpty()) {
        if (indexOfPort(m_reconnectPort) >= 0 && !m_reconnectDelayTimer.isActive())
            m_reconnectDelayTimer.start(350);
    }
}

void SerialViewModel::updateHotplugInterval()
{
    // Only run periodic fallback polling while actively monitoring a live/reconnecting COM port;
    // when idle (or in RTT mode), stop the timer completely and rely on Win32 WM_DEVICECHANGE!
    const bool activeComWatch = (!m_rttActive && (m_connected || m_waitingReconnect));
    if (activeComWatch) {
        if (m_hotplugTimer.interval() != 2000)
            m_hotplugTimer.setInterval(2000);
        if (!m_hotplugTimer.isActive())
            m_hotplugTimer.start();
    } else if (m_hotplugTimer.isActive()) {
        m_hotplugTimer.stop();
    }
}

QString SerialViewModel::activePortDescription() const
{
    if (m_rttActive || m_activePort.isEmpty())
        return QString();
    return portDescription(m_activePort);
}

QString SerialViewModel::portDescription(const QString &portName) const
{
    const QString key = portName.trimmed().toUpper();
    if (key.isEmpty())
        return QString();
    return m_portDescriptions.value(key);
}

void SerialViewModel::setAutoReconnect(bool enabled)
{
    if (m_autoReconnect == enabled)
        return;
    m_autoReconnect = enabled;
    saveAutoSaveSettings();
    emit settingsChanged();
    if (!m_autoReconnect && m_waitingReconnect)
        cancelReconnect();
}

void SerialViewModel::cancelReconnect()
{
    m_reconnectDelayTimer.stop();
    const bool wasWaiting = m_waitingReconnect;
    m_waitingReconnect = false;
    m_attemptingAutoReconnect = false;
    m_reconnectRetries = 0;
    m_reconnectPort.clear();
    if (!m_connected)
        setConnectionState(QStringLiteral("Idle"));
    if (wasWaiting) {
        recordLogEntry(SerialLogEntry{
            nowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("Auto-reconnect cancelled"), false
        });
        emit savedSessionsChanged();
    }
}

QString SerialViewModel::portNameAt(int index) const
{
    return (index >= 0 && index < m_ports.size()) ? m_ports.at(index) : QString();
}

int SerialViewModel::indexOfPort(const QString &portName) const
{
    if (portName.isEmpty()) return -1;
    for (int i = 0; i < m_ports.size(); ++i) {
        if (m_ports.at(i).compare(portName, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

bool SerialViewModel::openPort(const QString &portName,
                               int baudRate,
                               int dataBits,
                               int stopBits,
                               int parity,
                               int flowControl)
{
    const QString trimmed = portName.trimmed();
    if (trimmed.isEmpty()) {
        setLastError(QStringLiteral("No serial port selected"));
        return false;
    }
    if (baudRate <= 0) {
        setLastError(QStringLiteral("Invalid baud rate"));
        return false;
    }

    setLastError(QString());
    if (!m_attemptingAutoReconnect && m_waitingReconnect) {
        m_reconnectDelayTimer.stop();
        m_waitingReconnect = false;
        m_reconnectRetries = 0;
        m_reconnectPort.clear();
        setConnectionState(QStringLiteral("Idle"));
        emit savedSessionsChanged();
    }
    m_disconnectPending = false;
    if (m_rttActive)
        closePort();
    if (m_transportMode != QStringLiteral("Serial")) {
        m_transportMode = QStringLiteral("Serial");
        emit transportModeChanged();
    }
    const QString desc = portDescription(trimmed);
    m_pendingSerialConfig = QVariantMap{
        { QStringLiteral("portName"), trimmed },
        { QStringLiteral("baudRate"), baudRate },
        { QStringLiteral("dataBits"), dataBits },
        { QStringLiteral("stopBits"), stopBits },
        { QStringLiteral("parity"), parity },
        { QStringLiteral("flowControl"), flowControl },
        { QStringLiteral("description"), desc }
    };
    const QString hint = m_portHints.value(trimmed);
    QMetaObject::invokeMethod(m_worker, "openPort", Qt::QueuedConnection,
                              Q_ARG(QString, trimmed),
                              Q_ARG(int, baudRate),
                              Q_ARG(int, dataBits),
                              Q_ARG(int, stopBits),
                              Q_ARG(int, parity),
                              Q_ARG(int, flowControl),
                              Q_ARG(bool, m_dtr),
                              Q_ARG(bool, m_rts),
                              Q_ARG(QString, hint));
    return true;
}

void SerialViewModel::setTransportMode(const QString &mode)
{
    const QString norm = (mode.compare(QStringLiteral("J-Link RTT"), Qt::CaseInsensitive) == 0)
                             ? QStringLiteral("J-Link RTT")
                             : QStringLiteral("Serial");
    if (m_transportMode == norm)
        return;
    if (m_connected || m_waitingReconnect || m_rttActive
        || m_connectionState == QStringLiteral("Connecting")) {
        closePort();
    }
    m_transportMode = norm;
    emit transportModeChanged();
}

void SerialViewModel::setRttDllPath(const QString &path)
{
    const QString cleaned = path.trimmed();
    if (m_rttDllPath == cleaned)
        return;
    m_rttDllPath = cleaned;
    emit rttConfigChanged();
}

void SerialViewModel::pickJLinkDll()
{
    if (!m_exportService)
        return;
    const QString p = m_exportService->pickOpenFile(
        QStringLiteral("Select SEGGER JLink_x64.dll"), QStringLiteral("DLL"));
    if (!p.isEmpty())
        setRttDllPath(p);
}

QVariantList SerialViewModel::savedSessions() const
{
    QVariantList out;
    for (const QVariant &v : m_sessionStore.sessions()) {
        QVariantMap item = v.toMap();
        const QString type = item.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("SSH"))
            continue;

        if (type == QStringLiteral("Serial")) {
            const QVariantMap cfg = item.value(QStringLiteral("config")).toMap();
            const QString portName = cfg.value(QStringLiteral("portName")).toString().trimmed();
            const bool online = (indexOfPort(portName) >= 0);
            const QString liveDesc = portDescription(portName);
            const QString savedDesc = cfg.value(QStringLiteral("description")).toString().trimmed();
            const QString effectiveDesc = !liveDesc.isEmpty() ? liveDesc : savedDesc;
            const bool isActive = m_connected && !m_rttActive
                                  && m_activePort.compare(portName, Qt::CaseInsensitive) == 0;
            const bool isWaiting = m_waitingReconnect && !m_connected && !m_rttActive
                                   && m_reconnectPort.compare(portName, Qt::CaseInsensitive) == 0;

            item.insert(QStringLiteral("portName"), portName);
            item.insert(QStringLiteral("portDescription"), effectiveDesc);
            item.insert(QStringLiteral("online"), online);
            item.insert(QStringLiteral("isActive"), isActive);
            item.insert(QStringLiteral("isWaitingReconnect"), isWaiting);

            QVariantMap enrichedCfg = cfg;
            if (!effectiveDesc.isEmpty())
                enrichedCfg.insert(QStringLiteral("description"), effectiveDesc);
            item.insert(QStringLiteral("subtitle"),
                        TerminalSessionStore::makeSubtitle(type, enrichedCfg, false));
        } else {
            const QString rowId = item.value(QStringLiteral("id")).toString();
            const bool isActive = m_connected && m_rttActive
                                  && !m_activeRttSessionId.isEmpty()
                                  && rowId == m_activeRttSessionId;
            item.insert(QStringLiteral("online"), true);
            item.insert(QStringLiteral("isActive"), isActive);
            item.insert(QStringLiteral("isWaitingReconnect"), false);
        }
        out.push_back(item);
    }
    return out;
}

void SerialViewModel::saveSessionProfile(const QVariantMap &profile)
{
    QVariantMap enriched = profile;
    const QString type = enriched.value(QStringLiteral("type")).toString();
    if (type.isEmpty() || type.compare(QStringLiteral("Serial"), Qt::CaseInsensitive) == 0) {
        QVariantMap cfg = enriched.value(QStringLiteral("config")).toMap();
        const QString portName = cfg.value(QStringLiteral("portName")).toString().trimmed();
        if (!portName.isEmpty() && cfg.value(QStringLiteral("description")).toString().trimmed().isEmpty()) {
            const QString liveDesc = portDescription(portName);
            if (!liveDesc.isEmpty()) {
                cfg.insert(QStringLiteral("description"), liveDesc);
                enriched.insert(QStringLiteral("config"), cfg);
            }
        }
    }
    m_sessionStore.load();
    if (!m_sessionStore.upsertSession(enriched).isEmpty())
        emit savedSessionsChanged();
}

void SerialViewModel::togglePinSession(const QString &id)
{
    m_sessionStore.load();
    if (m_sessionStore.togglePin(id))
        emit savedSessionsChanged();
}

void SerialViewModel::renameSession(const QString &id, const QString &newName)
{
    m_sessionStore.load();
    if (m_sessionStore.rename(id, newName))
        emit savedSessionsChanged();
}

void SerialViewModel::updateSessionMeta(const QString &id, const QString &newName, const QString &newNote)
{
    m_sessionStore.load();
    if (m_sessionStore.updateMeta(id, newName, newNote))
        emit savedSessionsChanged();
}

void SerialViewModel::deleteSession(const QString &id)
{
    m_sessionStore.load();
    if (m_sessionStore.remove(id))
        emit savedSessionsChanged();
}

bool SerialViewModel::openJLinkRtt(const QString &device,
                                   const QString &iface,
                                   int speedKhz,
                                   int upChannel,
                                   int downChannel,
                                   const QString &rttAddress,
                                   const QString &dllPath)
{
    const QString dev = device.trimmed();
    if (dev.isEmpty()) {
        setLastError(QStringLiteral("Please specify a J-Link target Device (e.g. STM32F407VG)"));
        return false;
    }

    closePort();
    m_transportMode = QStringLiteral("J-Link RTT");
    emit transportModeChanged();

    const QString effectiveDll = dllPath.trimmed().isEmpty() ? m_rttDllPath : dllPath.trimmed();
    if (!effectiveDll.isEmpty() && effectiveDll != m_rttDllPath) {
        m_rttDllPath = effectiveDll;
        emit rttConfigChanged();
    }

    QVariantMap params;
    params.insert(QStringLiteral("device"), dev);
    params.insert(QStringLiteral("interface"), iface.trimmed().isEmpty() ? QStringLiteral("SWD") : iface.trimmed());
    params.insert(QStringLiteral("speedKhz"), speedKhz > 0 ? speedKhz : 4000);
    params.insert(QStringLiteral("upChannel"), qBound(0, upChannel, 15));
    params.insert(QStringLiteral("downChannel"), qBound(0, downChannel, 15));
    params.insert(QStringLiteral("rttAddress"), rttAddress.trimmed());
    params.insert(QStringLiteral("dllPath"), effectiveDll);

    m_rttDeviceName = dev;
    m_rttSessionLabel = QStringLiteral("RTT · %1 · Ch%2").arg(dev).arg(qBound(0, upChannel, 15));
    m_rttRxBuffer.clear();
    m_pendingRttConfig = QVariantMap{
        { QStringLiteral("device"), dev },
        { QStringLiteral("iface"), params.value(QStringLiteral("interface")).toString() },
        { QStringLiteral("speedKhz"), params.value(QStringLiteral("speedKhz")).toInt() },
        { QStringLiteral("upChannel"), params.value(QStringLiteral("upChannel")).toInt() },
        { QStringLiteral("downChannel"), params.value(QStringLiteral("downChannel")).toInt() },
        { QStringLiteral("rttAddress"), rttAddress.trimmed() }
    };

    QString err;
    if (!m_rttSource.open(params, &err)) {
        setLastError(err.isEmpty() ? QStringLiteral("Failed to open J-Link RTT") : err);
        return false;
    }

    m_rttActive = true;
    m_activeRttSessionId = TerminalSessionStore::makeSessionId(QStringLiteral("J-Link RTT"), m_pendingRttConfig);
    setConnectionState(QStringLiteral("Connecting"));
    emit savedSessionsChanged();
    setLastError(QString());
    m_logModel.appendEntry(SerialLogEntry{
        nowTimestamp(),
        QStringLiteral("INFO"),
        {},
        QStringLiteral("Connecting %1 (%2 %3 kHz)...").arg(m_rttSessionLabel, params.value(QStringLiteral("interface")).toString()).arg(params.value(QStringLiteral("speedKhz")).toInt()),
        false
    });
    return true;
}

void SerialViewModel::setRttChannels(int upChannel, int downChannel)
{
    const int up = qBound(0, upChannel, 15);
    const int dn = qBound(0, downChannel, 15);
    if (!m_rttActive)
        return;
    if (up == m_rttSource.upChannel() && dn == m_rttSource.downChannel())
        return;

    m_rttFlushTimer.stop();
    onRttFlushTick();
    m_rttSource.setChannels(up, dn);
    m_rttSessionLabel = QStringLiteral("RTT · %1 · Ch%2").arg(m_rttDeviceName).arg(up);
    if (m_connected) {
        m_activePort = m_rttSessionLabel;
        emit activePortChanged();
    }
    recordLogEntry(SerialLogEntry{
        nowTimestamp(),
        QStringLiteral("INFO"),
        {},
        QStringLiteral("Switched RTT channels -> Up Ch%1 / Down Ch%2 (live, no reconnect)").arg(up).arg(dn),
        false
    });
}

void SerialViewModel::closePort()
{
    if (m_waitingReconnect && !m_connected && !m_rttActive) {
        cancelReconnect();
        return;
    }
    m_reconnectDelayTimer.stop();
    m_waitingReconnect = false;
    m_attemptingAutoReconnect = false;
    m_reconnectRetries = 0;
    m_reconnectPort.clear();
    m_disconnectPending = false;

    if (m_rttActive || m_rttSource.isConnected()) {
        m_rttFlushTimer.stop();
        m_rttBatchTimer.stop();
        onRttBatchFlush();
        onRttFlushTick();
        if (m_rttCaptureFile.isOpen()) {
            m_rttCaptureFile.close();
            m_capturing = false;
            m_capturePath.clear();
            emit captureChanged();
        }
        m_rttActive = false;
        m_activeRttSessionId.clear();
        m_rttSource.close();
        setConnectionState(QStringLiteral("Idle"));
        if (m_connected) {
            m_connected = false;
            m_activePort.clear();
            emit connectedChanged();
            emit activePortChanged();
        }
        emit savedSessionsChanged();
        recordLogEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("J-Link RTT disconnected"), false });
        stopAutoSaveSession();
        return;
    }
    QMetaObject::invokeMethod(m_worker, "closePort", Qt::QueuedConnection);
}

QByteArray SerialViewModel::buildPayload(const QString &text,
                                         bool asHex,
                                         const QString &newlineMode,
                                         const QString &checksumMode,
                                         bool *ok) const
{
    if (ok) *ok = true;
    QByteArray payload;
    if (asHex) {
        payload = ProtocolUtils::parseHexPayload(text, ok);
        if (ok && !*ok)
            return QByteArray();
    } else {
        payload = text.toUtf8();
    }
    payload = ProtocolUtils::appendChecksum(payload, checksumMode);
    payload = ProtocolUtils::applyNewline(payload, newlineMode);
    return payload;
}

bool SerialViewModel::sendText(const QString &text,
                               bool asHex,
                               const QString &newlineMode,
                               const QString &checksumMode)
{
    if (!m_connected) {
        setLastError(QStringLiteral("Port is not open"));
        return false;
    }

    bool ok = true;
    const QByteArray payload = buildPayload(text, asHex, newlineMode, checksumMode, &ok);
    if (!ok) {
        setLastError(QStringLiteral("Invalid HEX format"));
        return false;
    }
    if (payload.isEmpty()) {
        setLastError(QStringLiteral("Payload is empty"));
        return false;
    }

    setLastError(QString());
    if (m_rttActive) {
        QString err;
        if (!m_rttSource.sendBytes(payload, &err)) {
            setLastError(err.isEmpty() ? QStringLiteral("J-Link RTT write failed") : err);
            return false;
        }
        m_txBytes += payload.size();
        m_txWindowBytes += payload.size();
        emit statsChanged();
        recordLogEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("TX"), payload, QString(), true });
        return true;
    }
    QMetaObject::invokeMethod(m_worker, "sendBytes", Qt::QueuedConnection, Q_ARG(QByteArray, payload));
    return true;
}

bool SerialViewModel::validateHex(const QString &text) const
{
    bool ok = true;
    ProtocolUtils::parseHexPayload(text, &ok);
    return ok;
}

int SerialViewModel::previewByteCount(const QString &text,
                                      bool asHex,
                                      const QString &newlineMode,
                                      const QString &checksumMode) const
{
    bool ok = true;
    const QByteArray payload = buildPayload(text, asHex, newlineMode, checksumMode, &ok);
    return ok ? payload.size() : -1;
}

QString SerialViewModel::previewChecksumHex(const QString &text,
                                            bool asHex,
                                            const QString &newlineMode,
                                            const QString &checksumMode) const
{
    Q_UNUSED(newlineMode)
    if (checksumMode.compare(QStringLiteral("None"), Qt::CaseInsensitive) == 0)
        return QString();
    bool ok = true;
    const QByteArray base = asHex ? ProtocolUtils::parseHexPayload(text, &ok) : text.toUtf8();
    if (!ok || base.isEmpty())
        return QString();
    const QByteArray withSum = ProtocolUtils::appendChecksum(base, checksumMode);
    return ProtocolUtils::formatHex(withSum.mid(base.size()));
}

void SerialViewModel::setDtr(bool enabled)
{
    if (m_dtr == enabled) return;
    m_dtr = enabled;
    emit lineControlChanged();
    QMetaObject::invokeMethod(m_worker, "setDtr", Qt::QueuedConnection, Q_ARG(bool, enabled));
}

void SerialViewModel::setRts(bool enabled)
{
    if (m_rts == enabled) return;
    m_rts = enabled;
    emit lineControlChanged();
    QMetaObject::invokeMethod(m_worker, "setRts", Qt::QueuedConnection, Q_ARG(bool, enabled));
}

void SerialViewModel::setFrameTimeoutMs(int ms)
{
    const int clamped = qBound(5, ms, 500);
    if (m_frameTimeoutMs == clamped) return;
    m_frameTimeoutMs = clamped;
    emit settingsChanged();
    QMetaObject::invokeMethod(m_worker, "setFrameTimeoutMs", Qt::QueuedConnection, Q_ARG(int, clamped));
}

void SerialViewModel::setBatchFlushMs(int ms)
{
    const int clamped = qBound(16, ms, 100);
    if (m_batchFlushMs == clamped) return;
    m_batchFlushMs = clamped;
    emit settingsChanged();
    QMetaObject::invokeMethod(m_worker, "setBatchFlushMs", Qt::QueuedConnection, Q_ARG(int, clamped));
}

void SerialViewModel::startCapture(const QString &filePath)
{
    if (m_rttActive || m_transportMode == QStringLiteral("J-Link RTT")) {
        if (m_rttCaptureFile.isOpen())
            m_rttCaptureFile.close();
        const QFileInfo fi(filePath);
        QDir dir = fi.absoluteDir();
        if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
            setLastError(QStringLiteral("Failed to create capture directory: %1").arg(dir.absolutePath()));
            return;
        }
        m_rttCaptureFile.setFileName(filePath);
        if (!m_rttCaptureFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
            setLastError(QStringLiteral("Failed to open RTT capture file: %1").arg(m_rttCaptureFile.errorString()));
            return;
        }
        m_capturing = true;
        m_capturePath = filePath;
        emit captureChanged();
        return;
    }
    QMetaObject::invokeMethod(m_worker, "startCapture", Qt::QueuedConnection, Q_ARG(QString, filePath));
}

void SerialViewModel::stopCapture()
{
    if (m_rttCaptureFile.isOpen()) {
        m_rttCaptureFile.close();
        m_capturing = false;
        m_capturePath.clear();
        emit captureChanged();
        return;
    }
    QMetaObject::invokeMethod(m_worker, "stopCapture", Qt::QueuedConnection);
}

QString SerialViewModel::defaultAutoSaveDir() const
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString base = docs.isEmpty() ? QDir::homePath() : docs;
    return QDir::cleanPath(base + QStringLiteral("/EmbStation/logs"));
}

void SerialViewModel::loadAutoSaveSettings()
{
    QSettings s;
    s.beginGroup(QStringLiteral("SerialTools"));
    m_autoSaveEnabled = s.value(QStringLiteral("autoSaveEnabled"), true).toBool();
    m_autoSaveDir = s.value(QStringLiteral("autoSaveDir"), defaultAutoSaveDir()).toString().trimmed();
    m_autoReconnect = s.value(QStringLiteral("autoReconnect"), true).toBool();
    if (m_autoSaveDir.isEmpty())
        m_autoSaveDir = defaultAutoSaveDir();
    s.endGroup();
}

void SerialViewModel::saveAutoSaveSettings() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("SerialTools"));
    s.setValue(QStringLiteral("autoSaveEnabled"), m_autoSaveEnabled);
    s.setValue(QStringLiteral("autoSaveDir"), m_autoSaveDir);
    s.setValue(QStringLiteral("autoReconnect"), m_autoReconnect);
    s.endGroup();
}

QString SerialViewModel::currentAutoSaveTag() const
{
    if (m_rttActive)
        return QStringLiteral("RTT_%1_Ch%2").arg(m_rttDeviceName).arg(m_rttSource.upChannel());
    return QStringLiteral("%1_%2").arg(m_activePort).arg(m_activeBaudRate);
}

void SerialViewModel::setAutoSaveEnabled(bool enabled)
{
    if (m_autoSaveEnabled == enabled)
        return;
    m_autoSaveEnabled = enabled;
    saveAutoSaveSettings();
    if (m_autoSaveEnabled) {
        if (m_connected && !m_autoSaveWriter.isOpen())
            startAutoSaveSession(currentAutoSaveTag());
    } else {
        stopAutoSaveSession();
    }
    emit autoSaveChanged();
}

void SerialViewModel::setAutoSaveDir(const QString &dir)
{
    const QString cleaned = QDir::cleanPath(dir.trimmed());
    if (cleaned.isEmpty() || cleaned == m_autoSaveDir)
        return;
    m_autoSaveDir = cleaned;
    saveAutoSaveSettings();
    emit autoSaveChanged();
}

void SerialViewModel::pickAutoSaveDir()
{
    if (!m_exportService)
        return;
    const QString chosen = m_exportService->pickDirectory(
        QStringLiteral("Select Auto-Save Log Folder"), m_autoSaveDir);
    if (!chosen.isEmpty()) {
        setAutoSaveDir(chosen);
        if (m_autoSaveEnabled && m_connected) {
            stopAutoSaveSession();
            startAutoSaveSession(currentAutoSaveTag());
        }
    }
}

void SerialViewModel::openAutoSaveFolder() const
{
    const QString dirPath = m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir;
    QDir dir(dirPath);
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
}

void SerialViewModel::startAutoSaveSession(const QString &sessionTag)
{
    stopAutoSaveSession();
    if (!m_autoSaveEnabled)
        return;

    const QString dirPath = m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir;
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        setLastError(QStringLiteral("Failed to create auto-save log folder: %1").arg(dirPath));
        return;
    }

    QString safeTag = sessionTag.trimmed();
    safeTag.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("_"));
    safeTag.remove(QRegularExpression(QStringLiteral("^_+|_+$")));
    if (safeTag.isEmpty())
        safeTag = QStringLiteral("session");

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString fullPath = dir.filePath(QStringLiteral("%1_%2.log").arg(safeTag, stamp));

    const QString header = QStringLiteral("# EmbStation Session Log — %1 (%2)\n")
                               .arg(sessionTag, QDateTime::currentDateTime().toString(Qt::ISODate));
    QString openErr;
    if (!m_autoSaveWriter.open(fullPath, header.toUtf8(), true, &openErr)) {
        setLastError(QStringLiteral("Auto-save open failed: %1").arg(openErr));
        return;
    }

    m_autoSaveFilePath = QDir::toNativeSeparators(fullPath);
    emit autoSaveChanged();

    m_logModel.appendEntry(SerialLogEntry{
        nowTimestamp(),
        QStringLiteral("INFO"),
        {},
        QStringLiteral("Auto-saving log: %1").arg(m_autoSaveFilePath),
        false
    });
}

void SerialViewModel::stopAutoSaveSession()
{
    const bool hadPath = !m_autoSaveFilePath.isEmpty();
    m_autoSaveWriter.close();
    m_autoSaveFilePath.clear();
    if (hadPath)
        emit autoSaveChanged();
}

void SerialViewModel::writeAutoSaveEntry(const SerialLogEntry &entry)
{
    if (!m_autoSaveWriter.isOpen())
        return;
    const QString line = SerialLogModel::formatFullLine(entry, QStringLiteral("ASCII"), true) + QLatin1Char('\n');
    m_autoSaveWriter.write(line.toUtf8());
}

void SerialViewModel::recordLogEntry(const SerialLogEntry &entry)
{
    m_logModel.appendEntry(entry);
    writeAutoSaveEntry(entry);
}

void SerialViewModel::recordLogEntries(const QVector<SerialLogEntry> &entries)
{
    if (entries.isEmpty())
        return;
    m_logModel.appendEntries(entries);
    if (m_autoSaveWriter.isOpen()) {
        QByteArray batchBuf;
        batchBuf.reserve(entries.size() * 96);
        for (const auto &entry : entries) {
            batchBuf.append(SerialLogModel::formatFullLine(entry, QStringLiteral("ASCII"), true).toUtf8());
            batchBuf.append('\n');
        }
        m_autoSaveWriter.write(batchBuf);
    }
}

void SerialViewModel::clearLog() { m_logModel.clear(); }

void SerialViewModel::resetStats()
{
    m_rxBytes = 0;
    m_txBytes = 0;
    m_rxWindowBytes = 0;
    m_txWindowBytes = 0;
    m_rxRateText = QStringLiteral("0 B/s");
    m_txRateText = QStringLiteral("0 B/s");
    emit statsChanged();
    emit rateChanged();
    m_logModel.appendEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("Counters reset"), false });
}

void SerialViewModel::exportLogAsync(const QString &format, const QString &targetPath)
{
    if (!m_exportService)
        return;
    if (m_exporting) {
        emit exportFinished(false, QString(), QStringLiteral("Export already in progress"));
        return;
    }

    const QString fmt = format.trimmed().toUpper();
    const QString suffix = (fmt == QStringLiteral("CSV")) ? QStringLiteral("csv")
                         : ((fmt == QStringLiteral("JSON")) ? QStringLiteral("json") : QStringLiteral("txt"));
    const QString filePath = ExportService::resolveFilePath(targetPath, QStringLiteral("serial-log"), suffix);
    const QVector<SerialLogEntry> entries = m_logModel.snapshotEntries();
    const QString viewMode = m_logModel.viewMode();
    const bool showTs = m_logModel.showTimestamp();

    m_exporting = true;
    emit exportingChanged();

    m_exportService->writeAsync(filePath, [entries, fmt, viewMode, showTs]() -> QByteArray {
        if (fmt == QStringLiteral("JSON")) {
            QJsonArray arr;
            for (const auto &e : entries) {
                QJsonObject obj;
                obj.insert(QStringLiteral("timestamp"), e.timestamp);
                obj.insert(QStringLiteral("tag"), e.tag);
                if (e.hasRawBytes) {
                    obj.insert(QStringLiteral("hex"), ProtocolUtils::formatHex(e.rawBytes));
                    obj.insert(QStringLiteral("ascii"), ProtocolUtils::formatTerminalPlainText(e.rawBytes));
                    obj.insert(QStringLiteral("length"), e.rawBytes.size());
                } else {
                    obj.insert(QStringLiteral("message"), e.message);
                }
                arr.push_back(obj);
            }
            return QJsonDocument(arr).toJson(QJsonDocument::Indented);
        }
        if (fmt == QStringLiteral("CSV")) {
            QByteArray out;
            out.append("timestamp,tag,length,hex,ascii\n");
            for (const auto &e : entries) {
                out.append(ProtocolUtils::makeCsvField(e.timestamp).toUtf8());
                out.append(',');
                out.append(ProtocolUtils::makeCsvField(e.tag).toUtf8());
                out.append(',');
                out.append(QByteArray::number(e.hasRawBytes ? e.rawBytes.size() : 0));
                out.append(',');
                out.append(ProtocolUtils::makeCsvField(e.hasRawBytes ? ProtocolUtils::formatHex(e.rawBytes) : QString()).toUtf8());
                out.append(',');
                out.append(ProtocolUtils::makeCsvField(e.hasRawBytes ? ProtocolUtils::formatTerminalPlainText(e.rawBytes) : e.message).toUtf8());
                out.append('\n');
            }
            return out;
        }
        QByteArray out;
        for (const auto &e : entries) {
            out.append(SerialLogModel::formatFullLine(e, viewMode, showTs).toUtf8());
            out.append('\n');
        }
        return out;
    }, [this](bool ok, const QString &path, const QString &err) {
        m_exporting = false;
        emit exportingChanged();
        if (ok) {
            setLastError(QString());
            m_logModel.appendEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("Exported: %1").arg(path), false });
        } else {
            setLastError(err);
        }
        emit exportFinished(ok, path, err);
    });
}

QString SerialViewModel::exportQuickSendConfig(const QString &jsonContent, const QString &targetPath)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonContent.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        setLastError(QStringLiteral("Invalid quick send config JSON"));
        return QString();
    }

    const QString filePath = ExportService::resolveFilePath(
        targetPath.trimmed().isEmpty() ? QStringLiteral("quick-send.json") : targetPath,
        QStringLiteral("quick-send"), QStringLiteral("json"));

    QFileInfo info(filePath);
    QDir dir = info.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        setLastError(QStringLiteral("Failed to create export directory"));
        return QString();
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        setLastError(file.errorString());
        return QString();
    }
    const qint64 written = file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
    if (written < 0) {
        setLastError(QStringLiteral("Failed to write quick send config"));
        return QString();
    }
    setLastError(QString());
    return filePath;
}

QString SerialViewModel::importQuickSendConfig(const QString &sourcePath)
{
    const QString trimmed = sourcePath.trimmed();
    if (trimmed.isEmpty()) {
        setLastError(QStringLiteral("Config path is empty"));
        return QString();
    }
    QFile file(trimmed);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setLastError(file.errorString());
        return QString();
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        setLastError(QStringLiteral("Invalid JSON array in quick send config"));
        return QString();
    }
    for (const auto &v : doc.array()) {
        if (!v.isObject()) {
            setLastError(QStringLiteral("Quick send items must be JSON objects"));
            return QString();
        }
    }
    setLastError(QString());
    return QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
}

void SerialViewModel::copyToClipboard(const QString &text) const
{
    if (m_clipboard)
        m_clipboard->copyText(text);
}

void SerialViewModel::onWorkerOpened(const QString &portName, int baudRate)
{
    m_reconnectDelayTimer.stop();
    m_waitingReconnect = false;
    m_attemptingAutoReconnect = false;
    m_disconnectPending = false;
    m_reconnectRetries = 0;
    m_reconnectPort.clear();

    m_connected = true;
    m_activePort = portName;
    m_activeBaudRate = baudRate;
    setConnectionState(QStringLiteral("Connected"));
    setLastError(QString());
    emit connectedChanged();
    emit activePortChanged();
    startAutoSaveSession(QStringLiteral("%1_%2").arg(portName).arg(baudRate));

    QVariantMap cfg = m_pendingSerialConfig;
    cfg.insert(QStringLiteral("portName"), portName);
    cfg.insert(QStringLiteral("baudRate"), baudRate);
    const QString desc = portDescription(portName);
    if (!desc.isEmpty())
        cfg.insert(QStringLiteral("description"), desc);
    m_lastSerialConfig = cfg;

    m_sessionStore.load();
    m_sessionStore.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("Serial") },
        { QStringLiteral("config"), cfg }
    });
    emit savedSessionsChanged();
}

void SerialViewModel::onWorkerClosed(const QString &portName, const QString &reason)
{
    m_disconnectPending = false;
    m_attemptingAutoReconnect = false;
    stopAutoSaveSession();
    m_connected = false;
    m_activePort.clear();

    const bool unexpectedLoss = !reason.isEmpty();
    if (unexpectedLoss)
        setLastError(reason);

    if (unexpectedLoss && m_autoReconnect && !m_lastSerialConfig.isEmpty() && !portName.isEmpty()) {
        m_waitingReconnect = true;
        m_reconnectPort = portName;
        m_reconnectRetries = 0;
        setConnectionState(QStringLiteral("Reconnecting"));
        recordLogEntry(SerialLogEntry{
            nowTimestamp(),
            QStringLiteral("INFO"),
            {},
            QStringLiteral("Link lost on %1 — waiting for device to return (Auto-Reconnect ON)...").arg(portName),
            false
        });
    } else {
        m_waitingReconnect = false;
        m_reconnectPort.clear();
        setConnectionState(QStringLiteral("Idle"));
    }

    emit connectedChanged();
    emit activePortChanged();
    emit savedSessionsChanged();
    refreshPortsAsync(false);
}

void SerialViewModel::onWorkerError(const QString &message)
{
    setLastError(message);
    if (m_attemptingAutoReconnect && !m_connected) {
        m_attemptingAutoReconnect = false;
        ++m_reconnectRetries;
        if (m_reconnectRetries >= 8) {
            m_waitingReconnect = false;
            m_reconnectPort.clear();
            setConnectionState(QStringLiteral("Idle"));
            recordLogEntry(SerialLogEntry{
                nowTimestamp(),
                QStringLiteral("ERR"),
                {},
                QStringLiteral("Auto-reconnect gave up after %1 attempts: %2").arg(m_reconnectRetries).arg(message),
                false
            });
            emit savedSessionsChanged();
        }
    }
}

void SerialViewModel::onRttConnectedChanged(bool isConn)
{
    m_connected = isConn;
    if (isConn) {
        m_activePort = m_rttSessionLabel;
        m_activeBaudRate = 0;
        setConnectionState(QStringLiteral("Connected"));
        setLastError(QString());
        startAutoSaveSession(QStringLiteral("RTT_%1_Ch%2").arg(m_rttDeviceName).arg(m_rttSource.upChannel()));
        recordLogEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {},
                                       QStringLiteral("Connected: %1").arg(m_rttSource.endpointSummary()), false });
        if (!m_pendingRttConfig.isEmpty()) {
            m_sessionStore.load();
            m_activeRttSessionId = m_sessionStore.upsertSession(QVariantMap{
                { QStringLiteral("type"), QStringLiteral("J-Link RTT") },
                { QStringLiteral("config"), m_pendingRttConfig }
            });
            emit savedSessionsChanged();
        }
    } else {
        m_rttFlushTimer.stop();
        m_rttBatchTimer.stop();
        onRttBatchFlush();
        onRttFlushTick();
        if (m_rttCaptureFile.isOpen()) {
            m_rttCaptureFile.close();
            m_capturing = false;
            m_capturePath.clear();
            emit captureChanged();
        }
        stopAutoSaveSession();
        m_rttActive = false;
        m_activeRttSessionId.clear();
        m_activePort.clear();
        setConnectionState(QStringLiteral("Idle"));
        emit savedSessionsChanged();
    }
    emit connectedChanged();
    emit activePortChanged();
}

void SerialViewModel::onRttBytesReceived(const QByteArray &chunk)
{
    if (chunk.isEmpty())
        return;

    m_rxBytes += chunk.size();
    m_rxWindowBytes += chunk.size();
    m_rttStatsDirty = true;

    if (m_rttCaptureFile.isOpen())
        m_rttCaptureFile.write(chunk);

    m_rttRxBuffer.append(chunk);

    const QString ts = nowTimestamp();
    const qsizetype total = m_rttRxBuffer.size();
    qsizetype start = 0;
    while (start < total) {
        const qsizetype nl = m_rttRxBuffer.indexOf('\n', start);
        if (nl < 0)
            break;
        qsizetype lineLen = nl - start;
        while (lineLen > 0 && m_rttRxBuffer.at(start + lineLen - 1) == '\r')
            --lineLen;
        if (lineLen > 0) {
            m_rttPendingEntries.push_back(SerialLogEntry{
                ts, QStringLiteral("RX"), QByteArray(m_rttRxBuffer.constData() + start, lineLen), QString(), true
            });
        }
        start = nl + 1;
    }

    if (start >= total)
        m_rttRxBuffer.clear();
    else if (start > 0)
        m_rttRxBuffer.remove(0, start);

    // Flush oversized binary/no-newline chunks cleanly
    if (m_rttRxBuffer.size() >= 4096) {
        m_rttPendingEntries.push_back(SerialLogEntry{ ts, QStringLiteral("RX"), m_rttRxBuffer, QString(), true });
        m_rttRxBuffer.clear();
    }

    // Cap single-frame backlog to maxEntries during extreme floods (autoSave still writes batched chunks)
    const int maxKeep = qMax(500, m_logModel.maxEntries());
    if (m_rttPendingEntries.size() > maxKeep) {
        m_rttPendingEntries.erase(m_rttPendingEntries.begin(),
                                  m_rttPendingEntries.begin() + (m_rttPendingEntries.size() - maxKeep));
    }

    if (!m_rttBatchTimer.isActive())
        m_rttBatchTimer.start(qMax(16, m_batchFlushMs));

    if (!m_rttRxBuffer.isEmpty())
        m_rttFlushTimer.start(qMax(15, m_frameTimeoutMs));
}

void SerialViewModel::onRttBatchFlush()
{
    m_rttBatchTimer.stop();
    if (!m_rttPendingEntries.isEmpty()) {
        QVector<SerialLogEntry> batch;
        batch.swap(m_rttPendingEntries);
        recordLogEntries(batch);
    }
    if (m_rttStatsDirty) {
        m_rttStatsDirty = false;
        emit statsChanged();
    }
}

void SerialViewModel::onRttError(const QString &message)
{
    setLastError(message);
    recordLogEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, message, false });
    // Unsubscribe immediately on error so the shared hub cleans up and the user can retry cleanly
    if (!m_connected && m_rttActive) {
        m_rttActive = false;
        m_activeRttSessionId.clear();
        m_rttSource.close();
        setConnectionState(QStringLiteral("Idle"));
        emit savedSessionsChanged();
    }
}

void SerialViewModel::onRttInfo(const QString &message)
{
    if (!message.isEmpty())
        recordLogEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {}, message, false });
}

void SerialViewModel::onRttFlushTick()
{
    if (m_rttRxBuffer.isEmpty())
        return;
    QByteArray rem = m_rttRxBuffer;
    m_rttRxBuffer.clear();
    while (rem.endsWith('\n') || rem.endsWith('\r'))
        rem.chop(1);
    if (!rem.isEmpty())
        recordLogEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("RX"), rem, QString(), true });
}

void SerialViewModel::onWorkerEntriesReady(const QVector<SerialLogEntry> &entries, qint64 rxDelta, qint64 txDelta)
{
    if (rxDelta > 0 || txDelta > 0) {
        m_rxBytes += rxDelta;
        m_txBytes += txDelta;
        m_rxWindowBytes += rxDelta;
        m_txWindowBytes += txDelta;
        emit statsChanged();
    }
    if (!entries.isEmpty())
        recordLogEntries(entries);
}

void SerialViewModel::onWorkerCaptureChanged(bool active, const QString &path, const QString &error)
{
    m_capturing = active;
    m_capturePath = path;
    if (!error.isEmpty())
        setLastError(error);
    emit captureChanged();
}

void SerialViewModel::onRateTick()
{
    const QString nextRx = ProtocolUtils::formatByteRate(static_cast<double>(m_rxWindowBytes));
    const QString nextTx = ProtocolUtils::formatByteRate(static_cast<double>(m_txWindowBytes));
    m_rxWindowBytes = 0;
    m_txWindowBytes = 0;
    if (nextRx != m_rxRateText || nextTx != m_txRateText) {
        m_rxRateText = nextRx;
        m_txRateText = nextTx;
        emit rateChanged();
    }
}

void SerialViewModel::onHotplugTick()
{
    updateHotplugInterval();
    refreshPortsAsync(true);
}

void SerialViewModel::onReconnectDelayTimeout()
{
    if (!m_waitingReconnect || m_connected || m_rttActive || m_lastSerialConfig.isEmpty())
        return;
    if (indexOfPort(m_reconnectPort) < 0)
        return;

    const QString portName = m_lastSerialConfig.value(QStringLiteral("portName"), m_reconnectPort).toString();
    const int baudRate = m_lastSerialConfig.value(QStringLiteral("baudRate"), 115200).toInt();
    const int dataBits = m_lastSerialConfig.value(QStringLiteral("dataBits"), 8).toInt();
    const int stopBits = m_lastSerialConfig.value(QStringLiteral("stopBits"), 1).toInt();
    const int parity = m_lastSerialConfig.value(QStringLiteral("parity"), 0).toInt();
    const int flowControl = m_lastSerialConfig.value(QStringLiteral("flowControl"), 0).toInt();

    recordLogEntry(SerialLogEntry{
        nowTimestamp(),
        QStringLiteral("INFO"),
        {},
        QStringLiteral("Detected %1 — reconnecting @ %2 bps...").arg(portName).arg(baudRate),
        false
    });
    m_attemptingAutoReconnect = true;
    if (!openPort(portName, baudRate, dataBits, stopBits, parity, flowControl))
        m_attemptingAutoReconnect = false;
}

void SerialViewModel::setLastError(const QString &error)
{
    if (m_lastError == error) return;
    m_lastError = error;
    emit lastErrorChanged();
}

void SerialViewModel::setConnectionState(const QString &state)
{
    if (m_connectionState == state) return;
    m_connectionState = state;
    emit connectionStateChanged();
}
