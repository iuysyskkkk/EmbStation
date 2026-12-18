#ifndef STREAMTRANSPORTS_H
#define STREAMTRANSPORTS_H

#include "ITransportSource.h"

#include <QLocalServer>
#include <QLocalSocket>
#include <QSerialPort>
#include <QTcpSocket>
#include <QUdpSocket>

// 1. Serial / COM / USB-CDC Transport
class SerialTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit SerialTelemetrySource(QObject *parent = nullptr);
    ~SerialTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("Serial (COM / CDC)"); }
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

// 2. TCP / RTT Bridge Transport (Ozone/JLinkGDBServer 19021, OpenOCD 9090, or custom TCP)
class TcpTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit TcpTelemetrySource(QObject *parent = nullptr);
    ~TcpTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("TCP / RTT Bridge"); }
    bool isConnected() const override { return m_socket.state() == QAbstractSocket::ConnectedState; }
    bool isActive() const { return m_socket.state() != QAbstractSocket::UnconnectedState; }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

private:
    QTcpSocket m_socket;
    QString m_host = QStringLiteral("127.0.0.1");
    quint16 m_port = 19021;
};

// 3. UDP Transport (Wi-Fi / Ethernet / USB-RNDIS)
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

// 4. Local External Feeder Transport (Windows Named Pipe + Local UDP 127.0.0.1:19520)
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

#endif // STREAMTRANSPORTS_H
