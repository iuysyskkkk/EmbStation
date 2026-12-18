#ifndef USBTRANSPORTS_H
#define USBTRANSPORTS_H

#include "ITransportSource.h"

#include <QMutex>
#include <QString>
#include <QThread>
#include <QVector>
#include <atomic>

// Native Windows USB HID Transport (hid.dll + setupapi.dll, zero third-party DLLs)
class UsbHidTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit UsbHidTelemetrySource(QObject *parent = nullptr);
    ~UsbHidTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("USB HID"); }
    bool isConnected() const override { return m_connected.load(); }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

    static QVector<UsbEndpointDeviceInfo> enumerateDevices(bool includeSystemHid = false);
    static QByteArray buildOutputReportPacket(const QByteArray &chunk, int outputReportLen, quint8 reportId);
    static QByteArray extractInputPayload(const QByteArray &rawReport, bool stripReportId);

private:
    void runReader();

    QThread *m_worker = nullptr;
    std::atomic<bool> m_stop{ false };
    std::atomic<bool> m_connected{ false };

    QString m_devicePath;
    QString m_displayLabel;
    bool m_stripReportId = true;
    quint8 m_txReportId = 0;
    int m_inputReportLen = 65;
    int m_outputReportLen = 65;

    void *m_handle = nullptr;    // HANDLE
    void *m_stopEvent = nullptr; // HANDLE
    QMutex m_writeMutex;
};

// Native Windows USB Bulk Transport (winusb.dll + setupapi.dll, zero third-party DLLs)
class WinUsbTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit WinUsbTelemetrySource(QObject *parent = nullptr);
    ~WinUsbTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("USB Bulk (WinUSB)"); }
    bool isConnected() const override { return m_connected.load(); }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

    static QVector<UsbEndpointDeviceInfo> enumerateDevices(const QString &extraGuidText = QString());

private:
    void runReader();

    QThread *m_worker = nullptr;
    std::atomic<bool> m_stop{ false };
    std::atomic<bool> m_connected{ false };

    QString m_devicePath;
    QString m_displayLabel;
    int m_interfaceIndex = 0;
    quint8 m_inPipeId = 0;
    quint8 m_outPipeId = 0;
    int m_maxPacketSize = 64;

    void *m_deviceHandle = nullptr;     // HANDLE
    void *m_winUsbRoot = nullptr;       // WINUSB_INTERFACE_HANDLE
    void *m_winUsbInterface = nullptr;  // WINUSB_INTERFACE_HANDLE
    void *m_stopEvent = nullptr;        // HANDLE
    QMutex m_writeMutex;
};

#endif // USBTRANSPORTS_H
