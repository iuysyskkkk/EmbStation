#ifndef ITRANSPORTSOURCE_H
#define ITRANSPORTSOURCE_H

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QVector>

struct SerialPortDeviceInfo {
    QString portName;
    QString displayName;
    QString description;
    QString manufacturer;
    bool isUsb = false;
};

struct UsbEndpointDeviceInfo {
    QString path;
    QString displayName;
    quint16 vid = 0;
    quint16 pid = 0;
    quint16 usagePage = 0;
    quint16 usage = 0;
    int inputReportLen = 0;
    int outputReportLen = 0;
    QString interfaceGuid;
};

// Shared abstract transport interface reused across Serial/RTT, Wave Scope, and future tools.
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

using ITransportSource = ITelemetrySource;

namespace DeviceDiscovery {
QVector<SerialPortDeviceInfo> enumerateSerialPorts();
} // namespace DeviceDiscovery

#endif // ITRANSPORTSOURCE_H
