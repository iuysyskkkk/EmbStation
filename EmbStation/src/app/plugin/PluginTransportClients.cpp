#include "PluginTransportClients.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSerialPortInfo>
#include <QThread>
#include <algorithm>
#include <cstring>

namespace {
int32_t copyJsonOut(const QByteArray &src, char *outJson, size_t outCap)
{
    if (!outJson || outCap == 0)
        return -1;
    const size_t n = std::min<size_t>(static_cast<size_t>(src.size()), outCap - 1);
    if (n > 0)
        std::memcpy(outJson, src.constData(), n);
    outJson[n] = '\0';
    return static_cast<int32_t>(src.size());
}
} // namespace

// ═════════════════════════════════════════════════════════════════════════════
// 1. PluginSerialClient ("serial.client")
// ═════════════════════════════════════════════════════════════════════════════
PluginSerialClient::PluginSerialClient(QObject *parent)
    : QObject(parent)
    , m_port(this)
{
    m_vtable.version         = EMB_SERIAL_API_VERSION;
    m_vtable.struct_size     = sizeof(emb_serial_v1_t);
    m_vtable.set_callbacks   = &PluginSerialClient::cbSetCallbacks;
    m_vtable.list_ports_json = &PluginSerialClient::cbListPortsJson;
    m_vtable.open            = &PluginSerialClient::cbOpen;
    m_vtable.close           = &PluginSerialClient::cbClose;
    m_vtable.write           = &PluginSerialClient::cbWrite;
    m_vtable.set_dtr_rts     = &PluginSerialClient::cbSetDtrRts;
    m_vtable.get_state_json  = &PluginSerialClient::cbGetStateJson;

    connect(&m_port, &QSerialPort::readyRead, this, [this]() {
        const QByteArray chunk = m_port.readAll();
        if (chunk.isEmpty())
            return;
        emb_serial_callbacks_v1_t cbs{};
        void *u = nullptr;
        {
            std::lock_guard<std::mutex> lk(m_cbMutex);
            cbs = m_callbacks;
            u = m_userCtx;
        }
        if (cbs.on_rx) {
            cbs.on_rx(u, reinterpret_cast<const uint8_t *>(chunk.constData()),
                      static_cast<uint32_t>(chunk.size()));
        }
    });

    connect(&m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError err) {
        if (err == QSerialPort::NoError)
            return;
        const QString msg = m_port.errorString();
        emitError(msg);
        if (err == QSerialPort::ResourceError && m_port.isOpen()) {
            m_port.close();
            emitState(QStringLiteral("Error"), msg);
        }
    });

    std::lock_guard<std::mutex> lk(m_snapshotMutex);
    updateSnapshotLocked();
}

PluginSerialClient::~PluginSerialClient()
{
    clearCallbacks();
    if (m_port.isOpen())
        m_port.close();
}

void PluginSerialClient::clearCallbacks()
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_callbacks = emb_serial_callbacks_v1_t{};
    m_userCtx = nullptr;
}

void PluginSerialClient::setCallbacks(const emb_serial_callbacks_v1_t *callbacks, void *userCtx)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    if (callbacks) {
        m_callbacks = *callbacks;
        m_userCtx = userCtx;
    } else {
        m_callbacks = emb_serial_callbacks_v1_t{};
        m_userCtx = nullptr;
    }
}

QByteArray PluginSerialClient::listPortsJsonSnapshot()
{
    QJsonArray arr;
    const QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        QJsonObject obj;
        obj.insert(QStringLiteral("portName"), info.portName());
        obj.insert(QStringLiteral("description"), info.description());
        obj.insert(QStringLiteral("manufacturer"), info.manufacturer());
        obj.insert(QStringLiteral("serialNumber"), info.serialNumber());
        if (info.hasVendorIdentifier())
            obj.insert(QStringLiteral("vid"), info.vendorIdentifier());
        if (info.hasProductIdentifier())
            obj.insert(QStringLiteral("pid"), info.productIdentifier());
        arr.append(obj);
    }
    return QJsonDocument(arr).toJson(QJsonDocument::Compact);
}

int PluginSerialClient::openPort(const QString &portName, int baudRate, int dataBits,
                                 int parity, int stopBits, int flowControl)
{
    if (portName.trimmed().isEmpty())
        return -1;
    if (m_port.isOpen())
        m_port.close();

    m_port.setPortName(portName.trimmed());
    m_port.setBaudRate(baudRate > 0 ? baudRate : 115200);

    switch (dataBits) {
    case 5: m_port.setDataBits(QSerialPort::Data5); break;
    case 6: m_port.setDataBits(QSerialPort::Data6); break;
    case 7: m_port.setDataBits(QSerialPort::Data7); break;
    default: m_port.setDataBits(QSerialPort::Data8); break;
    }
    switch (parity) {
    case 1: m_port.setParity(QSerialPort::EvenParity); break;
    case 2: m_port.setParity(QSerialPort::OddParity); break;
    default: m_port.setParity(QSerialPort::NoParity); break;
    }
    m_port.setStopBits(stopBits == 2 ? QSerialPort::TwoStop : QSerialPort::OneStop);
    switch (flowControl) {
    case 1: m_port.setFlowControl(QSerialPort::HardwareControl); break;
    case 2: m_port.setFlowControl(QSerialPort::SoftwareControl); break;
    default: m_port.setFlowControl(QSerialPort::NoFlowControl); break;
    }

    if (!m_port.open(QIODevice::ReadWrite)) {
        const QString err = m_port.errorString();
        emitError(err);
        emitState(QStringLiteral("Error"), err);
        return -2;
    }

    m_portName = m_port.portName();
    m_baudRate = m_port.baudRate();
    emitState(QStringLiteral("Open"), QStringLiteral("Opened %1 @ %2").arg(m_portName).arg(m_baudRate));
    return 0;
}

void PluginSerialClient::closePort()
{
    if (m_port.isOpen())
        m_port.close();
    emitState(QStringLiteral("Closed"), QStringLiteral("Closed"));
}

int PluginSerialClient::writeBytes(const QByteArray &data)
{
    if (!m_port.isOpen() || data.isEmpty())
        return -1;
    constexpr qint64 kMaxTxBacklogBytes = 1024 * 1024;
    if (m_port.bytesToWrite() + data.size() > kMaxTxBacklogBytes)
        return -3; // Backpressure: UART TX buffer full
    const qint64 written = m_port.write(data);
    if (written < 0) {
        emitError(m_port.errorString());
        return -2;
    }
    return 0;
}

int PluginSerialClient::setDtrRts(int dtr, int rts)
{
    if (!m_port.isOpen())
        return -1;
    if (dtr >= 0) m_port.setDataTerminalReady(dtr != 0);
    if (rts >= 0) m_port.setRequestToSend(rts != 0);
    return 0;
}

void PluginSerialClient::updateSnapshotLocked()
{
    QJsonObject obj;
    obj.insert(QStringLiteral("state"), m_state);
    obj.insert(QStringLiteral("open"), m_port.isOpen());
    obj.insert(QStringLiteral("portName"), m_portName);
    obj.insert(QStringLiteral("baudRate"), m_baudRate);
    obj.insert(QStringLiteral("detail"), m_lastDetail);
    m_cachedStateJson = QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray PluginSerialClient::stateJsonSnapshot() const
{
    std::lock_guard<std::mutex> lk(m_snapshotMutex);
    return m_cachedStateJson;
}

void PluginSerialClient::emitState(const QString &state, const QString &detail)
{
    m_state = state;
    m_lastDetail = detail;
    QByteArray snap;
    {
        std::lock_guard<std::mutex> lk(m_snapshotMutex);
        updateSnapshotLocked();
        snap = m_cachedStateJson;
    }
    emb_serial_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lk(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_state_changed) {
        const QByteArray st = state.toUtf8();
        cbs.on_state_changed(u, st.constData(), snap.constData());
    }
}

void PluginSerialClient::emitError(const QString &err)
{
    emb_serial_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lk(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_error) {
        const QByteArray u8 = err.toUtf8();
        cbs.on_error(u, u8.constData());
    }
}

void PluginSerialClient::cbSetCallbacks(void *ctx, const emb_serial_callbacks_v1_t *callbacks, void *userCtx)
{
    if (auto *self = static_cast<PluginSerialClient *>(ctx))
        self->setCallbacks(callbacks, userCtx);
}

int32_t PluginSerialClient::cbListPortsJson(void *, char *outJson, size_t outCap)
{
    return copyJsonOut(listPortsJsonSnapshot(), outJson, outCap);
}

int PluginSerialClient::cbOpen(void *ctx, const char *portNameUtf8, int baudRate, int dataBits,
                               int parity, int stopBits, int flowControl)
{
    auto *self = static_cast<PluginSerialClient *>(ctx);
    if (!self || !portNameUtf8) return -1;
    const QString port = QString::fromUtf8(portNameUtf8);
    if (QThread::currentThread() == self->thread())
        return self->openPort(port, baudRate, dataBits, parity, stopBits, flowControl);
    QPointer<PluginSerialClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, port, baudRate, dataBits, parity, stopBits, flowControl]() {
        if (guard) guard->openPort(port, baudRate, dataBits, parity, stopBits, flowControl);
    }, Qt::QueuedConnection);
    return 0;
}

void PluginSerialClient::cbClose(void *ctx)
{
    auto *self = static_cast<PluginSerialClient *>(ctx);
    if (!self) return;
    if (QThread::currentThread() == self->thread()) { self->closePort(); return; }
    QPointer<PluginSerialClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->closePort(); }, Qt::QueuedConnection);
}

int PluginSerialClient::cbWrite(void *ctx, const uint8_t *data, uint32_t len)
{
    auto *self = static_cast<PluginSerialClient *>(ctx);
    if (!self || !data || len == 0) return -1;
    const QByteArray payload(reinterpret_cast<const char *>(data), static_cast<int>(len));
    if (QThread::currentThread() == self->thread())
        return self->writeBytes(payload);
    QPointer<PluginSerialClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, payload]() { if (guard) guard->writeBytes(payload); }, Qt::QueuedConnection);
    return 0;
}

int PluginSerialClient::cbSetDtrRts(void *ctx, int dtr, int rts)
{
    auto *self = static_cast<PluginSerialClient *>(ctx);
    if (!self) return -1;
    if (QThread::currentThread() == self->thread())
        return self->setDtrRts(dtr, rts);
    QPointer<PluginSerialClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, dtr, rts]() { if (guard) guard->setDtrRts(dtr, rts); }, Qt::QueuedConnection);
    return 0;
}

int32_t PluginSerialClient::cbGetStateJson(void *ctx, char *outJson, size_t outCap)
{
    auto *self = static_cast<PluginSerialClient *>(ctx);
    if (!self) return -1;
    return copyJsonOut(self->stateJsonSnapshot(), outJson, outCap);
}

// ═════════════════════════════════════════════════════════════════════════════
// 2. PluginJLinkClient ("jlink.client")
// ═════════════════════════════════════════════════════════════════════════════
PluginJLinkClient::PluginJLinkClient(QObject *parent)
    : QObject(parent)
{
    m_vtable.version        = EMB_JLINK_API_VERSION;
    m_vtable.struct_size    = sizeof(emb_jlink_v1_t);
    m_vtable.set_callbacks  = &PluginJLinkClient::cbSetCallbacks;
    m_vtable.open_rtt       = &PluginJLinkClient::cbOpenRtt;
    m_vtable.close          = &PluginJLinkClient::cbClose;
    m_vtable.write_rtt      = &PluginJLinkClient::cbWriteRtt;
    m_vtable.get_state_json = &PluginJLinkClient::cbGetStateJson;

    std::lock_guard<std::mutex> lk(m_snapshotMutex);
    updateSnapshotLocked();
}

PluginJLinkClient::~PluginJLinkClient()
{
    clearCallbacks();
    closeRtt();
}

void PluginJLinkClient::clearCallbacks()
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_callbacks = emb_jlink_callbacks_v1_t{};
    m_userCtx = nullptr;
}

void PluginJLinkClient::setCallbacks(const emb_jlink_callbacks_v1_t *callbacks, void *userCtx)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    if (callbacks) {
        m_callbacks = *callbacks;
        m_userCtx = userCtx;
    } else {
        m_callbacks = emb_jlink_callbacks_v1_t{};
        m_userCtx = nullptr;
    }
}

int PluginJLinkClient::openRtt(const QString &device, const QString &iface, int speedKhz,
                               int upChannel, int downChannel, const QString &rttAddr)
{
    closeRtt();
    if (device.trimmed().isEmpty())
        return -1;

    JLinkSessionConfig cfg;
    cfg.device = device.trimmed();
    cfg.iface = iface.trimmed().isEmpty() ? QStringLiteral("SWD") : iface.trimmed();
    cfg.speedKhz = speedKhz > 0 ? speedKhz : 4000;
    cfg.rttAddress = rttAddr.trimmed();

    m_device = cfg.device;
    m_iface = cfg.iface;
    m_speedKhz = cfg.speedKhz;
    m_upChannel = std::max(0, upChannel);
    m_downChannel = std::max(0, downChannel);
    m_rttAddress = cfg.rttAddress;

    QPointer<PluginJLinkClient> guard(this);
    JLinkSessionHub::SubscriptionCallbacks hubCbs;
    hubCbs.onBytes = [guard](const QByteArray &bytes) {
        if (!guard || bytes.isEmpty()) return;
        emb_jlink_callbacks_v1_t cbs{};
        void *u = nullptr;
        {
            std::lock_guard<std::mutex> lk(guard->m_cbMutex);
            cbs = guard->m_callbacks;
            u = guard->m_userCtx;
        }
        if (cbs.on_rx) {
            cbs.on_rx(u, reinterpret_cast<const uint8_t *>(bytes.constData()),
                      static_cast<uint32_t>(bytes.size()));
        }
    };
    hubCbs.onConnectedChanged = [guard](bool connected) {
        if (!guard) return;
        QMetaObject::invokeMethod(guard.data(), [guard, connected]() {
            if (guard) guard->emitState(connected, connected ? QStringLiteral("RTT connected") : QStringLiteral("RTT disconnected"));
        }, Qt::QueuedConnection);
    };
    hubCbs.onInfo = [guard](const QString &msg) {
        if (!guard) return;
        emb_jlink_callbacks_v1_t cbs{};
        void *u = nullptr;
        {
            std::lock_guard<std::mutex> lk(guard->m_cbMutex);
            cbs = guard->m_callbacks;
            u = guard->m_userCtx;
        }
        if (cbs.on_info) {
            const QByteArray u8 = msg.toUtf8();
            cbs.on_info(u, u8.constData());
        }
    };
    hubCbs.onError = [guard](const QString &err) {
        if (!guard) return;
        emb_jlink_callbacks_v1_t cbs{};
        void *u = nullptr;
        {
            std::lock_guard<std::mutex> lk(guard->m_cbMutex);
            cbs = guard->m_callbacks;
            u = guard->m_userCtx;
        }
        if (cbs.on_error) {
            const QByteArray u8 = err.toUtf8();
            cbs.on_error(u, u8.constData());
        }
    };

    QString err;
    const int subId = JLinkSessionHub::instance().subscribe(cfg, m_upChannel, m_downChannel, std::move(hubCbs), &err);
    if (subId <= 0) {
        emitState(false, err);
        return -2;
    }
    m_subscriberId = subId;
    return 0;
}

void PluginJLinkClient::closeRtt()
{
    if (m_subscriberId > 0) {
        const int id = m_subscriberId;
        m_subscriberId = 0;
        JLinkSessionHub::instance().unsubscribe(id);
    }
    if (m_connected)
        emitState(false, QStringLiteral("Closed"));
}

int PluginJLinkClient::writeRtt(const QByteArray &data)
{
    if (m_subscriberId <= 0 || data.isEmpty())
        return -1;
    QString err;
    if (!JLinkSessionHub::instance().writeDownChannel(m_downChannel, data, &err))
        return -2;
    return 0;
}

void PluginJLinkClient::updateSnapshotLocked()
{
    auto &hub = JLinkSessionHub::instance();
    QJsonObject obj;
    obj.insert(QStringLiteral("connected"), m_connected);
    obj.insert(QStringLiteral("sessionConnected"), hub.isSessionConnected());
    obj.insert(QStringLiteral("device"), m_device);
    obj.insert(QStringLiteral("iface"), m_iface);
    obj.insert(QStringLiteral("speedKhz"), m_speedKhz);
    obj.insert(QStringLiteral("upChannel"), m_upChannel);
    obj.insert(QStringLiteral("downChannel"), m_downChannel);
    obj.insert(QStringLiteral("rttAddress"), m_rttAddress);
    obj.insert(QStringLiteral("rttSummary"), hub.rttSummaryText());
    obj.insert(QStringLiteral("detail"), m_lastDetail);
    m_cachedStateJson = QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray PluginJLinkClient::stateJsonSnapshot() const
{
    std::lock_guard<std::mutex> lk(m_snapshotMutex);
    return m_cachedStateJson;
}

void PluginJLinkClient::emitState(bool connected, const QString &detail)
{
    m_connected = connected;
    m_lastDetail = detail;
    QByteArray snap;
    {
        std::lock_guard<std::mutex> lk(m_snapshotMutex);
        updateSnapshotLocked();
        snap = m_cachedStateJson;
    }
    emb_jlink_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lk(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_state_changed)
        cbs.on_state_changed(u, connected ? 1 : 0, snap.constData());
}

void PluginJLinkClient::cbSetCallbacks(void *ctx, const emb_jlink_callbacks_v1_t *callbacks, void *userCtx)
{
    if (auto *self = static_cast<PluginJLinkClient *>(ctx))
        self->setCallbacks(callbacks, userCtx);
}

int PluginJLinkClient::cbOpenRtt(void *ctx, const char *deviceUtf8, const char *ifaceUtf8,
                                 int speedKhz, int upChannel, int downChannel, const char *rttAddrUtf8)
{
    auto *self = static_cast<PluginJLinkClient *>(ctx);
    if (!self || !deviceUtf8) return -1;
    const QString dev = QString::fromUtf8(deviceUtf8);
    const QString ifc = ifaceUtf8 ? QString::fromUtf8(ifaceUtf8) : QStringLiteral("SWD");
    const QString addr = rttAddrUtf8 ? QString::fromUtf8(rttAddrUtf8) : QString();
    if (QThread::currentThread() == self->thread())
        return self->openRtt(dev, ifc, speedKhz, upChannel, downChannel, addr);
    QPointer<PluginJLinkClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, dev, ifc, speedKhz, upChannel, downChannel, addr]() {
        if (guard) guard->openRtt(dev, ifc, speedKhz, upChannel, downChannel, addr);
    }, Qt::QueuedConnection);
    return 0;
}

void PluginJLinkClient::cbClose(void *ctx)
{
    auto *self = static_cast<PluginJLinkClient *>(ctx);
    if (!self) return;
    if (QThread::currentThread() == self->thread()) { self->closeRtt(); return; }
    QPointer<PluginJLinkClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->closeRtt(); }, Qt::QueuedConnection);
}

int PluginJLinkClient::cbWriteRtt(void *ctx, const uint8_t *data, uint32_t len)
{
    auto *self = static_cast<PluginJLinkClient *>(ctx);
    if (!self || !data || len == 0) return -1;
    const QByteArray payload(reinterpret_cast<const char *>(data), static_cast<int>(len));
    if (QThread::currentThread() == self->thread())
        return self->writeRtt(payload);
    QPointer<PluginJLinkClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, payload]() { if (guard) guard->writeRtt(payload); }, Qt::QueuedConnection);
    return 0;
}

int32_t PluginJLinkClient::cbGetStateJson(void *ctx, char *outJson, size_t outCap)
{
    auto *self = static_cast<PluginJLinkClient *>(ctx);
    if (!self) return -1;
    return copyJsonOut(self->stateJsonSnapshot(), outJson, outCap);
}

// ═════════════════════════════════════════════════════════════════════════════
// 3. PluginSshClient ("ssh.client")
// ═════════════════════════════════════════════════════════════════════════════
PluginSshClient::PluginSshClient(QObject *parent)
    : QObject(parent)
    , m_ssh(this)
    , m_sftp(this)
{
    m_vtable.version         = EMB_SSH_API_VERSION;
    m_vtable.struct_size     = sizeof(emb_ssh_v1_t);
    m_vtable.set_callbacks   = &PluginSshClient::cbSetCallbacks;
    m_vtable.connect_ssh     = &PluginSshClient::cbConnectSsh;
    m_vtable.disconnect_ssh  = &PluginSshClient::cbDisconnectSsh;
    m_vtable.send_ssh        = &PluginSshClient::cbSendSsh;
    m_vtable.connect_sftp    = &PluginSshClient::cbConnectSftp;
    m_vtable.disconnect_sftp = &PluginSshClient::cbDisconnectSftp;
    m_vtable.sftp_list       = &PluginSshClient::cbSftpList;
    m_vtable.sftp_upload     = &PluginSshClient::cbSftpUpload;
    m_vtable.sftp_download   = &PluginSshClient::cbSftpDownload;
    m_vtable.get_state_json  = &PluginSshClient::cbGetStateJson;

    connect(&m_ssh, &ITelemetrySource::bytesReceived, this, [this](const QByteArray &bytes) {
        if (bytes.isEmpty()) return;
        emb_ssh_callbacks_v1_t cbs{};
        void *u = nullptr;
        {
            std::lock_guard<std::mutex> lk(m_cbMutex);
            cbs = m_callbacks;
            u = m_userCtx;
        }
        if (cbs.on_rx) {
            cbs.on_rx(u, reinterpret_cast<const uint8_t *>(bytes.constData()),
                      static_cast<uint32_t>(bytes.size()));
        }
    });

    connect(&m_ssh, &SshPtyTelemetrySource::phaseChanged, this, [this](const QString &phase) {
        const QString st = (phase == QStringLiteral("Idle")) ? QStringLiteral("Disconnected") : phase;
        emitState(st, m_ssh.endpointSummary());
    });

    connect(&m_ssh, &ITelemetrySource::errorOccurred, this, [this](const QString &err) {
        emitState(QStringLiteral("Error"), err);
    });

    connect(&m_sftp, &SftpClient::connectedChanged, this, [this](bool ready) {
        m_sftpConnected = ready;
        {
            std::lock_guard<std::mutex> lk(m_snapshotMutex);
            updateSnapshotLocked();
        }
        QJsonObject evt;
        evt.insert(QStringLiteral("event"), QStringLiteral("connected"));
        evt.insert(QStringLiteral("ready"), ready);
        evt.insert(QStringLiteral("path"), m_sftp.currentPath());
        emitSftpEvent(evt);
    });

    connect(&m_sftp, &SftpClient::currentPathChanged, this, [this](const QString &path) {
        m_sftpPath = path;
        std::lock_guard<std::mutex> lk(m_snapshotMutex);
        updateSnapshotLocked();
    });

    connect(&m_sftp, &SftpClient::entriesChanged, this, [this](const QVariantList &entries) {
        QJsonObject evt;
        evt.insert(QStringLiteral("event"), QStringLiteral("entries"));
        evt.insert(QStringLiteral("path"), m_sftp.currentPath());
        evt.insert(QStringLiteral("entries"), QJsonArray::fromVariantList(entries));
        emitSftpEvent(evt);
    });

    connect(&m_sftp, &SftpClient::transferFinished, this, [this](bool ok, const QString &msg, const QString &localPath) {
        QJsonObject evt;
        evt.insert(QStringLiteral("event"), QStringLiteral("transfer"));
        evt.insert(QStringLiteral("ok"), ok);
        evt.insert(QStringLiteral("message"), msg);
        evt.insert(QStringLiteral("localPath"), localPath);
        emitSftpEvent(evt);
    });

    connect(&m_sftp, &SftpClient::errorOccurred, this, [this](const QString &err) {
        QJsonObject evt;
        evt.insert(QStringLiteral("event"), QStringLiteral("error"));
        evt.insert(QStringLiteral("error"), err);
        emitSftpEvent(evt);
    });

    std::lock_guard<std::mutex> lk(m_snapshotMutex);
    updateSnapshotLocked();
}

PluginSshClient::~PluginSshClient()
{
    clearCallbacks();
    m_sftp.disconnectFromHost();
    m_ssh.close();
}

void PluginSshClient::clearCallbacks()
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_callbacks = emb_ssh_callbacks_v1_t{};
    m_userCtx = nullptr;
}

void PluginSshClient::setCallbacks(const emb_ssh_callbacks_v1_t *callbacks, void *userCtx)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    if (callbacks) {
        m_callbacks = *callbacks;
        m_userCtx = userCtx;
    } else {
        m_callbacks = emb_ssh_callbacks_v1_t{};
        m_userCtx = nullptr;
    }
}

int PluginSshClient::connectSsh(const QByteArray &paramsJson)
{
    const QJsonDocument doc = QJsonDocument::fromJson(paramsJson);
    if (!doc.isObject())
        return -1;
    QString err;
    if (!m_ssh.open(doc.object().toVariantMap(), &err)) {
        emitState(QStringLiteral("Error"), err);
        return -2;
    }
    return 0;
}

void PluginSshClient::disconnectSsh()
{
    m_ssh.close();
    emitState(QStringLiteral("Disconnected"), QStringLiteral("Disconnected"));
}

int PluginSshClient::sendSsh(const QByteArray &data)
{
    if (!m_ssh.isConnected() || data.isEmpty())
        return -1;
    QString err;
    return m_ssh.sendBytes(data, &err) ? 0 : -2;
}

int PluginSshClient::connectSftp(const QByteArray &paramsJson)
{
    const QJsonDocument doc = QJsonDocument::fromJson(paramsJson);
    if (!doc.isObject())
        return -1;
    QString err;
    if (!m_sftp.connectToHost(doc.object().toVariantMap(), &err)) {
        QJsonObject evt;
        evt.insert(QStringLiteral("event"), QStringLiteral("error"));
        evt.insert(QStringLiteral("error"), err);
        emitSftpEvent(evt);
        return -2;
    }
    return 0;
}

void PluginSshClient::disconnectSftp()
{
    m_sftp.disconnectFromHost();
}

int PluginSshClient::sftpList(const QString &remotePath)
{
    if (!m_sftp.isConnected()) return -1;
    m_sftp.listDirectory(remotePath);
    return 0;
}

int PluginSshClient::sftpUpload(const QString &localPath)
{
    if (!m_sftp.isConnected() || localPath.trimmed().isEmpty()) return -1;
    m_sftp.uploadLocalPaths(QStringList{ localPath.trimmed() });
    return 0;
}

int PluginSshClient::sftpDownload(const QString &remoteName, bool isDir, const QString &localDestDir)
{
    if (!m_sftp.isConnected() || remoteName.trimmed().isEmpty() || localDestDir.trimmed().isEmpty())
        return -1;
    m_sftp.downloadRemoteEntry(remoteName.trimmed(), isDir, localDestDir.trimmed());
    return 0;
}

void PluginSshClient::updateSnapshotLocked()
{
    QJsonObject obj;
    obj.insert(QStringLiteral("sshState"), m_sshState);
    obj.insert(QStringLiteral("sshConnected"), m_ssh.isConnected());
    obj.insert(QStringLiteral("sftpConnected"), m_sftpConnected);
    obj.insert(QStringLiteral("sftpPath"), m_sftpPath);
    obj.insert(QStringLiteral("detail"), m_lastDetail);
    m_cachedStateJson = QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray PluginSshClient::stateJsonSnapshot() const
{
    std::lock_guard<std::mutex> lk(m_snapshotMutex);
    return m_cachedStateJson;
}

void PluginSshClient::emitState(const QString &state, const QString &detail)
{
    m_sshState = state;
    m_lastDetail = detail;
    QByteArray snap;
    {
        std::lock_guard<std::mutex> lk(m_snapshotMutex);
        updateSnapshotLocked();
        snap = m_cachedStateJson;
    }
    emb_ssh_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lk(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_state_changed) {
        const QByteArray st = state.toUtf8();
        cbs.on_state_changed(u, st.constData(), snap.constData());
    }
}

void PluginSshClient::emitSftpEvent(const QJsonObject &evt)
{
    emb_ssh_callbacks_v1_t cbs{};
    void *u = nullptr;
    {
        std::lock_guard<std::mutex> lk(m_cbMutex);
        cbs = m_callbacks;
        u = m_userCtx;
    }
    if (cbs.on_sftp_event) {
        const QByteArray json = QJsonDocument(evt).toJson(QJsonDocument::Compact);
        cbs.on_sftp_event(u, json.constData());
    }
}

void PluginSshClient::cbSetCallbacks(void *ctx, const emb_ssh_callbacks_v1_t *callbacks, void *userCtx)
{
    if (auto *self = static_cast<PluginSshClient *>(ctx))
        self->setCallbacks(callbacks, userCtx);
}

int PluginSshClient::cbConnectSsh(void *ctx, const char *paramsJsonUtf8)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self || !paramsJsonUtf8) return -1;
    const QByteArray raw(paramsJsonUtf8);
    if (QThread::currentThread() == self->thread())
        return self->connectSsh(raw);
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, raw]() { if (guard) guard->connectSsh(raw); }, Qt::QueuedConnection);
    return 0;
}

void PluginSshClient::cbDisconnectSsh(void *ctx)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self) return;
    if (QThread::currentThread() == self->thread()) { self->disconnectSsh(); return; }
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->disconnectSsh(); }, Qt::QueuedConnection);
}

int PluginSshClient::cbSendSsh(void *ctx, const uint8_t *data, uint32_t len)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self || !data || len == 0) return -1;
    const QByteArray payload(reinterpret_cast<const char *>(data), static_cast<int>(len));
    if (QThread::currentThread() == self->thread())
        return self->sendSsh(payload);
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, payload]() { if (guard) guard->sendSsh(payload); }, Qt::QueuedConnection);
    return 0;
}

int PluginSshClient::cbConnectSftp(void *ctx, const char *paramsJsonUtf8)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self || !paramsJsonUtf8) return -1;
    const QByteArray raw(paramsJsonUtf8);
    if (QThread::currentThread() == self->thread())
        return self->connectSftp(raw);
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, raw]() { if (guard) guard->connectSftp(raw); }, Qt::QueuedConnection);
    return 0;
}

void PluginSshClient::cbDisconnectSftp(void *ctx)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self) return;
    if (QThread::currentThread() == self->thread()) { self->disconnectSftp(); return; }
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard]() { if (guard) guard->disconnectSftp(); }, Qt::QueuedConnection);
}

int PluginSshClient::cbSftpList(void *ctx, const char *remotePathUtf8)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self) return -1;
    const QString path = remotePathUtf8 ? QString::fromUtf8(remotePathUtf8) : QString();
    if (QThread::currentThread() == self->thread())
        return self->sftpList(path);
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, path]() { if (guard) guard->sftpList(path); }, Qt::QueuedConnection);
    return 0;
}

int PluginSshClient::cbSftpUpload(void *ctx, const char *localPathUtf8)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self || !localPathUtf8) return -1;
    const QString path = QString::fromUtf8(localPathUtf8);
    if (QThread::currentThread() == self->thread())
        return self->sftpUpload(path);
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, path]() { if (guard) guard->sftpUpload(path); }, Qt::QueuedConnection);
    return 0;
}

int PluginSshClient::cbSftpDownload(void *ctx, const char *remoteNameUtf8, int isDir, const char *localDestDirUtf8)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self || !remoteNameUtf8 || !localDestDirUtf8) return -1;
    const QString name = QString::fromUtf8(remoteNameUtf8);
    const QString dest = QString::fromUtf8(localDestDirUtf8);
    const bool dirFlag = (isDir != 0);
    if (QThread::currentThread() == self->thread())
        return self->sftpDownload(name, dirFlag, dest);
    QPointer<PluginSshClient> guard(self);
    QMetaObject::invokeMethod(self, [guard, name, dirFlag, dest]() { if (guard) guard->sftpDownload(name, dirFlag, dest); }, Qt::QueuedConnection);
    return 0;
}

int32_t PluginSshClient::cbGetStateJson(void *ctx, char *outJson, size_t outCap)
{
    auto *self = static_cast<PluginSshClient *>(ctx);
    if (!self) return -1;
    return copyJsonOut(self->stateJsonSnapshot(), outJson, outCap);
}
