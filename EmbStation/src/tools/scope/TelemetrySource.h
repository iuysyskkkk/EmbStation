#ifndef TELEMETRYSOURCE_H
#define TELEMETRYSOURCE_H

#include "TelemetryProtocol.h"

#include <QByteArray>
#include <QObject>
#include <QSerialPort>
#include <QString>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QVariantMap>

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

// 4. Built-in Motor FOC Simulator (500 Hz 6-channel motor telemetry, responds to SPEED=/KP=/LOAD= commands)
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

    void setProtocol(TelemetryProtocolParser::Protocol proto) { m_protocol = proto; }

private slots:
    void onTick();

private:
    QTimer m_timer;
    bool m_running = false;
    TelemetryProtocolParser::Protocol m_protocol = TelemetryProtocolParser::Protocol::AutoTextCsv;
    double m_t = 0.0;
    double m_targetRpm = 1500.0;
    double m_actualRpm = 0.0;
    double m_kp = 0.08;
    double m_loadTorque = 1.2;
    double m_tempC = 38.0;
};

#endif // TELEMETRYSOURCE_H
