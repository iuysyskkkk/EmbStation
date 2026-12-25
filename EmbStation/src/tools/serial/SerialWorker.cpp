#include "SerialWorker.h"
#include "core/ProtocolUtils.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>

namespace {
#ifdef Q_OS_WIN
bool isDeviceLossError(DWORD err)
{
    return err == ERROR_ACCESS_DENIED
        || err == ERROR_BAD_COMMAND
        || err == ERROR_GEN_FAILURE
        || err == ERROR_DEVICE_NOT_CONNECTED
        || err == ERROR_OPERATION_ABORTED
        || err == ERROR_INVALID_HANDLE
        || err == ERROR_FILE_NOT_FOUND;
}

QString formatWinError(DWORD err)
{
    LPWSTR msgBuf = nullptr;
    const DWORD size = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        err,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&msgBuf),
        0,
        nullptr);

    QString text;
    if (size > 0 && msgBuf) {
        text = QString::fromWCharArray(msgBuf, static_cast<int>(size)).trimmed();
        LocalFree(msgBuf);
    }
    if (text.isEmpty())
        return QStringLiteral("WinError %1").arg(static_cast<qulonglong>(err));
    return QStringLiteral("%1 (code %2)").arg(text).arg(static_cast<qulonglong>(err));
}
#endif
} // namespace

SerialWorker::SerialWorker(QObject *parent)
    : QObject(parent)
{
}

SerialWorker::~SerialWorker()
{
    stopCapture();
#ifdef Q_OS_WIN
    if (m_winHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(m_winHandle);
        m_winHandle = INVALID_HANDLE_VALUE;
    }
#else
    if (m_serial && m_serial->isOpen())
        m_serial->close();
#endif
}

void SerialWorker::initTimers()
{
    if (!m_pollTimer) {
        m_pollTimer = new QTimer(this);
        m_pollTimer->setInterval(4);
        connect(m_pollTimer, &QTimer::timeout, this, &SerialWorker::onPollRead);
    }
    if (!m_frameTimer) {
        m_frameTimer = new QTimer(this);
        m_frameTimer->setSingleShot(true);
        m_frameTimer->setInterval(m_frameTimeoutMs);
        connect(m_frameTimer, &QTimer::timeout, this, &SerialWorker::onFrameIdleTimeout);
    }
    if (!m_batchTimer) {
        m_batchTimer = new QTimer(this);
        m_batchTimer->setSingleShot(true);
        m_batchTimer->setInterval(m_batchFlushMs);
        connect(m_batchTimer, &QTimer::timeout, this, &SerialWorker::onBatchFlush);
    }
}

QString SerialWorker::nowTimestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

void SerialWorker::openPort(const QString &portName,
                            int baudRate,
                            int dataBits,
                            int stopBits,
                            int parity,
                            int flowControl,
                            bool dtr,
                            bool rts,
                            const QString &portHint)
{
    initTimers();
    const QString trimmedPort = portName.trimmed();
    if (trimmedPort.isEmpty()) {
        emit portError(QStringLiteral("Port name is empty"));
        return;
    }

    m_dtr = dtr;
    m_rts = rts;

#ifdef Q_OS_WIN
    if (m_winHandle != INVALID_HANDLE_VALUE) {
        m_pollTimer->stop();
        CloseHandle(m_winHandle);
        m_winHandle = INVALID_HANDLE_VALUE;
    }

    QString nativePath = trimmedPort.toUpper();
    if (!nativePath.startsWith(QStringLiteral("\\\\.\\")))
        nativePath = QStringLiteral("\\\\.\\") + nativePath;

    const QString hintLower = portHint.toLower();
    const bool isLikelyCdc = hintLower.contains(QStringLiteral("cdc"))
                          || hintLower.contains(QStringLiteral("usb serial device"))
                          || hintLower.contains(QStringLiteral("acm"));

    m_winHandle = CreateFileW(reinterpret_cast<LPCWSTR>(nativePath.utf16()),
                              GENERIC_READ | GENERIC_WRITE,
                              0,
                              nullptr,
                              OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL,
                              nullptr);

    if (m_winHandle == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        const QString msg = QStringLiteral("Open %1 failed: %2").arg(trimmedPort, formatWinError(err));
        SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, msg, false };
        queueEntry(errEntry);
        onBatchFlush();
        emit portError(msg);
        return;
    }

    // Always set non-blocking read / bounded write timeouts so worker never stalls
    COMMTIMEOUTS timeouts;
    ZeroMemory(&timeouts, sizeof(timeouts));
    timeouts.ReadIntervalTimeout = MAXDWORD;
    timeouts.ReadTotalTimeoutMultiplier = 0;
    timeouts.ReadTotalTimeoutConstant = 0;
    timeouts.WriteTotalTimeoutMultiplier = 0;
    timeouts.WriteTotalTimeoutConstant = 300;
    if (!SetCommTimeouts(m_winHandle, &timeouts)) {
        const DWORD err = GetLastError();
        qWarning().noquote() << "[SerialWorker] SetCommTimeouts warning:" << err;
    }

    // Always attempt DCB configuration (baud rate, framing, flow, DTR/RTS)
    DCB dcb;
    ZeroMemory(&dcb, sizeof(dcb));
    dcb.DCBlength = sizeof(DCB);
    if (GetCommState(m_winHandle, &dcb)) {
        dcb.BaudRate = static_cast<DWORD>(baudRate > 0 ? baudRate : 115200);
        dcb.ByteSize = static_cast<BYTE>((dataBits >= 5 && dataBits <= 8) ? dataBits : 8);
        dcb.StopBits = (stopBits == 2) ? TWOSTOPBITS : ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fParity = (parity != 0) ? TRUE : FALSE;

        switch (parity) {
        case 1: dcb.Parity = EVENPARITY; break;
        case 2: dcb.Parity = ODDPARITY; break;
        case 3: dcb.Parity = SPACEPARITY; break;
        case 4: dcb.Parity = MARKPARITY; break;
        default: dcb.Parity = NOPARITY; break;
        }

        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fDsrSensitivity = FALSE;
        dcb.fOutX = FALSE;
        dcb.fInX = FALSE;
        dcb.fDtrControl = m_dtr ? DTR_CONTROL_ENABLE : DTR_CONTROL_DISABLE;
        dcb.fRtsControl = m_rts ? RTS_CONTROL_ENABLE : RTS_CONTROL_DISABLE;

        if (flowControl == 1) {
            dcb.fOutxCtsFlow = TRUE;
            dcb.fRtsControl = RTS_CONTROL_HANDSHAKE;
        } else if (flowControl == 2) {
            dcb.fOutX = TRUE;
            dcb.fInX = TRUE;
        }

        if (!SetCommState(m_winHandle, &dcb)) {
            const DWORD err = GetLastError();
            if (isLikelyCdc) {
                // Some virtual USB CDC drivers reject full DCB updates; keep handle alive & warn
                SerialLogEntry warnEntry{
                    nowTimestamp(),
                    QStringLiteral("INFO"),
                    {},
                    QStringLiteral("CDC driver ignored SetCommState (%1); using driver defaults").arg(formatWinError(err)),
                    false
                };
                queueEntry(warnEntry);
            } else {
                CloseHandle(m_winHandle);
                m_winHandle = INVALID_HANDLE_VALUE;
                const QString msg = QStringLiteral("Configure %1 failed: %2").arg(trimmedPort, formatWinError(err));
                SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, msg, false };
                queueEntry(errEntry);
                onBatchFlush();
                emit portError(msg);
                return;
            }
        }
    }

    // Generous kernel RX/TX buffers for 921600+ baud burst stability
    SetupComm(m_winHandle, 128 * 1024, 64 * 1024);
    if (!isLikelyCdc)
        PurgeComm(m_winHandle, PURGE_RXCLEAR | PURGE_TXCLEAR);

    // Explicitly apply DTR/RTS escape lines (critical for STM32/ESP32 USB CDC)
    EscapeCommFunction(m_winHandle, m_dtr ? SETDTR : CLRDTR);
    if (flowControl != 1)
        EscapeCommFunction(m_winHandle, m_rts ? SETRTS : CLRRTS);

    m_activePort = trimmedPort;
    m_rxBuffer.clear();
    m_pollTimer->start();
#else
    Q_UNUSED(portHint)
    if (!m_serial) {
        m_serial = new QSerialPort(this);
        connect(m_serial, &QSerialPort::readyRead, this, &SerialWorker::onQtReadyRead);
        connect(m_serial, &QSerialPort::errorOccurred, this, &SerialWorker::onQtError);
    }
    if (m_serial->isOpen())
        m_serial->close();

    m_serial->setPortName(trimmedPort);
    if (!m_serial->open(QIODevice::ReadWrite)) {
        const QString msg = QStringLiteral("Open %1 failed: %2").arg(trimmedPort, m_serial->errorString());
        SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, msg, false };
        queueEntry(errEntry);
        onBatchFlush();
        emit portError(msg);
        return;
    }

    m_serial->setBaudRate(baudRate);
    switch (dataBits) {
    case 5: m_serial->setDataBits(QSerialPort::Data5); break;
    case 6: m_serial->setDataBits(QSerialPort::Data6); break;
    case 7: m_serial->setDataBits(QSerialPort::Data7); break;
    default: m_serial->setDataBits(QSerialPort::Data8); break;
    }
    m_serial->setStopBits(stopBits == 2 ? QSerialPort::TwoStop : QSerialPort::OneStop);
    switch (parity) {
    case 1: m_serial->setParity(QSerialPort::EvenParity); break;
    case 2: m_serial->setParity(QSerialPort::OddParity); break;
    case 3: m_serial->setParity(QSerialPort::SpaceParity); break;
    case 4: m_serial->setParity(QSerialPort::MarkParity); break;
    default: m_serial->setParity(QSerialPort::NoParity); break;
    }
    switch (flowControl) {
    case 1: m_serial->setFlowControl(QSerialPort::HardwareControl); break;
    case 2: m_serial->setFlowControl(QSerialPort::SoftwareControl); break;
    default: m_serial->setFlowControl(QSerialPort::NoFlowControl); break;
    }
    m_serial->setReadBufferSize(128 * 1024);
    m_serial->setDataTerminalReady(m_dtr);
    if (flowControl != 1)
        m_serial->setRequestToSend(m_rts);

    m_activePort = trimmedPort;
    m_rxBuffer.clear();
#endif

    static const char *kParityNames[] = { "N", "E", "O", "S", "M" };
    const char *pName = (parity >= 0 && parity <= 4) ? kParityNames[parity] : "N";
    SerialLogEntry okEntry{
        nowTimestamp(),
        QStringLiteral("INFO"),
        {},
        QStringLiteral("Opened %1 @ %2 %3%4%5 (DTR=%6 RTS=%7)")
            .arg(m_activePort)
            .arg(baudRate)
            .arg(dataBits)
            .arg(QLatin1String(pName))
            .arg(stopBits)
            .arg(m_dtr ? 1 : 0)
            .arg(m_rts ? 1 : 0),
        false
    };
    queueEntry(okEntry);
    onBatchFlush();
    emit portOpened(m_activePort, baudRate);
}

void SerialWorker::closePort()
{
    initTimers();
    if (m_frameTimer->isActive())
        m_frameTimer->stop();
    flushRxBuffer();

#ifdef Q_OS_WIN
    if (m_winHandle == INVALID_HANDLE_VALUE)
        return;
    m_pollTimer->stop();
    CloseHandle(m_winHandle);
    m_winHandle = INVALID_HANDLE_VALUE;
#else
    if (!m_serial || !m_serial->isOpen())
        return;
    m_serial->close();
#endif

    const QString closed = m_activePort;
    m_activePort.clear();

    SerialLogEntry infoEntry{
        nowTimestamp(),
        QStringLiteral("INFO"),
        {},
        QStringLiteral("Closed %1").arg(closed),
        false
    };
    queueEntry(infoEntry);
    onBatchFlush();
    emit portClosed(closed, QString());
}

void SerialWorker::forceCloseExternal(const QString &reason)
{
    initTimers();
#ifdef Q_OS_WIN
    if (m_winHandle == INVALID_HANDLE_VALUE)
        return;
#else
    if (!m_serial || !m_serial->isOpen())
        return;
#endif
    forceCloseOnDeviceLoss(reason.isEmpty() ? QStringLiteral("Serial device disconnected") : reason);
}

void SerialWorker::sendBytes(const QByteArray &payload)
{
    initTimers();
#ifdef Q_OS_WIN
    if (m_winHandle == INVALID_HANDLE_VALUE) {
        emit portError(QStringLiteral("Port is not open"));
        return;
    }

    DWORD totalWritten = 0;
    const DWORD totalToWrite = static_cast<DWORD>(payload.size());
    while (totalWritten < totalToWrite) {
        DWORD chunkWritten = 0;
        const BOOL ok = WriteFile(m_winHandle,
                                  payload.constData() + totalWritten,
                                  totalToWrite - totalWritten,
                                  &chunkWritten,
                                  nullptr);
        if (!ok) {
            const DWORD err = GetLastError();
            const QString msg = QStringLiteral("Write failed: %1").arg(formatWinError(err));
            SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, msg, false };
            queueEntry(errEntry);
            onBatchFlush();
            emit portError(msg);
            if (isDeviceLossError(err))
                forceCloseOnDeviceLoss(msg);
            return;
        }
        if (chunkWritten == 0)
            break;
        totalWritten += chunkWritten;
    }

    SerialLogEntry txEntry{ nowTimestamp(), QStringLiteral("TX"), payload, {}, true };
    queueEntry(txEntry, 0, static_cast<qint64>(totalWritten));
#else
    if (!m_serial || !m_serial->isOpen()) {
        emit portError(QStringLiteral("Port is not open"));
        return;
    }
    const qint64 written = m_serial->write(payload);
    if (written < 0) {
        const QString msg = QStringLiteral("Write failed: %1").arg(m_serial->errorString());
        SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, msg, false };
        queueEntry(errEntry);
        onBatchFlush();
        emit portError(msg);
        return;
    }
    SerialLogEntry txEntry{ nowTimestamp(), QStringLiteral("TX"), payload, {}, true };
    queueEntry(txEntry, 0, written);
#endif
}

void SerialWorker::setDtr(bool enabled)
{
    m_dtr = enabled;
#ifdef Q_OS_WIN
    if (m_winHandle != INVALID_HANDLE_VALUE)
        EscapeCommFunction(m_winHandle, enabled ? SETDTR : CLRDTR);
#else
    if (m_serial && m_serial->isOpen())
        m_serial->setDataTerminalReady(enabled);
#endif
}

void SerialWorker::setRts(bool enabled)
{
    m_rts = enabled;
#ifdef Q_OS_WIN
    if (m_winHandle != INVALID_HANDLE_VALUE)
        EscapeCommFunction(m_winHandle, enabled ? SETRTS : CLRRTS);
#else
    if (m_serial && m_serial->isOpen())
        m_serial->setRequestToSend(enabled);
#endif
}

void SerialWorker::setFrameTimeoutMs(int ms)
{
    m_frameTimeoutMs = qBound(5, ms, 500);
    if (m_frameTimer)
        m_frameTimer->setInterval(m_frameTimeoutMs);
}

void SerialWorker::setBatchFlushMs(int ms)
{
    m_batchFlushMs = qBound(16, ms, 100);
    if (m_batchTimer)
        m_batchTimer->setInterval(m_batchFlushMs);
}

void SerialWorker::startCapture(const QString &filePath)
{
    stopCapture();
    const QString trimmed = filePath.trimmed();
    if (trimmed.isEmpty()) {
        emit captureStateChanged(false, QString(), QStringLiteral("Capture path is empty"));
        return;
    }

    QFileInfo info(trimmed);
    QDir dir = info.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        emit captureStateChanged(false, QString(), QStringLiteral("Cannot create directory"));
        return;
    }

    m_captureFile.setFileName(trimmed);
    if (!m_captureFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        emit captureStateChanged(false, QString(), m_captureFile.errorString());
        return;
    }

    m_capturePath = trimmed;
    emit captureStateChanged(true, m_capturePath, QString());
}

void SerialWorker::stopCapture()
{
    if (m_captureFile.isOpen()) {
        m_captureFile.flush();
        m_captureFile.close();
        m_capturePath.clear();
        emit captureStateChanged(false, QString(), QString());
    }
}

void SerialWorker::onPollRead()
{
#ifdef Q_OS_WIN
    if (m_winHandle == INVALID_HANDLE_VALUE)
        return;

    DWORD errors = 0;
    COMSTAT stat;
    ZeroMemory(&stat, sizeof(stat));
    if (!ClearCommError(m_winHandle, &errors, &stat)) {
        const DWORD err = GetLastError();
        if (isDeviceLossError(err))
            forceCloseOnDeviceLoss(QStringLiteral("Device disconnected (%1)").arg(formatWinError(err)));
        return;
    }

    if (stat.cbInQue == 0)
        return;

    // Drain up to 32KB per tick for 921600+ baud without starving worker event loop
    DWORD remaining = qMin<DWORD>(stat.cbInQue, 32768);
    QByteArray data;
    data.resize(static_cast<int>(remaining));

    DWORD readBytes = 0;
    if (!ReadFile(m_winHandle, data.data(), remaining, &readBytes, nullptr)) {
        const DWORD err = GetLastError();
        const QString msg = QStringLiteral("Read failed: %1").arg(formatWinError(err));
        if (isDeviceLossError(err)) {
            forceCloseOnDeviceLoss(msg);
        } else {
            emit portError(msg);
        }
        return;
    }

    if (readBytes == 0)
        return;

    data.resize(static_cast<int>(readBytes));
    handleRxBytes(data);
#endif
}

void SerialWorker::onQtReadyRead()
{
#ifndef Q_OS_WIN
    if (!m_serial)
        return;
    const QByteArray data = m_serial->readAll();
    if (!data.isEmpty())
        handleRxBytes(data);
#endif
}

void SerialWorker::onQtError(QSerialPort::SerialPortError error)
{
#ifndef Q_OS_WIN
    if (error == QSerialPort::NoError || !m_serial)
        return;
    const QString msg = m_serial->errorString();
    SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, msg, false };
    queueEntry(errEntry);
    onBatchFlush();
    emit portError(msg);
    if (error == QSerialPort::ResourceError)
        forceCloseOnDeviceLoss(msg);
#else
    Q_UNUSED(error)
#endif
}

void SerialWorker::handleRxBytes(const QByteArray &data)
{
    m_pendingRxDelta += data.size();
    m_rxBuffer.append(data);

    const QString ts = nowTimestamp();
    const qsizetype total = m_rxBuffer.size();
    qsizetype pos = 0;

    // Single-pass cursor scan eliminates O(N^2) memmove per line
    while (pos < total) {
        const qsizetype nl = m_rxBuffer.indexOf('\n', pos);
        if (nl < 0)
            break;
        qsizetype lineLen = nl - pos;
        if (lineLen > 0 && m_rxBuffer.at(pos + lineLen - 1) == '\r')
            --lineLen;
        if (lineLen > 0) {
            QByteArray line(m_rxBuffer.constData() + pos, lineLen);
            SerialLogEntry entry{ ts, QStringLiteral("RX"), line, {}, true };
            queueEntry(entry);
        }
        pos = nl + 1;
    }

    // Flush oversized continuous binary streams in 1KB chunks without shifting per chunk
    while (total - pos >= 1024) {
        QByteArray chunk(m_rxBuffer.constData() + pos, 1024);
        pos += 1024;
        SerialLogEntry entry{ ts, QStringLiteral("RX"), chunk, {}, true };
        queueEntry(entry);
    }

    if (pos >= total) {
        m_rxBuffer.clear();
    } else if (pos > 0) {
        m_rxBuffer.remove(0, pos);
    }

    if (!m_rxBuffer.isEmpty()) {
        // Restart frame-idle timer so non-newline binary frames appear promptly
        m_frameTimer->start();
    } else if (m_frameTimer->isActive()) {
        m_frameTimer->stop();
    }

    if (!m_batchTimer->isActive())
        m_batchTimer->start();
}

void SerialWorker::onFrameIdleTimeout()
{
    flushRxBuffer();
}

void SerialWorker::flushRxBuffer()
{
    if (m_rxBuffer.isEmpty())
        return;

    SerialLogEntry entry{ nowTimestamp(), QStringLiteral("RX"), m_rxBuffer, {}, true };
    m_rxBuffer.clear();
    queueEntry(entry);
}

void SerialWorker::queueEntry(const SerialLogEntry &entry, qint64 rxAdd, qint64 txAdd)
{
    constexpr int kMaxPendingEntries = 16384;
    if (m_pendingEntries.size() >= kMaxPendingEntries) {
        m_pendingEntries.erase(m_pendingEntries.begin(),
                               m_pendingEntries.begin() + (m_pendingEntries.size() - kMaxPendingEntries / 2));
    }
    m_pendingEntries.push_back(entry);
    m_pendingRxDelta += rxAdd;
    m_pendingTxDelta += txAdd;
    writeCaptureEntry(entry);

    if (m_batchTimer && !m_batchTimer->isActive())
        m_batchTimer->start();
}

void SerialWorker::writeCaptureEntry(const SerialLogEntry &entry)
{
    if (!m_captureFile.isOpen())
        return;

    const QString line = SerialLogModel::formatFullLine(entry, QStringLiteral("BOTH"), true) + QLatin1Char('\n');
    m_captureFile.write(line.toUtf8());
    m_captureDirty = true;
}

void SerialWorker::onBatchFlush()
{
    if (m_pendingEntries.isEmpty() && m_pendingRxDelta == 0 && m_pendingTxDelta == 0)
        return;

    QVector<SerialLogEntry> batch;
    batch.swap(m_pendingEntries);
    const qint64 rxDelta = m_pendingRxDelta;
    const qint64 txDelta = m_pendingTxDelta;
    m_pendingRxDelta = 0;
    m_pendingTxDelta = 0;

    if (m_captureFile.isOpen() && m_captureDirty) {
        if (!m_captureFlushClock.isValid() || m_captureFlushClock.elapsed() >= 1000) {
            m_captureFile.flush();
            m_captureFlushClock.restart();
            m_captureDirty = false;
        }
    }

    emit entriesReady(batch, rxDelta, txDelta);
}

void SerialWorker::forceCloseOnDeviceLoss(const QString &reason)
{
    if (m_frameTimer && m_frameTimer->isActive())
        m_frameTimer->stop();
    flushRxBuffer();

#ifdef Q_OS_WIN
    if (m_pollTimer)
        m_pollTimer->stop();
    if (m_winHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(m_winHandle);
        m_winHandle = INVALID_HANDLE_VALUE;
    }
#else
    if (m_serial && m_serial->isOpen())
        m_serial->close();
#endif

    const QString lostPort = m_activePort;
    m_activePort.clear();

    SerialLogEntry errEntry{ nowTimestamp(), QStringLiteral("ERR"), {}, reason, false };
    queueEntry(errEntry);
    onBatchFlush();
    emit portError(reason);
    emit portClosed(lostPort, reason);
}
