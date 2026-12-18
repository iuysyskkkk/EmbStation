#include "TelemetrySource.h"

#include <QHostAddress>
#include <QNetworkDatagram>
#include <QRegularExpression>
#include <cmath>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// ── 1. Serial / USB-CDC Telemetry Source ──────────────────────────────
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

    // Assert DTR for STM32 / ESP32 / RP2040 USB-CDC devices that wait for host DTR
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
    const qint64 n = m_port.write(data);
    if (n < 0) {
        if (errorOut) *errorOut = m_port.errorString();
        return false;
    }
    return true;
}

// ── 2. TCP / J-Link RTT Telemetry Source ──────────────────────────────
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
        if (errorOut) *errorOut = QStringLiteral("Invalid TCP / J-Link RTT host or port");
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

// ── 3. UDP Telemetry Source ───────────────────────────────────────────
UdpTelemetrySource::UdpTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    connect(&m_socket, &QUdpSocket::readyRead, this, [this]() {
        while (m_socket.hasPendingDatagrams()) {
            const QNetworkDatagram dg = m_socket.receiveDatagram();
            if (dg.isValid() && !dg.data().isEmpty()) {
                // Remember last sender as fallback target if remote host is unset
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

// ── 4. Built-in Motor FOC Telemetry Simulator ─────────────────────────
MotorSimTelemetrySource::MotorSimTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    m_timer.setInterval(20); // 50 Hz timer emitting 5 samples/tick = 250 Hz realistic FOC stream
    connect(&m_timer, &QTimer::timeout, this, &MotorSimTelemetrySource::onTick);
}

MotorSimTelemetrySource::~MotorSimTelemetrySource()
{
    close();
}

QString MotorSimTelemetrySource::endpointSummary() const
{
    return QStringLiteral("Motor FOC Sim · 250 Hz");
}

bool MotorSimTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    Q_UNUSED(errorOut)
    m_protocol = TelemetryProtocolParser::parseProtocolName(params.value(QStringLiteral("protocol")).toString());
    m_t = 0.0;
    m_actualRpm = 0.0;
    m_targetRpm = 1500.0;
    m_kp = 0.08;
    m_loadTorque = 1.2;
    m_tempC = 38.0;
    m_running = true;
    m_timer.start();
    emit connectedChanged(true);
    return true;
}

void MotorSimTelemetrySource::close()
{
    if (m_running) {
        m_timer.stop();
        m_running = false;
        emit connectedChanged(false);
    }
}

bool MotorSimTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!m_running) {
        if (errorOut) *errorOut = QStringLiteral("Simulator is not running");
        return false;
    }
    const QString cmd = QString::fromUtf8(data).trimmed();
    static const QRegularExpression kSpeedRe(QStringLiteral("SPEED\\s*[=:]\\s*(-?[0-9]+(?:\\.[0-9]+)?)"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kKpRe(QStringLiteral("KP\\s*[=:]\\s*([0-9]+(?:\\.[0-9]+)?)"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kLoadRe(QStringLiteral("LOAD\\s*[=:]\\s*([0-9]+(?:\\.[0-9]+)?)"),
                                            QRegularExpression::CaseInsensitiveOption);

    auto m = kSpeedRe.match(cmd);
    if (m.hasMatch())
        m_targetRpm = qBound(-6000.0, m.captured(1).toDouble(), 6000.0);
    m = kKpRe.match(cmd);
    if (m.hasMatch())
        m_kp = qBound(0.01, m.captured(1).toDouble(), 1.0);
    m = kLoadRe.match(cmd);
    if (m.hasMatch())
        m_loadTorque = qBound(0.0, m.captured(1).toDouble(), 10.0);
    if (cmd.compare(QStringLiteral("STOP"), Qt::CaseInsensitive) == 0)
        m_targetRpm = 0.0;
    return true;
}

void MotorSimTelemetrySource::onTick()
{
    QByteArray batch;
    constexpr int kSamplesPerTick = 5;
    constexpr double kDt = 0.004; // 250 Hz

    for (int s = 0; s < kSamplesPerTick; ++s) {
        m_t += kDt;
        // Realistic first-order + slight underdamped FOC speed loop with periodic load ripple
        const double err = m_targetRpm - m_actualRpm;
        const double iq = qBound(-25.0, err * m_kp * 0.25 + m_loadTorque * 2.2 + 0.35 * std::sin(m_t * 18.0), 25.0);
        const double id = 0.15 * std::cos(m_t * 24.0) + 0.04 * std::sin(m_t * 63.0);
        m_actualRpm += (iq - m_loadTorque * 2.15) * 42.0 * kDt;
        const double vbus = 24.0 - std::abs(iq) * 0.045 + 0.06 * std::sin(m_t * 31.0);
        m_tempC = 38.0 + std::abs(iq) * 0.65 + 0.2 * std::sin(m_t * 1.5);

        if (m_protocol == TelemetryProtocolParser::Protocol::AutoTextCsv) {
            batch.append(QStringLiteral("Id:%1,Iq:%2,Target_RPM:%3,Speed_RPM:%4,Vbus_V:%5,Temp_C:%6\n")
                             .arg(id, 0, 'f', 3)
                             .arg(iq, 0, 'f', 3)
                             .arg(m_targetRpm, 0, 'f', 1)
                             .arg(m_actualRpm, 0, 'f', 1)
                             .arg(vbus, 0, 'f', 2)
                             .arg(m_tempC, 0, 'f', 2)
                             .toLatin1());
        } else if (m_protocol == TelemetryProtocolParser::Protocol::JustFloat) {
            batch.append(TelemetryProtocolParser::encodeJustFloat({
                static_cast<float>(id), static_cast<float>(iq),
                static_cast<float>(m_targetRpm), static_cast<float>(m_actualRpm),
                static_cast<float>(vbus), static_cast<float>(m_tempC)
            }));
        } else {
            batch.append(TelemetryProtocolParser::encodeEmbFrameFloat32({
                static_cast<float>(id), static_cast<float>(iq),
                static_cast<float>(m_targetRpm), static_cast<float>(m_actualRpm),
                static_cast<float>(vbus), static_cast<float>(m_tempC)
            }));
        }
    }

    emit bytesReceived(batch);
}
