#include "StreamTransports.h"

#include <QHostAddress>
#include <QNetworkDatagram>
#include <QSerialPortInfo>

namespace DeviceDiscovery {

QVector<SerialPortDeviceInfo> enumerateSerialPorts()
{
    QVector<SerialPortDeviceInfo> out;
    const auto ports = QSerialPortInfo::availablePorts();
    out.reserve(ports.size());
    for (const QSerialPortInfo &info : ports) {
        SerialPortDeviceInfo item;
        item.portName = info.portName();
        item.description = info.description().trimmed();
        item.manufacturer = info.manufacturer().trimmed();
        item.isUsb = info.hasVendorIdentifier()
                     || item.description.contains(QStringLiteral("USB"), Qt::CaseInsensitive);

        QString label = item.portName;
        if (!item.description.isEmpty())
            label += QStringLiteral(" · ") + item.description;
        if (!item.manufacturer.isEmpty() && !item.description.contains(item.manufacturer, Qt::CaseInsensitive))
            label += QStringLiteral(" (") + item.manufacturer + QStringLiteral(")");
        if (item.isUsb)
            label += QStringLiteral(" [USB]");
        item.displayName = label;
        out.push_back(item);
    }
    return out;
}

} // namespace DeviceDiscovery

// ── 1. Serial / COM / USB-CDC Transport ──────────────────────────────
SerialTelemetrySource::SerialTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    connect(&m_port, &QSerialPort::readyRead, this, [this]() {
        const QByteArray chunk = m_port.readAll();
        if (!chunk.isEmpty())
            emit bytesReceived(chunk);
    });
    connect(&m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError err) {
        if (err == QSerialPort::NoError || err == QSerialPort::TimeoutError)
            return;
        emit errorOccurred(QStringLiteral("Serial error: %1").arg(m_port.errorString()));
        if (err == QSerialPort::ResourceError || err == QSerialPort::DeviceNotFoundError)
            close();
    });
}

SerialTelemetrySource::~SerialTelemetrySource()
{
    close();
}

QString SerialTelemetrySource::endpointSummary() const
{
    return m_portName.isEmpty() ? QStringLiteral("Serial") : QStringLiteral("%1 · %2").arg(m_portName).arg(m_baudRate);
}

bool SerialTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();
    m_portName = params.value(QStringLiteral("portName")).toString().trimmed();
    m_baudRate = params.value(QStringLiteral("baudRate"), 115200).toInt();
    if (m_portName.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Please select a serial / USB-CDC port");
        return false;
    }

    m_port.setPortName(m_portName);
    m_port.setBaudRate(m_baudRate);
    m_port.setDataBits(QSerialPort::Data8);
    m_port.setStopBits(QSerialPort::OneStop);
    m_port.setParity(QSerialPort::NoParity);
    m_port.setFlowControl(QSerialPort::NoFlowControl);
    m_port.setReadBufferSize(512 * 1024);

    if (!m_port.open(QIODevice::ReadWrite)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to open %1: %2").arg(m_portName, m_port.errorString());
        return false;
    }

    m_port.setDataTerminalReady(true);
    m_port.setRequestToSend(false);
    m_port.clear(QSerialPort::AllDirections);

    emit connectedChanged(true);
    return true;
}

void SerialTelemetrySource::close()
{
    if (m_port.isOpen()) {
        m_port.close();
        emit connectedChanged(false);
    }
}

bool SerialTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!m_port.isOpen()) {
        if (errorOut) *errorOut = QStringLiteral("Serial port is not open");
        return false;
    }
    if (m_port.write(data) < 0) {
        if (errorOut) *errorOut = m_port.errorString();
        return false;
    }
    return true;
}

// ── 2. TCP / RTT Bridge Transport ────────────────────────────────────
TcpTelemetrySource::TcpTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    connect(&m_socket, &QTcpSocket::readyRead, this, [this]() {
        const QByteArray chunk = m_socket.readAll();
        if (!chunk.isEmpty())
            emit bytesReceived(chunk);
    });
    connect(&m_socket, &QTcpSocket::connected, this, [this]() {
        m_socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);
        emit connectedChanged(true);
    });
    connect(&m_socket, &QTcpSocket::disconnected, this, [this]() {
        emit connectedChanged(false);
    });
    connect(&m_socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        emit errorOccurred(QStringLiteral("TCP/RTT error (%1:%2): %3")
                               .arg(m_host).arg(m_port).arg(m_socket.errorString()));
        emit connectedChanged(false);
    });
}

TcpTelemetrySource::~TcpTelemetrySource()
{
    close();
}

QString TcpTelemetrySource::endpointSummary() const
{
    return QStringLiteral("%1:%2").arg(m_host).arg(m_port);
}

bool TcpTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();
    m_host = params.value(QStringLiteral("host"), QStringLiteral("127.0.0.1")).toString().trimmed();
    m_port = static_cast<quint16>(params.value(QStringLiteral("port"), 19021).toUInt());
    if (m_host.isEmpty() || m_port == 0) {
        if (errorOut) *errorOut = QStringLiteral("Invalid TCP / RTT Bridge host or port");
        return false;
    }
    m_socket.connectToHost(m_host, m_port);
    return true;
}

void TcpTelemetrySource::close()
{
    if (m_socket.state() != QAbstractSocket::UnconnectedState) {
        m_socket.abort();
        emit connectedChanged(false);
    }
}

bool TcpTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!isConnected()) {
        if (errorOut) *errorOut = QStringLiteral("TCP / RTT socket is not connected");
        return false;
    }
    if (m_socket.write(data) < 0) {
        if (errorOut) *errorOut = m_socket.errorString();
        return false;
    }
    return true;
}

// ── 3. UDP Transport ─────────────────────────────────────────────────
UdpTelemetrySource::UdpTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    connect(&m_socket, &QUdpSocket::readyRead, this, [this]() {
        while (m_socket.hasPendingDatagrams()) {
            const QNetworkDatagram dg = m_socket.receiveDatagram();
            if (dg.isValid() && !dg.data().isEmpty()) {
                if (m_remoteHost.isEmpty() && !dg.senderAddress().isNull()) {
                    m_remoteHost = dg.senderAddress().toString();
                    m_remotePort = static_cast<quint16>(dg.senderPort());
                }
                emit bytesReceived(dg.data());
            }
        }
    });
}

UdpTelemetrySource::~UdpTelemetrySource()
{
    close();
}

QString UdpTelemetrySource::endpointSummary() const
{
    return QStringLiteral("UDP :%1").arg(m_listenPort);
}

bool UdpTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();
    m_listenPort = static_cast<quint16>(params.value(QStringLiteral("listenPort"), 9000).toUInt());
    m_remoteHost = params.value(QStringLiteral("remoteHost"), QStringLiteral("127.0.0.1")).toString().trimmed();
    m_remotePort = static_cast<quint16>(params.value(QStringLiteral("remotePort"), 9001).toUInt());
    if (m_listenPort == 0) {
        if (errorOut) *errorOut = QStringLiteral("Invalid UDP listen port");
        return false;
    }
    if (!m_socket.bind(QHostAddress::AnyIPv4, m_listenPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to bind UDP port %1: %2").arg(m_listenPort).arg(m_socket.errorString());
        return false;
    }
    m_bound = true;
    emit connectedChanged(true);
    return true;
}

void UdpTelemetrySource::close()
{
    if (m_bound) {
        m_socket.close();
        m_bound = false;
        emit connectedChanged(false);
    }
}

bool UdpTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!m_bound) {
        if (errorOut) *errorOut = QStringLiteral("UDP socket is not bound");
        return false;
    }
    if (m_remoteHost.isEmpty() || m_remotePort == 0) {
        if (errorOut) *errorOut = QStringLiteral("Set UDP target host/port to send commands");
        return false;
    }
    if (m_socket.writeDatagram(data, QHostAddress(m_remoteHost), m_remotePort) < 0) {
        if (errorOut) *errorOut = m_socket.errorString();
        return false;
    }
    return true;
}

// ── 4. Local External Feeder Transport (Named Pipe + Local UDP) ──────
LocalFeederTelemetrySource::LocalFeederTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    connect(&m_pipeServer, &QLocalServer::newConnection, this, &LocalFeederTelemetrySource::onNewPipeConnection);
    connect(&m_udpSocket, &QUdpSocket::readyRead, this, &LocalFeederTelemetrySource::onUdpReadyRead);
}

LocalFeederTelemetrySource::~LocalFeederTelemetrySource()
{
    close();
}

QString LocalFeederTelemetrySource::endpointSummary() const
{
    return QStringLiteral("Pipe:%1 · UDP:%2").arg(m_pipeName).arg(m_udpPort);
}

bool LocalFeederTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();
    m_pipeName = params.value(QStringLiteral("feederPipeName"), QStringLiteral("EmbStation.Scope")).toString().trimmed();
    if (m_pipeName.isEmpty())
        m_pipeName = QStringLiteral("EmbStation.Scope");
    m_udpPort = static_cast<quint16>(params.value(QStringLiteral("feederUdpPort"), 19520).toUInt());
    if (m_udpPort == 0)
        m_udpPort = 19520;

    QLocalServer::removeServer(m_pipeName);
    const bool pipeOk = m_pipeServer.listen(m_pipeName);
    const bool udpOk = m_udpSocket.bind(QHostAddress::LocalHost, m_udpPort,
                                        QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint);

    if (!pipeOk && !udpOk) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to start Local Feeder (Pipe: %1, UDP: %2)")
                            .arg(m_pipeServer.errorString(), m_udpSocket.errorString());
        }
        close();
        return false;
    }

    m_listening = true;
    emit connectedChanged(true);
    return true;
}

void LocalFeederTelemetrySource::close()
{
    for (QLocalSocket *sock : m_pipeClients) {
        if (sock) {
            sock->disconnect(this);
            sock->abort();
            sock->deleteLater();
        }
    }
    m_pipeClients.clear();

    if (m_pipeServer.isListening())
        m_pipeServer.close();
    if (m_udpSocket.state() != QAbstractSocket::UnconnectedState)
        m_udpSocket.close();

    m_lastUdpHost.clear();
    m_lastUdpPort = 0;

    if (m_listening) {
        m_listening = false;
        emit connectedChanged(false);
    }
}

bool LocalFeederTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!m_listening) {
        if (errorOut) *errorOut = QStringLiteral("Local Feeder is not listening");
        return false;
    }

    bool sentAny = false;
    for (QLocalSocket *sock : m_pipeClients) {
        if (sock && sock->state() == QLocalSocket::ConnectedState) {
            if (sock->write(data) >= 0)
                sentAny = true;
        }
    }
    if (!m_lastUdpHost.isEmpty() && m_lastUdpPort > 0) {
        if (m_udpSocket.writeDatagram(data, QHostAddress(m_lastUdpHost), m_lastUdpPort) >= 0)
            sentAny = true;
    }

    if (!sentAny && errorOut)
        *errorOut = QStringLiteral("No external feeder client connected yet");
    return sentAny;
}

void LocalFeederTelemetrySource::onNewPipeConnection()
{
    while (m_pipeServer.hasPendingConnections()) {
        QLocalSocket *client = m_pipeServer.nextPendingConnection();
        if (!client)
            continue;
        m_pipeClients.push_back(client);
        connect(client, &QLocalSocket::readyRead, this, [this, client]() {
            const QByteArray chunk = client->readAll();
            if (!chunk.isEmpty())
                emit bytesReceived(chunk);
        });
        connect(client, &QLocalSocket::disconnected, this, [this, client]() {
            m_pipeClients.removeOne(client);
            client->deleteLater();
        });
    }
}

void LocalFeederTelemetrySource::onUdpReadyRead()
{
    while (m_udpSocket.hasPendingDatagrams()) {
        const QNetworkDatagram dg = m_udpSocket.receiveDatagram();
        if (dg.isValid() && !dg.data().isEmpty()) {
            if (!dg.senderAddress().isNull() && dg.senderPort() > 0) {
                m_lastUdpHost = dg.senderAddress().toString();
                m_lastUdpPort = static_cast<quint16>(dg.senderPort());
            }
            emit bytesReceived(dg.data());
        }
    }
}
