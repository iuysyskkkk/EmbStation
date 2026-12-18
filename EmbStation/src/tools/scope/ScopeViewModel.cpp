#include "ScopeViewModel.h"

#include "core/ProtocolUtils.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSerialPortInfo>
#include <QUrl>

ScopeViewModel::ScopeViewModel(ExportService *exportService,
                               ClipboardHelper *clipboard,
                               QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
    , m_store(this)
    , m_serialSource(this)
    , m_tcpSource(this)
    , m_udpSource(this)
    , m_simSource(this)
{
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
    wireSource(&m_tcpSource);
    wireSource(&m_udpSource);
    wireSource(&m_simSource);

    connect(&m_store, &ScopeDataStore::structureChanged, this, &ScopeViewModel::structureViewChanged);
    connect(&m_store, &ScopeDataStore::commandsChanged, this, &ScopeViewModel::commandsViewChanged);
    connect(&m_store, &ScopeDataStore::axesChanged, this, [this]() {
        emit runtimeStateChanged();
        emit metricsChanged();
    });

    m_metricsTimer.setInterval(250);
    connect(&m_metricsTimer, &QTimer::timeout, this, &ScopeViewModel::onMetricsTimer);
    m_metricsTimer.start();

    refreshSerialPorts();
}

ScopeViewModel::~ScopeViewModel()
{
    disconnectSource();
}

ITelemetrySource *ScopeViewModel::activeSource() const
{
    if (m_sourceType == QStringLiteral("UART / USB-CDC"))
        return const_cast<SerialTelemetrySource *>(&m_serialSource);
    if (m_sourceType == QStringLiteral("J-Link RTT / TCP"))
        return const_cast<TcpTelemetrySource *>(&m_tcpSource);
    if (m_sourceType == QStringLiteral("UDP"))
        return const_cast<UdpTelemetrySource *>(&m_udpSource);
    return const_cast<MotorSimTelemetrySource *>(&m_simSource);
}

void ScopeViewModel::setSourceType(const QString &type)
{
    if (m_sourceType == type)
        return;
    if (m_connected)
        disconnectSource();
    m_sourceType = type;
    if (m_sourceType == QStringLiteral("UART / USB-CDC"))
        refreshSerialPorts();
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

void ScopeViewModel::setProtocolName(const QString &name)
{
    const auto proto = TelemetryProtocolParser::parseProtocolName(name);
    if (m_parser.protocol() == proto)
        return;
    m_parser.setProtocol(proto);
    m_simSource.setProtocol(proto);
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

QString ScopeViewModel::endpointSummary() const
{
    return activeSource()->endpointSummary();
}

QString ScopeViewModel::xWindowText() const
{
    const double win = m_store.xWindowSec();
    if (win < 1.0)
        return QStringLiteral("%1 ms").arg(win * 1000.0, 0, 'f', 0);
    return QStringLiteral("%1 s").arg(win, 0, 'f', 2);
}

void ScopeViewModel::refreshSerialPorts()
{
    m_serialPorts.clear();
    m_serialPortsDisplay.clear();

    const auto ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        m_serialPorts << info.portName();
        const QString desc = info.description().trimmed();
        const bool isUsb = info.hasVendorIdentifier() || desc.contains(QStringLiteral("USB"), Qt::CaseInsensitive);
        QString label = info.portName();
        if (!desc.isEmpty())
            label += QStringLiteral(" · ") + desc;
        if (isUsb)
            label += QStringLiteral(" [USB]");
        m_serialPortsDisplay << label;
    }

    if (m_serialPortName.isEmpty() && !m_serialPorts.isEmpty())
        m_serialPortName = m_serialPorts.first();
    else if (!m_serialPorts.isEmpty() && !m_serialPorts.contains(m_serialPortName))
        m_serialPortName = m_serialPorts.first();

    emit serialPortsChanged();
    emit sourceConfigChanged();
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
    if (m_connected)
        disconnectSource();
    else
        connectSource();
}

void ScopeViewModel::connectSource()
{
    disconnectSource();
    m_parser.reset();
    if (!m_clock.isValid())
        m_clock.start();

    QVariantMap params;
    params.insert(QStringLiteral("portName"), m_serialPortName);
    params.insert(QStringLiteral("baudRate"), m_serialBaudRate);
    params.insert(QStringLiteral("host"), m_tcpHost);
    params.insert(QStringLiteral("port"), m_tcpPort);
    params.insert(QStringLiteral("listenPort"), m_udpListenPort);
    params.insert(QStringLiteral("remoteHost"), m_udpRemoteHost);
    params.insert(QStringLiteral("remotePort"), m_udpRemotePort);
    params.insert(QStringLiteral("protocol"), protocolName());

    QString err;
    if (!activeSource()->open(params, &err)) {
        setStatus(err.isEmpty() ? QStringLiteral("Failed to open source") : err, true);
        return;
    }

    if (m_sourceType == QStringLiteral("J-Link RTT / TCP"))
        setStatus(QStringLiteral("Connecting to %1:%2...").arg(m_tcpHost).arg(m_tcpPort), false);
    else
        setStatus(QStringLiteral("Streaming from %1").arg(endpointSummary()), false);
}

void ScopeViewModel::disconnectSource()
{
    m_serialSource.close();
    m_tcpSource.close();
    m_udpSource.close();
    m_simSource.close();
    if (m_connected) {
        m_connected = false;
        emit runtimeStateChanged();
    }
}

void ScopeViewModel::onRawBytesReceived(const QByteArray &data)
{
    if (m_paused)
        return;
    if (!m_clock.isValid())
        m_clock.start();
    const double nowSec = static_cast<double>(m_clock.elapsed()) / 1000.0;
    const auto samples = m_parser.feed(data, nowSec);
    if (!samples.isEmpty())
        m_store.appendSamples(samples);
}

void ScopeViewModel::onSourceConnectedChanged(bool isConn)
{
    if (m_connected == isConn)
        return;
    m_connected = isConn;
    if (isConn) {
        if (!m_clock.isValid())
            m_clock.start();
        setStatus(QStringLiteral("Connected: %1").arg(endpointSummary()), false);
    } else {
        m_sampleRateHz = 0.0;
        setStatus(QStringLiteral("Disconnected"), false);
    }
    emit runtimeStateChanged();
    emit metricsChanged();
}

void ScopeViewModel::onSourceError(const QString &err)
{
    setStatus(err, true);
}

void ScopeViewModel::onMetricsTimer()
{
    const quint64 nowFrames = m_parser.decodedFrames();
    const quint64 delta = (nowFrames >= m_lastMetricsFrames) ? (nowFrames - m_lastMetricsFrames) : 0;
    m_lastMetricsFrames = nowFrames;
    m_sampleRateHz = m_connected ? (static_cast<double>(delta) * 4.0) : 0.0; // 250ms timer -> *4 = Hz

    emit metricsChanged();
    if (m_connected && !m_paused && !m_store.channels().isEmpty())
        emit structureViewChanged(); // Refresh latest numeric readouts in sidebar at 4 Hz
}

void ScopeViewModel::clearWaveforms()
{
    m_store.clearData();
    m_clock.restart();
    m_lastMetricsFrames = m_parser.decodedFrames();
    setStatus(QStringLiteral("Waveforms cleared"), false);
    emit metricsChanged();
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

int ScopeViewModel::addGroup(const QString &name)
{
    return m_store.addGroup(name);
}

void ScopeViewModel::renameGroup(int groupId, const QString &name)
{
    m_store.renameGroup(groupId, name);
}

void ScopeViewModel::removeGroup(int groupId)
{
    m_store.removeGroup(groupId);
}

void ScopeViewModel::setGroupAutoY(int groupId, bool autoY)
{
    m_store.setGroupAutoY(groupId, autoY);
}

void ScopeViewModel::setGroupCollapsed(int groupId, bool collapsed)
{
    m_store.setGroupCollapsed(groupId, collapsed);
}

void ScopeViewModel::moveChannelToGroup(int channelIndex, int targetGroupId)
{
    m_store.moveChannelToGroup(channelIndex, targetGroupId);
}

void ScopeViewModel::setChannelVisible(int channelIndex, bool visible)
{
    m_store.setChannelVisible(channelIndex, visible);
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
    setStatus(QStringLiteral("Applied 3-group motor layout (Current / Speed / Bus & Temp)"), false);
}

QVariantList ScopeViewModel::groupsList() const
{
    QVariantList out;
    for (const ScopeGroup &g : m_store.groups()) {
        QVariantMap gm;
        gm.insert(QStringLiteral("id"), g.id);
        gm.insert(QStringLiteral("name"), g.name);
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
            cm.insert(QStringLiteral("name"), ch.name);
            cm.insert(QStringLiteral("color"), ch.color.name(QColor::HexRgb));
            cm.insert(QStringLiteral("groupId"), ch.groupId);
            cm.insert(QStringLiteral("visible"), ch.visible);
            cm.insert(QStringLiteral("scale"), ch.scale);
            cm.insert(QStringLiteral("offset"), ch.offset);
            const double scaled = ch.latestValue * ch.scale + ch.offset;
            cm.insert(QStringLiteral("latestText"), QString::number(scaled, 'f', 2));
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
        cm.insert(QStringLiteral("name"), ch.name);
        cm.insert(QStringLiteral("color"), ch.color.name(QColor::HexRgb));
        cm.insert(QStringLiteral("groupId"), ch.groupId);
        cm.insert(QStringLiteral("visible"), ch.visible);
        cm.insert(QStringLiteral("scale"), ch.scale);
        cm.insert(QStringLiteral("offset"), ch.offset);
        const double scaled = ch.latestValue * ch.scale + ch.offset;
        cm.insert(QStringLiteral("latestText"), QString::number(scaled, 'f', 2));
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

void ScopeViewModel::sendRawCommand(const QString &text, bool asHex)
{
    if (!m_connected) {
        setStatus(QStringLiteral("Connect a data source before sending commands"), true);
        return;
    }
    bool ok = false;
    QString err;
    const QByteArray payload = buildCommandPayload(text, asHex, &ok, &err);
    if (!ok || payload.isEmpty()) {
        setStatus(err.isEmpty() ? QStringLiteral("Empty command") : err, true);
        return;
    }
    if (!activeSource()->sendBytes(payload, &err)) {
        setStatus(err.isEmpty() ? QStringLiteral("Failed to send command") : err, true);
        return;
    }
    setStatus(QStringLiteral("Sent: %1").arg(asHex ? ProtocolUtils::formatHex(payload) : text.trimmed()), false);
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
    if (!m_exportService || m_store.sampleCount() == 0)
        return;
    const QString suggested = m_exportService->buildSuggestedFileName(QStringLiteral("waveform"), QString(), QStringLiteral("CSV"));
    const QString outPath = m_exportService->pickSaveFile(QStringLiteral("Export Waveform Data (CSV)"), suggested, QStringLiteral("CSV"));
    if (outPath.isEmpty())
        return;

    const QByteArray csv = m_store.buildCsvExport();
    m_exportService->writeAsync(
        outPath,
        [csv]() { return csv; },
        [this](bool ok, const QString &path, const QString &err) {
            setStatus(ok ? QStringLiteral("Exported CSV: %1").arg(QFileInfo(path).fileName())
                         : QStringLiteral("Export failed: %1").arg(err), !ok);
        });
}

void ScopeViewModel::setStatus(const QString &msg, bool isError)
{
    m_statusMessage = msg;
    m_statusIsError = isError;
    emit runtimeStateChanged();
}
