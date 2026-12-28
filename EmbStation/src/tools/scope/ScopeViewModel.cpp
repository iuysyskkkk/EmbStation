#include "ScopeViewModel.h"
#include "ScopeFft.h"

#include "PluggableCodecs.h"
#include "core/ProtocolUtils.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSerialPortInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

ScopeViewModel::ScopeViewModel(ExportService *exportService,
                               ClipboardHelper *clipboard,
                               QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
    , m_store(this)
    , m_serialSource(this)
    , m_jlinkRttSource(this)
    , m_tcpSource(this)
    , m_usbHidSource(this)
    , m_winUsbSource(this)
    , m_udpSource(this)
    , m_feederSource(this)
    , m_simSource(this)
{
    m_activeCodec = m_codecRegistry.findById(QStringLiteral("embplot"));
    m_rttDllPath = JLinkRttTelemetrySource::detectJLinkDllPath();

    auto wireSource = [this](ITelemetrySource *src) {
        connect(src, &ITelemetrySource::bytesReceived, this, [this, src](const QByteArray &data) {
            if (src == activeSource())
                onRawBytesReceived(data);
        });
        connect(src, &ITelemetrySource::connectedChanged, this, [this, src](bool isConn) {
            if (src == activeSource())
                onSourceConnectedChanged(isConn);
        });
        connect(src, &ITelemetrySource::errorOccurred, this, [this, src](const QString &err) {
            if (src == activeSource())
                onSourceError(err);
        });
    };

    wireSource(&m_serialSource);
    wireSource(&m_jlinkRttSource);
    wireSource(&m_tcpSource);
    wireSource(&m_usbHidSource);
    wireSource(&m_winUsbSource);
    wireSource(&m_udpSource);
    wireSource(&m_feederSource);
    wireSource(&m_simSource);

    connect(&m_store, &ScopeDataStore::structureChanged, this, [this]() {
        m_latestTextsDirty = true;
        emit structureViewChanged();
    });
    connect(&m_store, &ScopeDataStore::commandsChanged, this, &ScopeViewModel::commandsViewChanged);
    connect(&m_store, &ScopeDataStore::markersChanged, this, &ScopeViewModel::metricsChanged);
    connect(&m_store, &ScopeDataStore::axesChanged, this, [this]() {
        emit runtimeStateChanged();
        emit metricsChanged();
    });

    m_rxFlushTimer.setSingleShot(true);
    m_rxFlushTimer.setInterval(16); // Coalesce high-frequency RTT/UART RX into <=60 Hz main-thread batches
    connect(&m_rxFlushTimer, &QTimer::timeout, this, &ScopeViewModel::flushPendingRx);

    m_metricsTimer.setInterval(250);
    connect(&m_metricsTimer, &QTimer::timeout, this, &ScopeViewModel::onMetricsTimer);
    m_metricsTimer.start();

    m_replayTimer.setInterval(16); // ~60 FPS smooth playback
    connect(&m_replayTimer, &QTimer::timeout, this, &ScopeViewModel::onReplayTick);

    loadSourceSettings();
    connect(this, &ScopeViewModel::sourceConfigChanged, this, &ScopeViewModel::saveSourceSettings);

    // Defer non-critical external codec & serial port disk scans until after first UI frame.
    // Scan external codecs BEFORE refreshSerialPorts() so saved external protocolId is restored
    // before sourceConfigChanged() persists settings.
    QTimer::singleShot(0, this, [this]() {
        scanExternalCodecs();
        if (!m_pendingSavedProtocolId.isEmpty()) {
            if (auto codec = m_codecRegistry.findById(m_pendingSavedProtocolId)) {
                m_activeCodec = std::move(codec);
                m_simSource.setProtocolId(m_activeCodec->id());
            }
            m_pendingSavedProtocolId.clear();
        }
        refreshSerialPorts();
    });
}

ScopeViewModel::~ScopeViewModel()
{
    saveSourceSettings();
    autoSaveCaptureIfNeeded(true);
    disconnectSource();
}

QString ScopeViewModel::defaultAutoSaveDir() const
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString base = docs.isEmpty() ? QDir::homePath() : docs;
    return QDir::cleanPath(base + QStringLiteral("/EmbStation/captures"));
}

QString ScopeViewModel::currentAutoSaveTag() const
{
    QString raw;
    if (m_sourceType == QStringLiteral("J-Link RTT (Native)")) {
        const QString dev = JLinkSessionHub::instance().isSessionConnected()
                                ? JLinkSessionHub::instance().activeDevice()
                                : m_rttDevice;
        raw = QStringLiteral("RTT_%1_U%2").arg(dev.isEmpty() ? QStringLiteral("MCU") : dev).arg(m_rttUpChannel);
    } else if (m_sourceType == QStringLiteral("Serial (COM / CDC)")) {
        raw = QStringLiteral("Serial_%1_%2").arg(m_serialPortName.isEmpty() ? QStringLiteral("COM") : m_serialPortName).arg(m_serialBaudRate);
    } else if (m_sourceType == QStringLiteral("TCP / RTT Bridge")) {
        raw = QStringLiteral("TCP_%1_%2").arg(m_tcpHost).arg(m_tcpPort);
    } else if (m_sourceType == QStringLiteral("UDP")) {
        raw = QStringLiteral("UDP_%1").arg(m_udpListenPort);
    } else if (m_sourceType == QStringLiteral("Local Feeder")) {
        raw = QStringLiteral("Feeder_%1").arg(m_feederUdpPort);
    } else {
        raw = m_sourceType;
    }
    raw.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]+")), QStringLiteral("_"));
    return raw.left(48);
}

void ScopeViewModel::setAutoSaveEnabled(bool enabled)
{
    if (m_autoSaveEnabled == enabled)
        return;
    m_autoSaveEnabled = enabled;
    saveSourceSettings();
    emit autoSaveChanged();
}

void ScopeViewModel::setAutoSaveDir(const QString &dir)
{
    const QString cleaned = QDir::cleanPath(dir.trimmed());
    if (cleaned.isEmpty() || cleaned == m_autoSaveDir)
        return;
    m_autoSaveDir = cleaned;
    saveSourceSettings();
    emit autoSaveChanged();
}

QString ScopeViewModel::autoSaveFileName() const
{
    return m_autoSaveFilePath.isEmpty() ? QString() : QFileInfo(m_autoSaveFilePath).fileName();
}

QString ScopeViewModel::autoSavePreviewName() const
{
    return QStringLiteral("Scope_%1_<timestamp>.embcap").arg(currentAutoSaveTag());
}

void ScopeViewModel::pickAutoSaveDir()
{
    if (!m_exportService)
        return;
    const QString chosen = m_exportService->pickDirectory(
        QStringLiteral("Select Auto-Save Captures Folder"),
        m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir);
    if (!chosen.isEmpty())
        setAutoSaveDir(chosen);
}

void ScopeViewModel::openAutoSaveFolder() const
{
    const QString dirPath = m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir;
    QDir dir(dirPath);
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
}

void ScopeViewModel::autoSaveCaptureIfNeeded(bool synchronous)
{
    if (!m_autoSaveEnabled || !m_captureDirty || m_replayLoaded || m_store.totalSampleCount() == 0)
        return;
    m_captureDirty = false;

    const QString dirPath = m_autoSaveDir.isEmpty() ? defaultAutoSaveDir() : m_autoSaveDir;
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        return;

    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString fileName = QStringLiteral("Scope_%1_%2.embcap").arg(currentAutoSaveTag(), ts);
    const QString outPath = dir.filePath(fileName);

    if (synchronous || !m_exportService) {
        const QByteArray payload = m_store.buildCaptureArchive();
        if (payload.isEmpty())
            return;
        QFile f(outPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(payload);
            f.close();
            m_autoSaveFilePath = QDir::toNativeSeparators(outPath);
            emit autoSaveChanged();
        }
        return;
    }

    // Snapshot buffers quickly on GUI thread; build binary .embcap archive on ExportService worker thread!
    auto snap = std::make_shared<ScopeDataStore::CaptureSnapshot>(m_store.takeCaptureSnapshot());
    m_exportService->writeAsync(
        outPath,
        [snap]() { return ScopeDataStore::buildCaptureArchiveFromSnapshot(*snap); },
        [this](bool ok, const QString &path, const QString &err) {
            if (ok) {
                m_autoSaveFilePath = QDir::toNativeSeparators(path);
                emit autoSaveChanged();
            }
            setStatus(ok ? QStringLiteral("Auto-saved capture: %1 (%2 KB)")
                               .arg(QFileInfo(path).fileName())
                               .arg(QFileInfo(path).size() / 1024.0, 0, 'f', 1)
                         : QStringLiteral("Auto-save capture failed: %1").arg(err), !ok);
        },
        true);
}

void ScopeViewModel::loadSourceSettings()
{
    QSettings s;
    s.beginGroup(QStringLiteral("Scope"));

    const QString savedSrc = s.value(QStringLiteral("sourceType")).toString().trimmed();
    if (!savedSrc.isEmpty()) {
        if (savedSrc == QStringLiteral("UART / USB-CDC"))
            m_sourceType = QStringLiteral("Serial (COM / CDC)");
        else if (savedSrc == QStringLiteral("J-Link RTT / TCP"))
            m_sourceType = QStringLiteral("TCP / RTT Bridge");
        else
            m_sourceType = savedSrc;
    }

    const QString savedProtoId = s.value(QStringLiteral("protocolId")).toString().trimmed();
    if (!savedProtoId.isEmpty()) {
        if (auto codec = m_codecRegistry.findById(savedProtoId)) {
            m_activeCodec = std::move(codec);
            m_simSource.setProtocolId(m_activeCodec->id());
        } else {
            // May belong to an external JSON/DLL codec loaded in deferred scanExternalCodecs()
            m_pendingSavedProtocolId = savedProtoId;
        }
    }

    const QString savedPort = s.value(QStringLiteral("serialPortName")).toString().trimmed();
    if (!savedPort.isEmpty())
        m_serialPortName = savedPort;
    const int savedBaud = s.value(QStringLiteral("serialBaudRate"), m_serialBaudRate).toInt();
    if (savedBaud > 0)
        m_serialBaudRate = savedBaud;

    m_tcpHost = s.value(QStringLiteral("tcpHost"), m_tcpHost).toString();
    m_tcpPort = qBound(1, s.value(QStringLiteral("tcpPort"), m_tcpPort).toInt(), 65535);
    m_udpListenPort = qBound(1, s.value(QStringLiteral("udpListenPort"), m_udpListenPort).toInt(), 65535);
    m_udpRemoteHost = s.value(QStringLiteral("udpRemoteHost"), m_udpRemoteHost).toString();
    m_udpRemotePort = qBound(1, s.value(QStringLiteral("udpRemotePort"), m_udpRemotePort).toInt(), 65535);
    m_feederPipeName = s.value(QStringLiteral("feederPipeName"), m_feederPipeName).toString();
    m_feederUdpPort = qBound(1, s.value(QStringLiteral("feederUdpPort"), m_feederUdpPort).toInt(), 65535);

    m_rttDevice = s.value(QStringLiteral("rttDevice"), m_rttDevice).toString().trimmed();
    const QString savedIface = s.value(QStringLiteral("rttInterface"), m_rttInterface).toString().trimmed().toUpper();
    m_rttInterface = (savedIface == QStringLiteral("JTAG")) ? QStringLiteral("JTAG") : QStringLiteral("SWD");
    m_rttSpeedKhz = qBound(10, s.value(QStringLiteral("rttSpeedKhz"), m_rttSpeedKhz).toInt(), 50000);
    m_rttUpChannel = qBound(0, s.value(QStringLiteral("rttUpChannel"), m_rttUpChannel).toInt(), 15);
    m_rttDownChannel = qBound(0, s.value(QStringLiteral("rttDownChannel"), m_rttDownChannel).toInt(), 15);
    m_rttAddress = s.value(QStringLiteral("rttAddress"), m_rttAddress).toString().trimmed();
    const QString savedDll = s.value(QStringLiteral("rttDllPath")).toString().trimmed();
    if (!savedDll.isEmpty() && QFileInfo::exists(savedDll))
        m_rttDllPath = savedDll;

    m_hidStripReportId = s.value(QStringLiteral("hidStripReportId"), m_hidStripReportId).toBool();
    m_hidTxReportId = qBound(0, s.value(QStringLiteral("hidTxReportId"), m_hidTxReportId).toInt(), 255);
    m_winUsbCustomGuid = s.value(QStringLiteral("winUsbCustomGuid"), m_winUsbCustomGuid).toString().trimmed();
    m_winUsbInterfaceIndex = qBound(0, s.value(QStringLiteral("winUsbInterfaceIndex"), m_winUsbInterfaceIndex).toInt(), 31);
    m_winUsbInEpHex = s.value(QStringLiteral("winUsbInEpHex"), m_winUsbInEpHex).toString().trimmed();
    m_winUsbOutEpHex = s.value(QStringLiteral("winUsbOutEpHex"), m_winUsbOutEpHex).toString().trimmed();

    m_autoGroupMode = s.value(QStringLiteral("autoGroupMode"), m_autoGroupMode).toBool();
    if (m_autoGroupMode)
        m_autoGroupPending = true;
    m_autoSaveEnabled = s.value(QStringLiteral("autoSaveEnabled"), true).toBool();
    m_autoSaveDir = s.value(QStringLiteral("autoSaveDir"), defaultAutoSaveDir()).toString().trimmed();
    if (m_autoSaveDir.isEmpty())
        m_autoSaveDir = defaultAutoSaveDir();

    s.endGroup();

    if (m_sourceType == QStringLiteral("USB HID"))
        refreshUsbHidDevices();
    else if (m_sourceType == QStringLiteral("USB Bulk (WinUSB)"))
        refreshWinUsbDevices();
}

void ScopeViewModel::saveSourceSettings() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("Scope"));
    s.setValue(QStringLiteral("sourceType"), m_sourceType);
    if (m_activeCodec)
        s.setValue(QStringLiteral("protocolId"), m_activeCodec->id());
    s.setValue(QStringLiteral("serialPortName"), m_serialPortName);
    s.setValue(QStringLiteral("serialBaudRate"), m_serialBaudRate);
    s.setValue(QStringLiteral("tcpHost"), m_tcpHost);
    s.setValue(QStringLiteral("tcpPort"), m_tcpPort);
    s.setValue(QStringLiteral("udpListenPort"), m_udpListenPort);
    s.setValue(QStringLiteral("udpRemoteHost"), m_udpRemoteHost);
    s.setValue(QStringLiteral("udpRemotePort"), m_udpRemotePort);
    s.setValue(QStringLiteral("feederPipeName"), m_feederPipeName);
    s.setValue(QStringLiteral("feederUdpPort"), m_feederUdpPort);
    s.setValue(QStringLiteral("rttDevice"), m_rttDevice);
    s.setValue(QStringLiteral("rttInterface"), m_rttInterface);
    s.setValue(QStringLiteral("rttSpeedKhz"), m_rttSpeedKhz);
    s.setValue(QStringLiteral("rttUpChannel"), m_rttUpChannel);
    s.setValue(QStringLiteral("rttDownChannel"), m_rttDownChannel);
    s.setValue(QStringLiteral("rttAddress"), m_rttAddress);
    s.setValue(QStringLiteral("rttDllPath"), m_rttDllPath);
    s.setValue(QStringLiteral("hidStripReportId"), m_hidStripReportId);
    s.setValue(QStringLiteral("hidTxReportId"), m_hidTxReportId);
    s.setValue(QStringLiteral("winUsbCustomGuid"), m_winUsbCustomGuid);
    s.setValue(QStringLiteral("winUsbInterfaceIndex"), m_winUsbInterfaceIndex);
    s.setValue(QStringLiteral("winUsbInEpHex"), m_winUsbInEpHex);
    s.setValue(QStringLiteral("winUsbOutEpHex"), m_winUsbOutEpHex);
    s.setValue(QStringLiteral("autoGroupMode"), m_autoGroupMode);
    s.setValue(QStringLiteral("autoSaveEnabled"), m_autoSaveEnabled);
    s.setValue(QStringLiteral("autoSaveDir"), m_autoSaveDir);
    s.endGroup();
}

ITelemetrySource *ScopeViewModel::activeSource() const
{
    if (m_sourceType == QStringLiteral("Serial (COM / CDC)") || m_sourceType == QStringLiteral("UART / USB-CDC"))
        return const_cast<SerialTelemetrySource *>(&m_serialSource);
    if (m_sourceType == QStringLiteral("J-Link RTT (Native)"))
        return const_cast<JLinkRttTelemetrySource *>(&m_jlinkRttSource);
    if (m_sourceType == QStringLiteral("TCP / RTT Bridge") || m_sourceType == QStringLiteral("J-Link RTT / TCP"))
        return const_cast<TcpTelemetrySource *>(&m_tcpSource);
    if (m_sourceType == QStringLiteral("USB HID"))
        return const_cast<UsbHidTelemetrySource *>(&m_usbHidSource);
    if (m_sourceType == QStringLiteral("USB Bulk (WinUSB)"))
        return const_cast<WinUsbTelemetrySource *>(&m_winUsbSource);
    if (m_sourceType == QStringLiteral("UDP"))
        return const_cast<UdpTelemetrySource *>(&m_udpSource);
    if (m_sourceType == QStringLiteral("Local Feeder"))
        return const_cast<LocalFeederTelemetrySource *>(&m_feederSource);
    return const_cast<MotorSimTelemetrySource *>(&m_simSource);
}

void ScopeViewModel::setSourceType(const QString &type)
{
    QString norm = type;
    if (norm == QStringLiteral("UART / USB-CDC"))
        norm = QStringLiteral("Serial (COM / CDC)");
    else if (norm == QStringLiteral("J-Link RTT / TCP"))
        norm = QStringLiteral("TCP / RTT Bridge");
    else if (norm == QStringLiteral("Motor FOC Simulator"))
        norm = QStringLiteral("Motor FOC Sim");

    if (m_sourceType == norm)
        return;
    if (m_connected || m_connecting)
        disconnectSource();
    m_sourceType = norm;
    if (m_sourceType == QStringLiteral("Serial (COM / CDC)"))
        refreshSerialPorts();
    else if (m_sourceType == QStringLiteral("USB HID"))
        refreshUsbHidDevices();
    else if (m_sourceType == QStringLiteral("USB Bulk (WinUSB)"))
        refreshWinUsbDevices();
    emit sourceConfigChanged();
    emit runtimeStateChanged();
}

void ScopeViewModel::setSerialPortName(const QString &name)
{
    if (m_serialPortName == name)
        return;
    m_serialPortName = name;
    emit sourceConfigChanged();
}

void ScopeViewModel::setSerialBaudRate(int baud)
{
    if (baud <= 0 || m_serialBaudRate == baud)
        return;
    m_serialBaudRate = baud;
    emit sourceConfigChanged();
}

void ScopeViewModel::setTcpHost(const QString &host)
{
    if (m_tcpHost == host)
        return;
    m_tcpHost = host;
    emit sourceConfigChanged();
}

void ScopeViewModel::setTcpPort(int port)
{
    const int clamped = qBound(1, port, 65535);
    if (m_tcpPort == clamped)
        return;
    m_tcpPort = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setUdpListenPort(int port)
{
    const int clamped = qBound(1, port, 65535);
    if (m_udpListenPort == clamped)
        return;
    m_udpListenPort = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setUdpRemoteHost(const QString &host)
{
    if (m_udpRemoteHost == host)
        return;
    m_udpRemoteHost = host;
    emit sourceConfigChanged();
}

void ScopeViewModel::setUdpRemotePort(int port)
{
    const int clamped = qBound(1, port, 65535);
    if (m_udpRemotePort == clamped)
        return;
    m_udpRemotePort = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setFeederPipeName(const QString &name)
{
    const QString cleaned = name.trimmed();
    if (cleaned.isEmpty() || m_feederPipeName == cleaned)
        return;
    m_feederPipeName = cleaned;
    emit sourceConfigChanged();
}

void ScopeViewModel::setFeederUdpPort(int port)
{
    const int clamped = qBound(1, port, 65535);
    if (m_feederUdpPort == clamped)
        return;
    m_feederUdpPort = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttDevice(const QString &dev)
{
    const QString cleaned = dev.trimmed();
    if (m_rttDevice == cleaned)
        return;
    m_rttDevice = cleaned;
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttInterface(const QString &iface)
{
    const QString norm = (iface.trimmed().toUpper() == QStringLiteral("JTAG"))
                             ? QStringLiteral("JTAG") : QStringLiteral("SWD");
    if (m_rttInterface == norm)
        return;
    m_rttInterface = norm;
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttSpeedKhz(int khz)
{
    const int clamped = qBound(10, khz, 50000);
    if (m_rttSpeedKhz == clamped)
        return;
    m_rttSpeedKhz = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttUpChannel(int ch)
{
    const int clamped = qBound(0, ch, 15);
    if (m_rttUpChannel == clamped)
        return;
    m_rttUpChannel = clamped;
    if (m_connected && m_sourceType == QStringLiteral("J-Link RTT (Native)")) {
        m_jlinkRttSource.setChannels(m_rttUpChannel, m_rttDownChannel);
        setStatus(QStringLiteral("Switched RTT Up Channel -> Ch%1").arg(m_rttUpChannel), false);
        emit runtimeStateChanged();
    }
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttDownChannel(int ch)
{
    const int clamped = qBound(0, ch, 15);
    if (m_rttDownChannel == clamped)
        return;
    m_rttDownChannel = clamped;
    if (m_connected && m_sourceType == QStringLiteral("J-Link RTT (Native)"))
        m_jlinkRttSource.setChannels(m_rttUpChannel, m_rttDownChannel);
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttAddress(const QString &addr)
{
    const QString cleaned = addr.trimmed();
    if (m_rttAddress == cleaned)
        return;
    m_rttAddress = cleaned;
    emit sourceConfigChanged();
}

void ScopeViewModel::setRttDllPath(const QString &path)
{
    const QString cleaned = path.trimmed();
    if (m_rttDllPath == cleaned)
        return;
    m_rttDllPath = cleaned;
    emit sourceConfigChanged();
}

void ScopeViewModel::setHidDevicePath(const QString &path)
{
    if (m_hidDevicePath == path)
        return;
    m_hidDevicePath = path;
    emit sourceConfigChanged();
}

void ScopeViewModel::setHidStripReportId(bool strip)
{
    if (m_hidStripReportId == strip)
        return;
    m_hidStripReportId = strip;
    emit sourceConfigChanged();
}

void ScopeViewModel::setHidTxReportId(int id)
{
    const int clamped = qBound(0, id, 255);
    if (m_hidTxReportId == clamped)
        return;
    m_hidTxReportId = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setWinUsbDevicePath(const QString &path)
{
    if (m_winUsbDevicePath == path)
        return;
    m_winUsbDevicePath = path;
    emit sourceConfigChanged();
}

void ScopeViewModel::setWinUsbCustomGuid(const QString &guid)
{
    const QString cleaned = guid.trimmed();
    if (m_winUsbCustomGuid == cleaned)
        return;
    m_winUsbCustomGuid = cleaned;
    emit sourceConfigChanged();
}

void ScopeViewModel::setWinUsbInterfaceIndex(int idx)
{
    const int clamped = qBound(0, idx, 15);
    if (m_winUsbInterfaceIndex == clamped)
        return;
    m_winUsbInterfaceIndex = clamped;
    emit sourceConfigChanged();
}

void ScopeViewModel::setWinUsbInEpHex(const QString &hex)
{
    const QString cleaned = hex.trimmed();
    if (m_winUsbInEpHex == cleaned)
        return;
    m_winUsbInEpHex = cleaned;
    emit sourceConfigChanged();
}

void ScopeViewModel::setWinUsbOutEpHex(const QString &hex)
{
    const QString cleaned = hex.trimmed();
    if (m_winUsbOutEpHex == cleaned)
        return;
    m_winUsbOutEpHex = cleaned;
    emit sourceConfigChanged();
}

QString ScopeViewModel::protocolName() const
{
    return m_activeCodec ? m_activeCodec->displayName() : QStringLiteral("EmbPlot (Standard)");
}

QString ScopeViewModel::protocolSpecHint() const
{
    return m_activeCodec ? m_activeCodec->specSummary() : QString();
}

void ScopeViewModel::setProtocolName(const QString &name)
{
    auto next = m_codecRegistry.findByName(name);
    if (!next || next == m_activeCodec)
        return;
    m_activeCodec = std::move(next);
    m_activeCodec->reset();
    m_simSource.setProtocolId(m_activeCodec->id());
    emit sourceConfigChanged();
}

void ScopeViewModel::setPaused(bool p)
{
    if (m_paused == p)
        return;
    m_paused = p;
    emit runtimeStateChanged();
}

void ScopeViewModel::setFollowLive(bool follow)
{
    m_store.setFollowLive(follow);
}

void ScopeViewModel::setAutoGroupMode(bool enabled)
{
    if (m_autoGroupMode == enabled)
        return;
    m_autoGroupMode = enabled;
    saveSourceSettings();
    emit runtimeStateChanged();
    if (m_autoGroupMode && m_store.totalSampleCount() > 0) {
        autoGroupByValueRange();
    } else if (m_autoGroupMode) {
        m_autoGroupPending = true;
    }
}

QString ScopeViewModel::endpointSummary() const
{
    return activeSource()->endpointSummary();
}

quint64 ScopeViewModel::totalFrames() const
{
    return m_activeCodec ? m_activeCodec->decodedFrames() : 0;
}

quint64 ScopeViewModel::crcErrors() const
{
    return m_activeCodec ? m_activeCodec->crcErrors() : m_store.crcErrors();
}

quint64 ScopeViewModel::droppedFrames() const
{
    return m_activeCodec ? m_activeCodec->droppedFrames() : m_store.droppedFrames();
}

QString ScopeViewModel::xWindowText() const
{
    const double win = m_store.xWindowSec();
    if (win < 1.0)
        return QStringLiteral("%1 ms").arg(win * 1000.0, 0, 'f', 1);
    return QStringLiteral("%1 s").arg(win, 0, 'f', 2);
}

void ScopeViewModel::refreshSerialPorts()
{
    m_serialPorts.clear();
    m_serialPortsDisplay.clear();

    const auto ports = DeviceDiscovery::enumerateSerialPorts();
    for (const auto &info : ports) {
        m_serialPorts << info.portName;
        m_serialPortsDisplay << info.displayName;
    }

    if (m_serialPortName.isEmpty() && !m_serialPorts.isEmpty())
        m_serialPortName = m_serialPorts.first();
    else if (!m_serialPorts.isEmpty() && !m_serialPorts.contains(m_serialPortName))
        m_serialPortName = m_serialPorts.first();

    emit serialPortsChanged();
    emit sourceConfigChanged();
}

void ScopeViewModel::refreshUsbHidDevices()
{
    m_hidPaths.clear();
    m_hidDisplays.clear();
    const auto devs = UsbHidTelemetrySource::enumerateDevices(false);
    for (const auto &d : devs) {
        m_hidPaths << d.path;
        m_hidDisplays << d.displayName;
    }
    if (!m_hidPaths.isEmpty() && !m_hidPaths.contains(m_hidDevicePath))
        m_hidDevicePath = m_hidPaths.first();
    else if (m_hidPaths.isEmpty())
        m_hidDevicePath.clear();
    emit usbDevicesChanged();
    emit sourceConfigChanged();
}

void ScopeViewModel::refreshWinUsbDevices()
{
    m_winUsbPaths.clear();
    m_winUsbDisplays.clear();
    const auto devs = WinUsbTelemetrySource::enumerateDevices(m_winUsbCustomGuid);
    for (const auto &d : devs) {
        m_winUsbPaths << d.path;
        m_winUsbDisplays << d.displayName;
    }
    if (!m_winUsbPaths.isEmpty() && !m_winUsbPaths.contains(m_winUsbDevicePath))
        m_winUsbDevicePath = m_winUsbPaths.first();
    else if (m_winUsbPaths.isEmpty())
        m_winUsbDevicePath.clear();
    emit usbDevicesChanged();
    emit sourceConfigChanged();
}

void ScopeViewModel::pickJLinkDll()
{
    if (!m_exportService)
        return;
    const QString p = m_exportService->pickOpenFile(
        QStringLiteral("Select SEGGER JLink_x64.dll"), QStringLiteral("DLL"));
    if (!p.isEmpty())
        setRttDllPath(p);
}

void ScopeViewModel::applyTcpPreset(const QString &presetName)
{
    const QString u = presetName.trimmed().toUpper();
    if (u.contains(QStringLiteral("J-LINK")) || u.contains(QStringLiteral("JLINK"))) {
        m_tcpHost = QStringLiteral("127.0.0.1");
        m_tcpPort = 19021;
    } else if (u.contains(QStringLiteral("OPENOCD"))) {
        m_tcpHost = QStringLiteral("127.0.0.1");
        m_tcpPort = 9090;
    }
    emit sourceConfigChanged();
}

void ScopeViewModel::toggleConnection()
{
    if (m_connected || m_connecting)
        disconnectSource();
    else
        connectSource();
}

void ScopeViewModel::connectSource()
{
    closeReplay();
    disconnectSource();
    if (m_activeCodec)
        m_activeCodec->reset();
    m_lastMetricsFrames = 0;
    if (!m_clock.isValid())
        m_clock.start();

    auto parseHexEp = [](const QString &s) -> uint {
        QString t = s.trimmed();
        if (t.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
            t = t.mid(2);
        bool ok = false;
        const uint v = t.toUInt(&ok, 16);
        return ok ? (v & 0xFFu) : 0u;
    };

    QString activeUsbLabel;
    if (m_sourceType == QStringLiteral("USB HID")) {
        const int idx = m_hidPaths.indexOf(m_hidDevicePath);
        if (idx >= 0 && idx < m_hidDisplays.size())
            activeUsbLabel = m_hidDisplays.at(idx);
    } else if (m_sourceType == QStringLiteral("USB Bulk (WinUSB)")) {
        const int idx = m_winUsbPaths.indexOf(m_winUsbDevicePath);
        if (idx >= 0 && idx < m_winUsbDisplays.size())
            activeUsbLabel = m_winUsbDisplays.at(idx);
    }

    QVariantMap params;
    params.insert(QStringLiteral("portName"), m_serialPortName);
    params.insert(QStringLiteral("baudRate"), m_serialBaudRate);
    params.insert(QStringLiteral("host"), m_tcpHost);
    params.insert(QStringLiteral("port"), m_tcpPort);
    params.insert(QStringLiteral("listenPort"), m_udpListenPort);
    params.insert(QStringLiteral("remoteHost"), m_udpRemoteHost);
    params.insert(QStringLiteral("remotePort"), m_udpRemotePort);
    params.insert(QStringLiteral("feederPipeName"), m_feederPipeName);
    params.insert(QStringLiteral("feederUdpPort"), m_feederUdpPort);
    // If another tool (e.g. Serial / RTT console) already opened the shared J-Link probe,
    // inherit its active MCU / Interface / Speed / RTT Address seamlessly so the user only picks the RTT channel!
    bool attachingSharedRtt = false;
    if (m_sourceType == QStringLiteral("J-Link RTT (Native)") && JLinkSessionHub::instance().isSessionConnected()) {
        attachingSharedRtt = true;
        const QString hubDev = JLinkSessionHub::instance().activeDevice();
        const QString hubIf = JLinkSessionHub::instance().activeInterface();
        const int hubSpd = JLinkSessionHub::instance().activeSpeedKhz();
        const QString hubAddr = JLinkSessionHub::instance().activeRttAddress();
        if (!hubDev.isEmpty()) m_rttDevice = hubDev;
        if (!hubIf.isEmpty()) m_rttInterface = hubIf;
        if (hubSpd >= 10) m_rttSpeedKhz = hubSpd;
        m_rttAddress = hubAddr;
        emit sourceConfigChanged();
    }

    // Native J-Link RTT params
    params.insert(QStringLiteral("device"), m_rttDevice);
    params.insert(QStringLiteral("interface"), m_rttInterface);
    params.insert(QStringLiteral("speedKhz"), m_rttSpeedKhz);
    params.insert(QStringLiteral("upChannel"), m_rttUpChannel);
    params.insert(QStringLiteral("downChannel"), m_rttDownChannel);
    params.insert(QStringLiteral("rttAddress"), m_rttAddress);
    params.insert(QStringLiteral("dllPath"), m_rttDllPath);
    // Native USB HID & WinUSB params
    params.insert(QStringLiteral("devicePath"),
                  m_sourceType == QStringLiteral("USB HID") ? m_hidDevicePath : m_winUsbDevicePath);
    params.insert(QStringLiteral("displayLabel"), activeUsbLabel);
    params.insert(QStringLiteral("stripReportId"), m_hidStripReportId);
    params.insert(QStringLiteral("txReportId"), m_hidTxReportId);
    params.insert(QStringLiteral("interfaceIndex"), m_winUsbInterfaceIndex);
    params.insert(QStringLiteral("inEndpoint"), parseHexEp(m_winUsbInEpHex));
    params.insert(QStringLiteral("outEndpoint"), parseHexEp(m_winUsbOutEpHex));
    params.insert(QStringLiteral("protocol"), m_activeCodec ? m_activeCodec->id() : QStringLiteral("embplot"));

    const bool isAsyncSource = (m_sourceType == QStringLiteral("TCP / RTT Bridge")
                                || (m_sourceType == QStringLiteral("J-Link RTT (Native)") && !attachingSharedRtt));
    if (isAsyncSource) {
        m_connecting = true;
        emit runtimeStateChanged();
    }

    QString err;
    if (!activeSource()->open(params, &err)) {
        m_connecting = false;
        emit runtimeStateChanged();
        setStatus(err.isEmpty() ? QStringLiteral("Failed to open source") : err, true);
        return;
    }

    if (m_sourceType == QStringLiteral("TCP / RTT Bridge"))
        setStatus(QStringLiteral("Connecting to %1:%2...").arg(m_tcpHost).arg(m_tcpPort), false);
    else if (m_sourceType == QStringLiteral("J-Link RTT (Native)"))
        setStatus(attachingSharedRtt
                      ? QStringLiteral("Shared J-Link RTT · %1 · Ch%2").arg(m_rttDevice).arg(m_rttUpChannel)
                      : QStringLiteral("Connecting J-Link RTT (%1 · %2 %3kHz · Ch%4)...")
                            .arg(m_rttDevice, m_rttInterface).arg(m_rttSpeedKhz).arg(m_rttUpChannel), false);
    else if (m_sourceType == QStringLiteral("Local Feeder"))
        setStatus(QStringLiteral("Listening on \\\\.\\pipe\\%1 & UDP 127.0.0.1:%2").arg(m_feederPipeName).arg(m_feederUdpPort), false);
    else
        setStatus(QStringLiteral("Streaming from %1").arg(endpointSummary()), false);
}

void ScopeViewModel::disconnectSource()
{
    flushPendingRx();
    m_rxFlushTimer.stop();
    m_rxPending.clear();
    autoSaveCaptureIfNeeded(false);

    m_serialSource.close();
    m_jlinkRttSource.close();
    m_tcpSource.close();
    m_usbHidSource.close();
    m_winUsbSource.close();
    m_udpSource.close();
    m_feederSource.close();
    m_simSource.close();
    if (m_connected || m_connecting) {
        m_connected = false;
        m_connecting = false;
        emit runtimeStateChanged();
    }
}

void ScopeViewModel::requestSchemaSync()
{
    if (!m_connected) {
        setStatus(QStringLiteral("Connect a source before requesting Schema Sync"), true);
        return;
    }
    const QByteArray frame = EmbPlotCodec::encodeSync(EmbPlotProto::SyncRequestSchema, 0xFF, 0, true);
    QString err;
    if (!activeSource()->sendBytes(frame, &err)) {
        setStatus(err.isEmpty() ? QStringLiteral("Failed to send Schema Sync") : err, true);
        return;
    }
    setStatus(QStringLiteral("Sent EmbPlot SYNC (RequestSchema)"), false);
}

void ScopeViewModel::copyFeederSnippet()
{
    if (!m_clipboard)
        return;
    const QString snippet = QStringLiteral("python sdk/embplot_py/embplot.py --demo --udp %1").arg(m_feederUdpPort);
    m_clipboard->copyText(snippet);
    setStatus(QStringLiteral("Copied demo feeder command: %1").arg(snippet), false);
}

QVariantList ScopeViewModel::externalCodecsList() const
{
    QVariantList out;
    for (const auto &e : m_externalCodecs) {
        out.append(QVariantMap{
            { QStringLiteral("id"), e.id },
            { QStringLiteral("name"), e.name },
            { QStringLiteral("kind"), e.kind },
            { QStringLiteral("path"), e.path }
        });
    }
    return out;
}

void ScopeViewModel::scanExternalCodecs()
{
    auto scanDir = [this](const QString &dirPath) {
        QDir d(dirPath);
        if (!d.exists())
            return;
        const QFileInfoList files = d.entryInfoList(
            QStringList{ QStringLiteral("*.json"), QStringLiteral("*.dll") }, QDir::Files);
        for (const QFileInfo &fi : files)
            loadExternalCodecFromPath(fi.absoluteFilePath());
    };

    scanDir(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("plugins/codecs")));
    const QString userBase = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    scanDir(QDir(userBase).filePath(QStringLiteral("plugins/codecs")));

    QSettings s;
    const QStringList saved = s.value(QStringLiteral("Scope/ExternalCodecs")).toStringList();
    for (const QString &p : saved) {
        if (QFileInfo::exists(p))
            loadExternalCodecFromPath(p);
    }
}

void ScopeViewModel::pickAndLoadExternalCodec()
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(
        QStringLiteral("Load Protocol Codec (.json template or C-ABI .dll)"),
        QStringLiteral("CODEC"));
    if (!path.isEmpty())
        loadExternalCodecFromPath(path);
}

bool ScopeViewModel::loadExternalCodecFromPath(const QString &filePath)
{
    const QFileInfo fi(filePath);
    if (!fi.exists()) {
        setStatus(QStringLiteral("Codec file not found: %1").arg(filePath), true);
        return false;
    }

    const QString ext = fi.suffix().toLower();
    std::shared_ptr<IProtocolCodec> codec;
    QString kindLabel;
    QString err;

    if (ext == QStringLiteral("json")) {
        codec = DeclarativeJsonCodec::loadFromFile(fi.absoluteFilePath(), &err);
        kindLabel = QStringLiteral("JSON");
    } else if (ext == QStringLiteral("dll")) {
        codec = NativeDllCodec::loadFromFile(fi.absoluteFilePath(), &err);
        kindLabel = QStringLiteral("C-ABI DLL");
    } else {
        setStatus(QStringLiteral("Unsupported codec format '.%1' (use .json or .dll)").arg(ext), true);
        return false;
    }

    if (!codec) {
        setStatus(err.isEmpty() ? QStringLiteral("Failed to load external codec") : err, true);
        return false;
    }

    const QString cid = codec->id();
    const QString cname = codec->displayName();
    m_codecRegistry.registerCodec(codec);

    bool updated = false;
    for (auto &e : m_externalCodecs) {
        if (e.id == cid) {
            e.name = cname;
            e.kind = kindLabel;
            e.path = fi.absoluteFilePath();
            updated = true;
            break;
        }
    }
    if (!updated)
        m_externalCodecs.push_back({ cid, cname, kindLabel, fi.absoluteFilePath() });

    QSettings s;
    QStringList saved = s.value(QStringLiteral("Scope/ExternalCodecs")).toStringList();
    if (!saved.contains(fi.absoluteFilePath())) {
        saved << fi.absoluteFilePath();
        s.setValue(QStringLiteral("Scope/ExternalCodecs"), saved);
    }

    emit protocolsChanged();
    setStatus(QStringLiteral("Loaded %1 codec: %2").arg(kindLabel, cname), false);
    return true;
}

bool ScopeViewModel::removeExternalCodec(const QString &codecId)
{
    if (m_activeCodec && m_activeCodec->id() == codecId) {
        m_activeCodec = m_codecRegistry.findById(QStringLiteral("embplot"));
        emit sourceConfigChanged();
    }

    QString removedPath;
    for (int i = 0; i < m_externalCodecs.size(); ++i) {
        if (m_externalCodecs.at(i).id == codecId) {
            removedPath = m_externalCodecs.at(i).path;
            m_externalCodecs.removeAt(i);
            break;
        }
    }

    const bool removed = m_codecRegistry.unregisterCodec(codecId);
    if (!removedPath.isEmpty()) {
        QSettings s;
        QStringList saved = s.value(QStringLiteral("Scope/ExternalCodecs")).toStringList();
        saved.removeAll(removedPath);
        s.setValue(QStringLiteral("Scope/ExternalCodecs"), saved);
    }

    if (removed) {
        emit protocolsChanged();
        setStatus(QStringLiteral("Removed external codec: %1").arg(codecId), false);
    }
    return removed;
}

void ScopeViewModel::onRawBytesReceived(const QByteArray &data)
{
    if (m_paused || !m_activeCodec || data.isEmpty())
        return;
    m_rxPending.append(data);
    if (m_rxPending.size() >= 65536) {
        m_rxFlushTimer.stop();
        flushPendingRx();
    } else if (!m_rxFlushTimer.isActive()) {
        m_rxFlushTimer.start();
    }
}

void ScopeViewModel::flushPendingRx()
{
    if (m_rxPending.isEmpty() || m_paused || !m_activeCodec) {
        m_rxPending.clear();
        return;
    }
    if (!m_clock.isValid())
        m_clock.start();
    const double nowSec = static_cast<double>(m_clock.elapsed()) / 1000.0;
    QByteArray batch;
    batch.swap(m_rxPending);
    const int beforeSamples = m_store.totalSampleCount();
    m_activeCodec->feed(batch, nowSec, m_store);
    if (m_store.totalSampleCount() > beforeSamples)
        m_captureDirty = true;
}

void ScopeViewModel::onSourceConnectedChanged(bool isConn)
{
    const bool changed = (m_connected != isConn) || m_connecting;
    m_connected = isConn;
    m_connecting = false;
    if (!changed)
        return;

    if (isConn) {
        if (!m_clock.isValid())
            m_clock.start();
        setStatus(QStringLiteral("Connected: %1").arg(endpointSummary()), false);
        // Auto-request schema on connect for EmbPlot over J-Link RTT / TCP bridge
        if (m_activeCodec && m_activeCodec->id() == QStringLiteral("embplot")
            && (m_sourceType == QStringLiteral("J-Link RTT (Native)")
                || m_sourceType == QStringLiteral("TCP / RTT Bridge"))) {
            const QByteArray syncFrame = EmbPlotCodec::encodeSync(EmbPlotProto::SyncRequestSchema, 0xFF, 0, true);
            activeSource()->sendBytes(syncFrame, nullptr);
        }
    } else {
        flushPendingRx();
        m_rxFlushTimer.stop();
        m_rxPending.clear();
        m_sampleRateHz = 0.0;
        autoSaveCaptureIfNeeded(false);
        if (!m_statusIsError)
            setStatus(QStringLiteral("Disconnected"), false);
    }
    emit runtimeStateChanged();
    emit metricsChanged();
}

void ScopeViewModel::onSourceError(const QString &err)
{
    if (m_connecting) {
        m_connecting = false;
        emit runtimeStateChanged();
    }
    if (!m_connected && m_sourceType == QStringLiteral("J-Link RTT (Native)"))
        m_jlinkRttSource.close();
    setStatus(err, true);
}

void ScopeViewModel::onMetricsTimer()
{
    const quint64 nowFrames = totalFrames();
    const quint64 delta = (nowFrames >= m_lastMetricsFrames) ? (nowFrames - m_lastMetricsFrames) : 0;
    m_lastMetricsFrames = nowFrames;
    const double nextHz = m_connected ? (static_cast<double>(delta) * 4.0) : 0.0; // 250ms timer -> *4 = Hz
    const bool hzChanged = (std::abs(nextHz - m_sampleRateHz) > 0.05);
    m_sampleRateHz = nextHz;

    if (m_connected || delta > 0 || hzChanged)
        emit metricsChanged();
    // Emit liveValuesChanged instead of structureViewChanged so QML Repeaters are NEVER rebuilt during drag!
    if (m_connected && !m_paused && !m_store.channels().isEmpty()) {
        m_latestTextsDirty = true;
        emit liveValuesChanged();
        if (m_autoGroupMode) {
            const int curCh = m_store.channels().size();
            if (curCh != m_autoGroupChannelCount) {
                m_autoGroupChannelCount = curCh;
                m_autoGroupPending = true;
            }
            if (m_autoGroupPending && m_store.totalSampleCount() >= 25) {
                m_autoGroupPending = false;
                m_store.autoGroupByValueRange();
            }
        }
    }
}

void ScopeViewModel::clearWaveforms()
{
    m_rxPending.clear();
    m_captureDirty = false;
    m_store.clearData();
    m_store.clearAnchor();
    m_clock.restart();
    m_lastMetricsFrames = totalFrames();
    m_latestTextsDirty = true;
    setStatus(QStringLiteral("Waveforms cleared"), false);
    emit metricsChanged();
    emit liveValuesChanged();
}

void ScopeViewModel::setAllChannelsVisible(bool visible, const QString &nameFilter)
{
    m_store.setAllChannelsVisible(visible, nameFilter);
}

QVariantMap ScopeViewModel::computeChannelFft(int channelIndex,
                                              bool visibleRangeOnly,
                                              bool hannWindow,
                                              bool removeDc) const
{
    return ScopeFft::compute(m_store, channelIndex, visibleRangeOnly, hannWindow, removeDc);
}

void ScopeViewModel::resetAllAxes()
{
    m_store.resetAllAxes();
}

void ScopeViewModel::zoomX(double factor)
{
    const double mid = (m_store.xMin() + m_store.xMax()) * 0.5;
    m_store.zoomXAt(mid, factor);
}

int ScopeViewModel::addGroup(const QString &name, bool asLogic)
{
    return m_store.addGroup(name, asLogic ? ScopeGroupKind::LogicTracks : ScopeGroupKind::AnalogPlot);
}

void ScopeViewModel::renameGroup(int groupId, const QString &name)
{
    m_store.renameGroup(groupId, name);
}

void ScopeViewModel::removeGroup(int groupId)
{
    m_store.removeGroup(groupId);
}

void ScopeViewModel::moveGroup(int sourceGroupId, int targetGroupId)
{
    m_store.moveGroup(sourceGroupId, targetGroupId);
}

void ScopeViewModel::setGroupLogicMode(int groupId, bool isLogic)
{
    m_store.setGroupKind(groupId, isLogic ? ScopeGroupKind::LogicTracks : ScopeGroupKind::AnalogPlot);
}

void ScopeViewModel::setGroupAutoY(int groupId, bool autoY)
{
    m_store.setGroupAutoY(groupId, autoY);
}

void ScopeViewModel::setGroupCollapsed(int groupId, bool collapsed)
{
    m_store.setGroupCollapsed(groupId, collapsed);
}

void ScopeViewModel::soloGroup(int groupId)
{
    m_store.soloGroup(groupId);
}

void ScopeViewModel::moveChannelToGroup(int channelIndex, int targetGroupId)
{
    m_store.moveChannelToGroup(channelIndex, targetGroupId);
    if (m_autoGroupMode) {
        m_autoGroupMode = false;
        emit runtimeStateChanged();
    }
}

int ScopeViewModel::createGroupWithChannel(int channelIndex, const QString &name)
{
    const int gid = m_store.createGroupWithChannel(channelIndex, name);
    if (gid > 0) {
        if (m_autoGroupMode) {
            m_autoGroupMode = false;
            emit runtimeStateChanged();
        }
        setStatus(QStringLiteral("Created new group for channel"), false);
    }
    return gid;
}

void ScopeViewModel::setChannelVisible(int channelIndex, bool visible)
{
    m_store.setChannelVisible(channelIndex, visible);
}

void ScopeViewModel::soloGroupChannel(int groupId, int channelIndex)
{
    m_store.soloGroupChannel(groupId, channelIndex);
}

void ScopeViewModel::setChannelName(int channelIndex, const QString &name)
{
    m_store.setChannelName(channelIndex, name);
}

void ScopeViewModel::setChannelColor(int channelIndex, const QString &hexColor)
{
    m_store.setChannelColor(channelIndex, hexColor);
}

void ScopeViewModel::setChannelScaleOffset(int channelIndex, double scale, double offset)
{
    m_store.setChannelScaleOffset(channelIndex, scale, offset);
}

void ScopeViewModel::applySmartMotorGrouping()
{
    m_store.applySmartMotorGrouping();
    setStatus(QStringLiteral("Applied motor layout (Current / Speed / Bus & Temp / Logic)"), false);
}

void ScopeViewModel::autoGroupByValueRange()
{
    if (m_store.channels().isEmpty()) {
        setStatus(QStringLiteral("No channels to group yet"), false);
        return;
    }
    m_store.autoGroupByValueRange();
    setStatus(QStringLiteral("Auto-grouped %1 channel(s) into %2 range-matched group(s)")
                  .arg(m_store.channels().size())
                  .arg(m_store.groups().size()), false);
}

QVariantMap ScopeViewModel::channelLatestTexts() const
{
    if (!m_latestTextsDirty)
        return m_cachedLatestTexts;

    QVariantMap out;
    const auto &chs = m_store.channels();
    const bool usePlaybackPos = m_store.hasPlaybackLimit();
    for (int i = 0; i < chs.size(); ++i) {
        out.insert(QString::number(chs.at(i).index),
                   usePlaybackPos ? m_store.channelFormattedAtTime(i, m_replayPositionSec)
                                  : m_store.channelLatestFormatted(i));
    }
    m_cachedLatestTexts = out;
    m_latestTextsDirty = false;
    return m_cachedLatestTexts;
}

QVariantList ScopeViewModel::groupsList() const
{
    QVariantList out;
    for (const ScopeGroup &g : m_store.groups()) {
        QVariantMap gm;
        gm.insert(QStringLiteral("id"), g.id);
        gm.insert(QStringLiteral("name"), g.name);
        gm.insert(QStringLiteral("isLogic"), g.kind == ScopeGroupKind::LogicTracks);
        gm.insert(QStringLiteral("autoY"), g.autoY);
        gm.insert(QStringLiteral("yMin"), g.yMin);
        gm.insert(QStringLiteral("yMax"), g.yMax);
        gm.insert(QStringLiteral("collapsed"), g.collapsed);

        QVariantList chList;
        for (const ScopeChannel &ch : m_store.channels()) {
            if (ch.groupId != g.id)
                continue;
            QVariantMap cm;
            cm.insert(QStringLiteral("index"), ch.index);
            cm.insert(QStringLiteral("streamId"), static_cast<int>(ch.streamId));
            cm.insert(QStringLiteral("kind"),
                      ch.kind == ScopeChannelKind::Logic ? QStringLiteral("L")
                      : (ch.kind == ScopeChannelKind::State ? QStringLiteral("S") : QStringLiteral("A")));
            cm.insert(QStringLiteral("name"), ch.name);
            cm.insert(QStringLiteral("unit"), ch.unit);
            cm.insert(QStringLiteral("color"), ch.color.name(QColor::HexRgb));
            cm.insert(QStringLiteral("groupId"), ch.groupId);
            cm.insert(QStringLiteral("visible"), ch.visible);
            cm.insert(QStringLiteral("scale"), ch.scale);
            cm.insert(QStringLiteral("offset"), ch.offset);
            cm.insert(QStringLiteral("latestText"), m_store.channelLatestFormatted(ch.index));
            chList.append(cm);
        }
        gm.insert(QStringLiteral("channels"), chList);
        out.append(gm);
    }
    return out;
}

QVariantList ScopeViewModel::channelsList() const
{
    QVariantList out;
    for (const ScopeChannel &ch : m_store.channels()) {
        QVariantMap cm;
        cm.insert(QStringLiteral("index"), ch.index);
        cm.insert(QStringLiteral("streamId"), static_cast<int>(ch.streamId));
        cm.insert(QStringLiteral("kind"),
                  ch.kind == ScopeChannelKind::Logic ? QStringLiteral("L")
                  : (ch.kind == ScopeChannelKind::State ? QStringLiteral("S") : QStringLiteral("A")));
        cm.insert(QStringLiteral("name"), ch.name);
        cm.insert(QStringLiteral("unit"), ch.unit);
        cm.insert(QStringLiteral("color"), ch.color.name(QColor::HexRgb));
        cm.insert(QStringLiteral("groupId"), ch.groupId);
        cm.insert(QStringLiteral("visible"), ch.visible);
        cm.insert(QStringLiteral("scale"), ch.scale);
        cm.insert(QStringLiteral("offset"), ch.offset);
        cm.insert(QStringLiteral("latestText"), m_store.channelLatestFormatted(ch.index));
        out.append(cm);
    }
    return out;
}

QVariantList ScopeViewModel::commandsList() const
{
    QVariantList out;
    const auto &cmds = m_store.commands();
    for (int i = 0; i < cmds.size(); ++i) {
        const ScopeCommand &c = cmds.at(i);
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("name"), c.name);
        m.insert(QStringLiteral("commandTemplate"), c.commandTemplate);
        m.insert(QStringLiteral("asHex"), c.asHex);
        m.insert(QStringLiteral("hasParam"), c.hasParam);
        m.insert(QStringLiteral("value"), c.value);
        m.insert(QStringLiteral("minVal"), c.minVal);
        m.insert(QStringLiteral("maxVal"), c.maxVal);
        m.insert(QStringLiteral("step"), c.step);
        m.insert(QStringLiteral("decimals"), c.decimals);
        out.append(m);
    }
    return out;
}

QByteArray ScopeViewModel::buildCommandPayload(const QString &text, bool asHex, bool *ok, QString *err)
{
    if (asHex) {
        bool hexOk = false;
        const QByteArray bytes = ProtocolUtils::parseHexPayload(text, &hexOk);
        if (!hexOk) {
            if (ok) *ok = false;
            if (err) *err = QStringLiteral("Invalid HEX command: %1").arg(text);
            return {};
        }
        if (ok) *ok = true;
        return bytes;
    }

    QString expanded = text;
    expanded.replace(QStringLiteral("\\r"), QStringLiteral("\r"));
    expanded.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
    expanded.replace(QStringLiteral("\\t"), QStringLiteral("\t"));
    if (ok) *ok = true;
    return expanded.toUtf8();
}

void ScopeViewModel::sendCommand(int index)
{
    const auto &cmds = m_store.commands();
    if (index < 0 || index >= cmds.size())
        return;
    const ScopeCommand &c = cmds.at(index);
    QString rendered = c.commandTemplate;
    if (c.hasParam) {
        const QString valStr = QString::number(c.value, 'f', c.decimals);
        rendered.replace(QStringLiteral("{val}"), valStr, Qt::CaseInsensitive);
    }
    sendRawCommand(rendered, c.asHex);
}

bool ScopeViewModel::sendRawCommand(const QString &text, bool asHex)
{
    if (!m_connected) {
        setStatus(QStringLiteral("Connect a data source before sending commands"), true);
        return false;
    }
    bool ok = false;
    QString err;
    const QByteArray payload = buildCommandPayload(text, asHex, &ok, &err);
    if (!ok || payload.isEmpty()) {
        setStatus(err.isEmpty() ? QStringLiteral("Empty command") : err, true);
        return false;
    }
    if (!activeSource()->sendBytes(payload, &err)) {
        setStatus(err.isEmpty() ? QStringLiteral("Failed to send command") : err, true);
        return false;
    }
    setStatus(QStringLiteral("Sent: %1").arg(asHex ? ProtocolUtils::formatHex(payload) : text.trimmed()), false);
    return true;
}

void ScopeViewModel::addCommand(const QString &name, const QString &tpl, bool asHex,
                                bool hasParam, double value, double minVal, double maxVal,
                                double step, int decimals)
{
    ScopeCommand cmd;
    cmd.name = name.trimmed().isEmpty() ? QStringLiteral("Custom Cmd") : name.trimmed();
    cmd.commandTemplate = tpl;
    cmd.asHex = asHex;
    cmd.hasParam = hasParam;
    cmd.minVal = qMin(minVal, maxVal);
    cmd.maxVal = qMax(minVal, maxVal);
    cmd.value = qBound(cmd.minVal, value, cmd.maxVal);
    cmd.step = qMax(1e-4, step);
    cmd.decimals = qBound(0, decimals, 5);
    m_store.addCommand(cmd);
}

void ScopeViewModel::updateCommand(int index, const QString &name, const QString &tpl, bool asHex,
                                   bool hasParam, double value, double minVal, double maxVal,
                                   double step, int decimals)
{
    ScopeCommand cmd;
    cmd.name = name.trimmed().isEmpty() ? QStringLiteral("Custom Cmd") : name.trimmed();
    cmd.commandTemplate = tpl;
    cmd.asHex = asHex;
    cmd.hasParam = hasParam;
    cmd.minVal = qMin(minVal, maxVal);
    cmd.maxVal = qMax(minVal, maxVal);
    cmd.value = qBound(cmd.minVal, value, cmd.maxVal);
    cmd.step = qMax(1e-4, step);
    cmd.decimals = qBound(0, decimals, 5);
    m_store.updateCommand(index, cmd);
}

void ScopeViewModel::setCommandValue(int index, double value, bool sendImmediately)
{
    m_store.setCommandValue(index, value);
    if (sendImmediately && m_connected)
        sendCommand(index);
}

void ScopeViewModel::removeCommand(int index)
{
    m_store.removeCommand(index);
}

QVariantMap ScopeViewModel::currentTransportMeta() const
{
    QVariantMap m;
    m.insert(QStringLiteral("sourceType"), m_sourceType);
    m.insert(QStringLiteral("protocol"), protocolName());
    m.insert(QStringLiteral("serialPortName"), m_serialPortName);
    m.insert(QStringLiteral("serialBaudRate"), m_serialBaudRate);
    m.insert(QStringLiteral("tcpHost"), m_tcpHost);
    m.insert(QStringLiteral("tcpPort"), m_tcpPort);
    m.insert(QStringLiteral("udpListenPort"), m_udpListenPort);
    m.insert(QStringLiteral("udpRemoteHost"), m_udpRemoteHost);
    m.insert(QStringLiteral("udpRemotePort"), m_udpRemotePort);
    m.insert(QStringLiteral("feederPipeName"), m_feederPipeName);
    m.insert(QStringLiteral("feederUdpPort"), m_feederUdpPort);
    m.insert(QStringLiteral("rttDevice"), m_rttDevice);
    m.insert(QStringLiteral("rttInterface"), m_rttInterface);
    m.insert(QStringLiteral("rttSpeedKhz"), m_rttSpeedKhz);
    m.insert(QStringLiteral("rttUpChannel"), m_rttUpChannel);
    m.insert(QStringLiteral("rttDownChannel"), m_rttDownChannel);
    m.insert(QStringLiteral("rttAddress"), m_rttAddress);
    m.insert(QStringLiteral("hidStripReportId"), m_hidStripReportId);
    m.insert(QStringLiteral("hidTxReportId"), m_hidTxReportId);
    m.insert(QStringLiteral("winUsbCustomGuid"), m_winUsbCustomGuid);
    m.insert(QStringLiteral("winUsbInterfaceIndex"), m_winUsbInterfaceIndex);
    m.insert(QStringLiteral("winUsbInEpHex"), m_winUsbInEpHex);
    m.insert(QStringLiteral("winUsbOutEpHex"), m_winUsbOutEpHex);
    return m;
}

void ScopeViewModel::applyTransportMeta(const QVariantMap &meta)
{
    if (meta.isEmpty())
        return;
    if (meta.contains(QStringLiteral("sourceType")))
        setSourceType(meta.value(QStringLiteral("sourceType")).toString());
    if (meta.contains(QStringLiteral("protocol")))
        setProtocolName(meta.value(QStringLiteral("protocol")).toString());
    if (meta.contains(QStringLiteral("serialPortName")))
        setSerialPortName(meta.value(QStringLiteral("serialPortName")).toString());
    if (meta.contains(QStringLiteral("serialBaudRate")))
        setSerialBaudRate(meta.value(QStringLiteral("serialBaudRate"), 115200).toInt());
    if (meta.contains(QStringLiteral("tcpHost")))
        setTcpHost(meta.value(QStringLiteral("tcpHost")).toString());
    if (meta.contains(QStringLiteral("tcpPort")))
        setTcpPort(meta.value(QStringLiteral("tcpPort"), 19021).toInt());
    if (meta.contains(QStringLiteral("udpListenPort")))
        setUdpListenPort(meta.value(QStringLiteral("udpListenPort"), 9000).toInt());
    if (meta.contains(QStringLiteral("udpRemoteHost")))
        setUdpRemoteHost(meta.value(QStringLiteral("udpRemoteHost")).toString());
    if (meta.contains(QStringLiteral("udpRemotePort")))
        setUdpRemotePort(meta.value(QStringLiteral("udpRemotePort"), 9001).toInt());
    if (meta.contains(QStringLiteral("feederPipeName")))
        setFeederPipeName(meta.value(QStringLiteral("feederPipeName")).toString());
    if (meta.contains(QStringLiteral("feederUdpPort")))
        setFeederUdpPort(meta.value(QStringLiteral("feederUdpPort"), 19520).toInt());
    if (meta.contains(QStringLiteral("rttDevice")))
        setRttDevice(meta.value(QStringLiteral("rttDevice")).toString());
    if (meta.contains(QStringLiteral("rttInterface")))
        setRttInterface(meta.value(QStringLiteral("rttInterface")).toString());
    if (meta.contains(QStringLiteral("rttSpeedKhz")))
        setRttSpeedKhz(meta.value(QStringLiteral("rttSpeedKhz"), 4000).toInt());
    if (meta.contains(QStringLiteral("rttUpChannel")))
        setRttUpChannel(meta.value(QStringLiteral("rttUpChannel"), 1).toInt());
    if (meta.contains(QStringLiteral("rttDownChannel")))
        setRttDownChannel(meta.value(QStringLiteral("rttDownChannel"), 0).toInt());
    if (meta.contains(QStringLiteral("rttAddress")))
        setRttAddress(meta.value(QStringLiteral("rttAddress")).toString());
    if (meta.contains(QStringLiteral("hidStripReportId")))
        setHidStripReportId(meta.value(QStringLiteral("hidStripReportId"), true).toBool());
    if (meta.contains(QStringLiteral("hidTxReportId")))
        setHidTxReportId(meta.value(QStringLiteral("hidTxReportId"), 0).toInt());
    if (meta.contains(QStringLiteral("winUsbCustomGuid")))
        setWinUsbCustomGuid(meta.value(QStringLiteral("winUsbCustomGuid")).toString());
    if (meta.contains(QStringLiteral("winUsbInterfaceIndex")))
        setWinUsbInterfaceIndex(meta.value(QStringLiteral("winUsbInterfaceIndex"), 0).toInt());
    if (meta.contains(QStringLiteral("winUsbInEpHex")))
        setWinUsbInEpHex(meta.value(QStringLiteral("winUsbInEpHex")).toString());
    if (meta.contains(QStringLiteral("winUsbOutEpHex")))
        setWinUsbOutEpHex(meta.value(QStringLiteral("winUsbOutEpHex")).toString());
}

void ScopeViewModel::exportProfile()
{
    if (!m_exportService)
        return;
    const QString suggested = m_exportService->buildSuggestedFileName(QStringLiteral("wavescope_profile"), QString(), QStringLiteral("JSON"));
    const QString outPath = m_exportService->pickSaveFile(QStringLiteral("Export WaveScope Profile (.json)"), suggested, QStringLiteral("JSON"));
    if (outPath.isEmpty())
        return;

    const QByteArray payload = QJsonDocument(m_store.toProfileJson(currentTransportMeta())).toJson(QJsonDocument::Indented);
    m_exportService->writeAsync(
        outPath,
        [payload]() { return payload; },
        [this](bool ok, const QString &path, const QString &err) {
            setStatus(ok ? QStringLiteral("Profile saved: %1").arg(QFileInfo(path).fileName())
                         : QStringLiteral("Save profile failed: %1").arg(err), !ok);
        });
}

void ScopeViewModel::importProfile()
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(QStringLiteral("Import WaveScope Profile (.json)"), QStringLiteral("JSON"));
    if (!path.isEmpty())
        importProfileFromUrl(path);
}

void ScopeViewModel::importProfileFromUrl(const QString &pathOrUrl)
{
    QString local = pathOrUrl.trimmed();
    if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl u(local);
        if (u.isLocalFile())
            local = u.toLocalFile();
    }
    QFile f(local);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatus(QStringLiteral("Cannot open profile: %1").arg(f.errorString()), true);
        return;
    }
    const QByteArray raw = f.readAll();
    f.close();

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        setStatus(QStringLiteral("Invalid JSON profile: %1").arg(parseErr.errorString()), true);
        return;
    }

    QVariantMap transportMeta;
    QString err;
    if (!m_store.loadProfileJson(doc.object(), &transportMeta, &err)) {
        setStatus(err, true);
        return;
    }
    applyTransportMeta(transportMeta);
    setStatus(QStringLiteral("Loaded profile: %1").arg(QFileInfo(local).fileName()), false);
}

void ScopeViewModel::exportCsv()
{
    if (!m_exportService || m_store.totalSampleCount() == 0)
        return;
    const QString suggested = m_exportService->buildSuggestedFileName(QStringLiteral("waveform"), QString(), QStringLiteral("CSV"));
    const QString outPath = m_exportService->pickSaveFile(QStringLiteral("Export Waveform Data (CSV)"), suggested, QStringLiteral("CSV"));
    if (outPath.isEmpty())
        return;

    auto snap = std::make_shared<ScopeDataStore::CaptureSnapshot>(m_store.takeCaptureSnapshot());
    m_exportService->writeAsync(
        outPath,
        [snap]() { return ScopeDataStore::buildCsvExportFromSnapshot(*snap); },
        [this](bool ok, const QString &path, const QString &err) {
            setStatus(ok ? QStringLiteral("Exported CSV: %1").arg(QFileInfo(path).fileName())
                         : QStringLiteral("Export failed: %1").arg(err), !ok);
        });
}

void ScopeViewModel::saveCapture()
{
    if (!m_exportService || m_store.totalSampleCount() == 0) {
        setStatus(QStringLiteral("No captured waveform data to save"), true);
        return;
    }
    const QString suggested = m_exportService->buildSuggestedFileName(QStringLiteral("wavescope_capture"), QString(), QStringLiteral("EMBCAP"));
    const QString outPath = m_exportService->pickSaveFile(QStringLiteral("Save Waveform Capture (.embcap / .csv)"),
                                                          suggested, QStringLiteral("EMBCAP"));
    if (outPath.isEmpty())
        return;

    const bool asCsv = outPath.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive);
    auto snap = std::make_shared<ScopeDataStore::CaptureSnapshot>(m_store.takeCaptureSnapshot());
    m_exportService->writeAsync(
        outPath,
        [snap, asCsv]() {
            return asCsv ? ScopeDataStore::buildCsvExportFromSnapshot(*snap)
                         : ScopeDataStore::buildCaptureArchiveFromSnapshot(*snap);
        },
        [this](bool ok, const QString &path, const QString &err) {
            if (ok)
                m_captureDirty = false;
            setStatus(ok ? QStringLiteral("Saved capture: %1 (%2 KB)")
                               .arg(QFileInfo(path).fileName())
                               .arg(QFileInfo(path).size() / 1024.0, 0, 'f', 1)
                         : QStringLiteral("Save capture failed: %1").arg(err), !ok);
        },
        !asCsv);
}

void ScopeViewModel::loadCapture()
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(QStringLiteral("Load Waveform Capture for Replay (.embcap / .csv)"),
                                                       QStringLiteral("EMBCAP"));
    if (!path.isEmpty())
        loadCaptureFromUrl(path);
}

bool ScopeViewModel::loadCaptureFromUrl(const QString &pathOrUrl)
{
    QString local = pathOrUrl.trimmed();
    if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl u(local);
        if (u.isLocalFile())
            local = u.toLocalFile();
    }
    QFile f(local);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatus(QStringLiteral("Cannot open capture: %1").arg(f.errorString()), true);
        return false;
    }
    const QByteArray raw = f.readAll();
    f.close();

    if (m_connected)
        disconnectSource();
    m_replayTimer.stop();
    m_replayPlaying = false;

    QString err;
    bool ok = false;
    const bool isEmbcap = raw.startsWith("EMBCAP01") || local.endsWith(QStringLiteral(".embcap"), Qt::CaseInsensitive);
    if (isEmbcap)
        ok = m_store.loadCaptureArchive(raw, &err);
    else
        ok = m_store.loadCsvCapture(raw, &err);

    if (!ok) {
        setStatus(err.isEmpty() ? QStringLiteral("Failed to load capture") : err, true);
        return false;
    }

    // CSV files carry no group metadata — automatically cluster channels by value range
    if (!isEmbcap && m_store.channels().size() > 1)
        m_store.autoGroupByValueRange();

    m_replayLoaded = true;
    m_replayFileName = QFileInfo(local).fileName();
    m_replayStartSec = m_store.earliestTimeSec();
    m_replayEndSec = m_store.hasAnySamples() ? m_store.latestTimeSec() : (m_replayStartSec + 1.0);
    if (m_replayEndSec <= m_replayStartSec)
        m_replayEndSec = m_replayStartSec + 0.001;
    m_replayPositionSec = m_replayEndSec;
    m_store.setPlaybackLimit(false);
    m_latestTextsDirty = true;

    emit replayChanged();
    emit metricsChanged();
    emit liveValuesChanged();
    setStatus(QStringLiteral("Loaded capture '%1' (%2 samples, %3 ch, %4s) — click Play to replay")
                  .arg(m_replayFileName)
                  .arg(m_store.totalSampleCount())
                  .arg(m_store.channels().size())
                  .arg(m_replayEndSec - m_replayStartSec, 0, 'f', 2), false);
    return true;
}

void ScopeViewModel::setReplaySpeed(double speed)
{
    const double clamped = qBound(0.1, speed, 16.0);
    if (qFuzzyCompare(m_replaySpeed, clamped))
        return;
    m_replaySpeed = clamped;
    emit replayChanged();
}

void ScopeViewModel::toggleReplayPlay()
{
    if (!m_replayLoaded)
        return;

    if (m_replayPlaying) {
        m_replayPlaying = false;
        m_replayTimer.stop();
        emit replayChanged();
        return;
    }

    // Rewind to beginning if already at end or viewing full recording
    if (!m_store.hasPlaybackLimit() || m_replayPositionSec >= m_replayEndSec - 1e-4) {
        m_replayPositionSec = m_replayStartSec;
        const double totalDur = qMax(0.1, m_replayEndSec - m_replayStartSec);
        const double win = qMin(totalDur, qMax(1.0, qMin(10.0, totalDur)));
        m_store.setFollowLive(false);
        m_store.setXRange(m_replayStartSec, m_replayStartSec + win);
    }

    m_store.setPlaybackLimit(true, m_replayPositionSec);
    m_replayPlaying = true;
    m_replayTickClock.restart();
    m_replayValuesClock.restart();
    m_replayTimer.start();
    m_latestTextsDirty = true;
    emit replayChanged();
    emit liveValuesChanged();
}

void ScopeViewModel::seekReplay(double posSec)
{
    if (!m_replayLoaded)
        return;
    const double clamped = qBound(m_replayStartSec, posSec, m_replayEndSec);
    m_replayPositionSec = clamped;
    m_store.setPlaybackLimit(true, clamped);

    // Keep playhead comfortably visible inside X window
    const double win = qMax(0.05, m_store.xWindowSec());
    if (clamped < m_store.xMin() || clamped > m_store.xMax()) {
        const double x1 = qMax(m_replayStartSec + win, clamped);
        m_store.setXRange(x1 - win, x1);
    }
    m_latestTextsDirty = true;
    emit replayChanged();
    emit liveValuesChanged();
}

void ScopeViewModel::replayFullView()
{
    if (!m_replayLoaded)
        return;
    m_replayPlaying = false;
    m_replayTimer.stop();
    m_replayPositionSec = m_replayEndSec;
    m_store.setPlaybackLimit(false);
    m_store.setXRange(m_replayStartSec, m_replayEndSec);
    m_latestTextsDirty = true;
    emit replayChanged();
    emit liveValuesChanged();
}

void ScopeViewModel::closeReplay()
{
    if (!m_replayLoaded && !m_replayPlaying && !m_store.hasPlaybackLimit())
        return;
    m_replayPlaying = false;
    m_replayTimer.stop();
    m_replayLoaded = false;
    m_replayFileName.clear();
    m_store.setPlaybackLimit(false);
    m_latestTextsDirty = true;
    emit replayChanged();
    emit liveValuesChanged();
}

void ScopeViewModel::onReplayTick()
{
    if (!m_replayPlaying || !m_replayLoaded) {
        m_replayTimer.stop();
        return;
    }
    const double dtSec = static_cast<double>(m_replayTickClock.restart()) / 1000.0;
    const double nextPos = m_replayPositionSec + dtSec * m_replaySpeed;

    if (nextPos >= m_replayEndSec) {
        m_replayPositionSec = m_replayEndSec;
        m_replayPlaying = false;
        m_replayTimer.stop();
        m_store.setPlaybackLimit(true, m_replayEndSec);
        m_latestTextsDirty = true;
        emit replayChanged();
        emit liveValuesChanged();
        return;
    }

    m_replayPositionSec = nextPos;
    m_store.setPlaybackLimit(true, nextPos);

    // Smoothly scroll window when playhead reaches right edge
    const double win = qMax(0.05, m_store.xWindowSec());
    if (nextPos > m_store.xMax()) {
        m_store.setXRange(nextPos - win, nextPos);
    }

    emit replayChanged();
    // Throttle legend/sidebar numeric text refresh to ~12 Hz while playhead runs at 60 FPS
    if (!m_replayValuesClock.isValid() || m_replayValuesClock.elapsed() >= 80) {
        m_replayValuesClock.restart();
        m_latestTextsDirty = true;
        emit liveValuesChanged();
    }
}

void ScopeViewModel::setStatus(const QString &msg, bool isError)
{
    m_statusMessage = msg;
    m_statusIsError = isError;
    emit runtimeStateChanged();
}
