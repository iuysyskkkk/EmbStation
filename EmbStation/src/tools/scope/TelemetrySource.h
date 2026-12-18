#ifndef TELEMETRYSOURCE_H
#define TELEMETRYSOURCE_H

#include "TelemetryProtocol.h"

#include <QByteArray>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QSerialPort>
#include <QString>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QVariantMap>
#include <QVector>

class ITelemetrySource : public QObject
{
    Q_OBJECT
public:
    explicit ITelemetrySource(QObject *parent = nullptr) : QObject(parent) {}
    ~ITelemetrySource() override = default;

    virtual QString sourceType() const = 0;
    virtual bool isConnected() const = 0;
    virtual QString endpointSummary() const = 0;
    virtual bool open(const QVariantMap &params, QString *errorOut) = 0;
    virtual void close() = 0;
    virtual bool sendBytes(const QByteArray &data, QString *errorOut) = 0;

signals:
    void bytesReceived(const QByteArray &data);
    void connectedChanged(bool connected);
    void errorOccurred(const QString &message);
};

// 1. UART / USB-CDC / VCP Serial Source
class SerialTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit SerialTelemetrySource(QObject *parent = nullptr);
    ~SerialTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("UART / USB-CDC"); }
    bool isConnected() const override { return m_port.isOpen(); }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

private:
    QSerialPort m_port;
    QString m_portName;
    int m_baudRate = 115200;
};

// 2. TCP Client Source (J-Link RTT 127.0.0.1:19021, OpenOCD RTT 127.0.0.1:9090, or custom TCP)
class TcpTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit TcpTelemetrySource(QObject *parent = nullptr);
    ~TcpTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("J-Link RTT / TCP"); }
    bool isConnected() const override { return m_socket.state() == QAbstractSocket::ConnectedState; }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

private:
    QTcpSocket m_socket;
    QString m_host = QStringLiteral("127.0.0.1");
    quint16 m_port = 19021;
};

// 3. UDP Telemetry Source (Wi-Fi / Ethernet / USB-RNDIS)
class UdpTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit UdpTelemetrySource(QObject *parent = nullptr);
    ~UdpTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("UDP"); }
    bool isConnected() const override { return m_bound; }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

private:
    QUdpSocket m_socket;
    bool m_bound = false;
    quint16 m_listenPort = 9000;
    QString m_remoteHost = QStringLiteral("127.0.0.1");
    quint16 m_remotePort = 9001;
};

// 4. Local External Feeder Source (Windows Named Pipe + Local UDP 127.0.0.1:19520)
// Allows external Python/C++/Rust/CAN scripts to push standard EmbPlot frames straight into Wave Scope.
class LocalFeederTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit LocalFeederTelemetrySource(QObject *parent = nullptr);
    ~LocalFeederTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("Local Feeder"); }
    bool isConnected() const override { return m_listening; }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

    int connectedPipeClients() const { return m_pipeClients.size(); }

private slots:
    void onNewPipeConnection();
    void onUdpReadyRead();

private:
    QLocalServer m_pipeServer;
    QVector<QLocalSocket *> m_pipeClients;
    QUdpSocket m_udpSocket;
    bool m_listening = false;
    QString m_pipeName = QStringLiteral("EmbStation.Scope");
    quint16 m_udpPort = 19520;
    QString m_lastUdpHost;
    quint16 m_lastUdpPort = 0;
};

// 5. Built-in Multi-Stream Motor FOC + Logic/FSM Simulator
// In EmbPlot mode emits Stream 0 (250 Hz analog FOC batch) + Stream 1 (event-driven Hall/PWM/FSM logic) + Markers.
class MotorSimTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit MotorSimTelemetrySource(QObject *parent = nullptr);
    ~MotorSimTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("Motor FOC Sim"); }
    bool isConnected() const override { return m_running; }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

    void setProtocolId(const QString &protoId) { m_protocolId = protoId; }

private slots:
    void onTick();

private:
    void emitEmbPlotSchemas();
    uint8_t computeHallBits(double elecAngleRad, bool pwmOn) const;
    uint8_t computeFsmState() const;

    QTimer m_timer;
    bool m_running = false;
    QString m_protocolId = QStringLiteral("embplot");
    uint16_t m_seq = 0;
    double m_t = 0.0;
    double m_elecAngle = 0.0;
    double m_targetRpm = 1500.0;
    double m_actualRpm = 0.0;
    double m_kp = 0.08;
    double m_loadTorque = 1.2;
    double m_tempC = 38.0;
    uint8_t m_lastDioBits = 0xFF;
    uint8_t m_lastFsmState = 0xFF;
};

#endif // TELEMETRYSOURCE_H
