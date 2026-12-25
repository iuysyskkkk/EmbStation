#ifndef SERIALWORKER_H
#define SERIALWORKER_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QSerialPort>
#include <QString>
#include <QTimer>
#include <QVector>

#include "SerialLogModel.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

class SerialWorker : public QObject
{
    Q_OBJECT
public:
    explicit SerialWorker(QObject *parent = nullptr);
    ~SerialWorker() override;

public slots:
    void openPort(const QString &portName,
                  int baudRate,
                  int dataBits,
                  int stopBits,
                  int parity,
                  int flowControl,
                  bool dtr,
                  bool rts,
                  const QString &portHint);
    void closePort();
    void forceCloseExternal(const QString &reason);
    void sendBytes(const QByteArray &payload);
    void setDtr(bool enabled);
    void setRts(bool enabled);
    void setFrameTimeoutMs(int ms);
    void setBatchFlushMs(int ms);
    void startCapture(const QString &filePath);
    void stopCapture();

signals:
    void portOpened(const QString &portName, int baudRate);
    void portClosed(const QString &portName, const QString &reason);
    void portError(const QString &message);
    void entriesReady(const QVector<SerialLogEntry> &entries, qint64 rxDelta, qint64 txDelta);
    void captureStateChanged(bool active, const QString &path, const QString &error);

private slots:
    void onPollRead();
    void onFrameIdleTimeout();
    void onBatchFlush();
    void onQtReadyRead();
    void onQtError(QSerialPort::SerialPortError error);

private:
    void initTimers();
    void handleRxBytes(const QByteArray &data);
    void flushRxBuffer();
    void queueEntry(const SerialLogEntry &entry, qint64 rxAdd = 0, qint64 txAdd = 0);
    void writeCaptureEntry(const SerialLogEntry &entry);
    void forceCloseOnDeviceLoss(const QString &reason);
    static QString nowTimestamp();

    QTimer *m_pollTimer = nullptr;
    QTimer *m_frameTimer = nullptr;
    QTimer *m_batchTimer = nullptr;

    QByteArray m_rxBuffer;
    QVector<SerialLogEntry> m_pendingEntries;
    qint64 m_pendingRxDelta = 0;
    qint64 m_pendingTxDelta = 0;

    int m_frameTimeoutMs = 25;
    int m_batchFlushMs = 25;
    bool m_dtr = true;
    bool m_rts = false;
    QString m_activePort;

    QFile m_captureFile;
    QString m_capturePath;
    QElapsedTimer m_captureFlushClock;
    bool m_captureDirty = false;

#ifdef Q_OS_WIN
    HANDLE m_winHandle = INVALID_HANDLE_VALUE;
#else
    QSerialPort *m_serial = nullptr;
#endif
};

#endif // SERIALWORKER_H
