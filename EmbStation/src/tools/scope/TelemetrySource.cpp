#include "TelemetrySource.h"

#include <QHostAddress>
#include <QNetworkDatagram>
#include <QRegularExpression>
#include <cmath>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
}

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

// ── 4. Local External Feeder Source (Named Pipe + Local UDP) ──────────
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

// ── 5. Built-in Multi-Stream Motor FOC + Logic/FSM Simulator ──────────
MotorSimTelemetrySource::MotorSimTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    m_timer.setInterval(20); // 50 Hz timer emitting 5 samples/tick = 250 Hz FOC stream
    connect(&m_timer, &QTimer::timeout, this, &MotorSimTelemetrySource::onTick);
}

MotorSimTelemetrySource::~MotorSimTelemetrySource()
{
    close();
}

QString MotorSimTelemetrySource::endpointSummary() const
{
    return (m_protocolId == QStringLiteral("embplot"))
               ? QStringLiteral("Motor FOC Sim · 2 Streams (Analog + Logic)")
               : QStringLiteral("Motor FOC Sim · 250 Hz");
}

void MotorSimTelemetrySource::emitEmbPlotSchemas()
{
    // Stream 0: 250 Hz Analog FOC telemetry (DATA_UNIFORM float32)
    static const QByteArray kAnalogSchema = QByteArrayLiteral(
        "{\"name\":\"FOC_Fast\",\"mode\":\"periodic\",\"fs\":250,\"ch\":["
        "{\"n\":\"Id\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Current (A)\",\"c\":\"#0071E3\"},"
        "{\"n\":\"Iq\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Current (A)\",\"c\":\"#30D158\"},"
        "{\"n\":\"Target_RPM\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"rpm\",\"g\":\"Speed (RPM)\",\"c\":\"#FF9F0A\"},"
        "{\"n\":\"Speed_RPM\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"rpm\",\"g\":\"Speed (RPM)\",\"c\":\"#BF5AF2\"},"
        "{\"n\":\"Vbus_V\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"V\",\"g\":\"Bus & Temp\",\"c\":\"#64D2FF\"},"
        "{\"n\":\"Temp_C\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"C\",\"g\":\"Bus & Temp\",\"c\":\"#FF453A\"}"
        "]}");

    // Stream 1: Event-driven Digital Hall + PWM_EN bitfield (1B) + FSM enum (1B)
    static const QByteArray kLogicSchema = QByteArrayLiteral(
        "{\"name\":\"Motor_Logic\",\"mode\":\"event\",\"ch\":["
        "{\"n\":\"Hall_A\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":0,\"g\":\"Logic & FSM\",\"c\":\"#0071E3\"},"
        "{\"n\":\"Hall_B\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":1,\"g\":\"Logic & FSM\",\"c\":\"#30D158\"},"
        "{\"n\":\"Hall_C\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":2,\"g\":\"Logic & FSM\",\"c\":\"#FF9F0A\"},"
        "{\"n\":\"PWM_EN\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":3,\"g\":\"Logic & FSM\",\"c\":\"#FF375F\"},"
        "{\"n\":\"FSM\",\"kind\":\"state\",\"t\":\"u8\",\"byte\":1,\"g\":\"Logic & FSM\",\"c\":\"#5E5CE6\","
        "\"map\":{\"0\":\"IDLE\",\"1\":\"ACCEL\",\"2\":\"RUN\",\"3\":\"BRAKE\"}}"
        "]}");

    QByteArray initFrames;
    initFrames.append(EmbPlotCodec::encodeSchema(0, kAnalogSchema, m_seq++, true));
    initFrames.append(EmbPlotCodec::encodeSchema(1, kLogicSchema, m_seq++, true));
    initFrames.append(EmbPlotCodec::encodeMarker(QStringLiteral("FOC Start (1500 RPM)"), 0, true, 0, false, m_seq++, true));
    emit bytesReceived(initFrames);
}

uint8_t MotorSimTelemetrySource::computeHallBits(double elecAngleRad, bool pwmOn) const
{
    double deg = std::fmod(elecAngleRad * 180.0 / 3.14159265358979323846, 360.0);
    if (deg < 0.0)
        deg += 360.0;
    uint8_t bits = 0;
    if (deg < 180.0) bits |= (1u << 0);                   // Hall A
    if (deg >= 120.0 && deg < 300.0) bits |= (1u << 1);   // Hall B
    if (deg >= 240.0 || deg < 60.0) bits |= (1u << 2);    // Hall C
    if (pwmOn) bits |= (1u << 3);                         // PWM_EN
    return bits;
}

uint8_t MotorSimTelemetrySource::computeFsmState() const
{
    if (std::abs(m_targetRpm) < 1.0 && std::abs(m_actualRpm) < 25.0)
        return 0; // IDLE
    if (std::abs(m_targetRpm) < 1.0 && std::abs(m_actualRpm) >= 25.0)
        return 3; // BRAKE
    if (std::abs(m_targetRpm - m_actualRpm) > 80.0)
        return 1; // ACCEL
    return 2;     // RUN
}

bool MotorSimTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    Q_UNUSED(errorOut)
    const QString protoHint = params.value(QStringLiteral("protocol")).toString().trimmed().toLower();
    if (protoHint.contains(QStringLiteral("csv")) || protoHint.contains(QStringLiteral("text")))
        m_protocolId = QStringLiteral("csv");
    else if (protoHint.contains(QStringLiteral("float")))
        m_protocolId = QStringLiteral("justfloat");
    else
        m_protocolId = QStringLiteral("embplot");

    m_seq = 0;
    m_t = 0.0;
    m_elecAngle = 0.0;
    m_actualRpm = 0.0;
    m_targetRpm = 1500.0;
    m_kp = 0.08;
    m_loadTorque = 1.2;
    m_tempC = 38.0;
    m_lastDioBits = 0xFF;
    m_lastFsmState = 0xFF;
    m_running = true;
    emit connectedChanged(true);

    if (m_protocolId == QStringLiteral("embplot"))
        emitEmbPlotSchemas();

    m_timer.start();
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

    QString markerText;
    uint8_t markerLevel = 0;

    auto m = kSpeedRe.match(cmd);
    if (m.hasMatch()) {
        m_targetRpm = qBound(-6000.0, m.captured(1).toDouble(), 6000.0);
        markerText = QStringLiteral("Target -> %1 RPM").arg(m_targetRpm, 0, 'f', 0);
    }
    m = kKpRe.match(cmd);
    if (m.hasMatch()) {
        m_kp = qBound(0.01, m.captured(1).toDouble(), 1.0);
        markerText = QStringLiteral("Kp -> %1").arg(m_kp, 0, 'f', 3);
    }
    m = kLoadRe.match(cmd);
    if (m.hasMatch()) {
        m_loadTorque = qBound(0.0, m.captured(1).toDouble(), 10.0);
        markerText = QStringLiteral("Load -> %1 Nm").arg(m_loadTorque, 0, 'f', 2);
    }
    if (cmd.compare(QStringLiteral("STOP"), Qt::CaseInsensitive) == 0) {
        m_targetRpm = 0.0;
        markerText = QStringLiteral("Motor STOP");
        markerLevel = 1;
    }

    if (!markerText.isEmpty() && m_protocolId == QStringLiteral("embplot")) {
        const uint64_t tsUs = static_cast<uint64_t>(m_t * 1e6);
        emit bytesReceived(EmbPlotCodec::encodeMarker(markerText, markerLevel, true, tsUs, false, m_seq++, true));
    }
    return true;
}

void MotorSimTelemetrySource::onTick()
{
    QByteArray batch;
    constexpr int kSamplesPerTick = 5;
    constexpr double kDt = 0.004; // 250 Hz (4000 us)
    constexpr uint32_t kDtUs = 4000;

    QVector<float> embUniformVals;
    QVector<uint64_t> logicTimestamps;
    QVector<QByteArray> logicRecords;
    const uint64_t t0Us = static_cast<uint64_t>((m_t + kDt) * 1e6);

    if (m_protocolId == QStringLiteral("embplot"))
        embUniformVals.reserve(kSamplesPerTick * 6);

    for (int s = 0; s < kSamplesPerTick; ++s) {
        m_t += kDt;
        const double err = m_targetRpm - m_actualRpm;
        const double iq = qBound(-25.0, err * m_kp * 0.25 + m_loadTorque * 2.2 + 0.35 * std::sin(m_t * 18.0), 25.0);
        const double id = 0.15 * std::cos(m_t * 24.0) + 0.04 * std::sin(m_t * 63.0);
        m_actualRpm += (iq - m_loadTorque * 2.15) * 42.0 * kDt;
        const double vbus = 24.0 - std::abs(iq) * 0.045 + 0.06 * std::sin(m_t * 31.0);
        m_tempC = 38.0 + std::abs(iq) * 0.65 + 0.2 * std::sin(m_t * 1.5);

        // Advance visual Hall electrical angle smoothly proportional to RPM (scaled for clear waveform view)
        m_elecAngle = std::fmod(m_elecAngle + (m_actualRpm / 600.0) * kTwoPi * kDt, kTwoPi);

        if (m_protocolId == QStringLiteral("csv")) {
            batch.append(QStringLiteral("Id:%1,Iq:%2,Target_RPM:%3,Speed_RPM:%4,Vbus_V:%5,Temp_C:%6\n")
                             .arg(id, 0, 'f', 3)
                             .arg(iq, 0, 'f', 3)
                             .arg(m_targetRpm, 0, 'f', 1)
                             .arg(m_actualRpm, 0, 'f', 1)
                             .arg(vbus, 0, 'f', 2)
                             .arg(m_tempC, 0, 'f', 2)
                             .toLatin1());
        } else if (m_protocolId == QStringLiteral("justfloat")) {
            batch.append(JustFloatCodec::encodeJustFloat({
                static_cast<float>(id), static_cast<float>(iq),
                static_cast<float>(m_targetRpm), static_cast<float>(m_actualRpm),
                static_cast<float>(vbus), static_cast<float>(m_tempC)
            }));
        } else {
            embUniformVals.push_back(static_cast<float>(id));
            embUniformVals.push_back(static_cast<float>(iq));
            embUniformVals.push_back(static_cast<float>(m_targetRpm));
            embUniformVals.push_back(static_cast<float>(m_actualRpm));
            embUniformVals.push_back(static_cast<float>(vbus));
            embUniformVals.push_back(static_cast<float>(m_tempC));

            const uint8_t fsm = computeFsmState();
            const uint8_t dio = computeHallBits(m_elecAngle, fsm != 0);
            if (dio != m_lastDioBits || fsm != m_lastFsmState) {
                m_lastDioBits = dio;
                m_lastFsmState = fsm;
                logicTimestamps.push_back(static_cast<uint64_t>(m_t * 1e6));
                QByteArray rec(2, '\0');
                rec[0] = static_cast<char>(dio);
                rec[1] = static_cast<char>(fsm);
                logicRecords.push_back(rec);
            }
        }
    }

    if (m_protocolId == QStringLiteral("embplot")) {
        batch.append(EmbPlotCodec::encodeUniformFloat32(
            0, embUniformVals, 6, kSamplesPerTick, true, t0Us, kDtUs, false, m_seq++, true));
        if (!logicRecords.isEmpty()) {
            batch.append(EmbPlotCodec::encodeMixedEvent(
                1, logicTimestamps, logicRecords, 2, false, m_seq++, true));
        }
    }

    emit bytesReceived(batch);
}
