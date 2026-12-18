#include "SerialViewModel.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"
#include "core/ProtocolUtils.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSerialPortInfo>
#include <QStandardPaths>

namespace {
QString nowTimestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}
} // namespace

SerialViewModel::SerialViewModel(ExportService *exportService,
                                 ClipboardHelper *clipboard,
                                 QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
{
    qRegisterMetaType<SerialLogEntry>("SerialLogEntry");
    qRegisterMetaType<QVector<SerialLogEntry>>("QVector<SerialLogEntry>");

    m_worker = new SerialWorker();
    m_worker->moveToThread(&m_workerThread);

    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &SerialWorker::portOpened, this, &SerialViewModel::onWorkerOpened, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::portClosed, this, &SerialViewModel::onWorkerClosed, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::portError, this, &SerialViewModel::onWorkerError, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::entriesReady, this, &SerialViewModel::onWorkerEntriesReady, Qt::QueuedConnection);
    connect(m_worker, &SerialWorker::captureStateChanged, this, &SerialViewModel::onWorkerCaptureChanged, Qt::QueuedConnection);

    m_workerThread.start();

    m_rateTimer.setInterval(1000);
    connect(&m_rateTimer, &QTimer::timeout, this, &SerialViewModel::onRateTick);
    m_rateTimer.start();

    m_hotplugTimer.setInterval(2500);
    connect(&m_hotplugTimer, &QTimer::timeout, this, &SerialViewModel::onHotplugTick);
    m_hotplugTimer.start();

    refreshPorts();
}

SerialViewModel::~SerialViewModel()
{
    m_rateTimer.stop();
    m_hotplugTimer.stop();
    if (m_workerThread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "stopCapture", Qt::BlockingQueuedConnection);
        QMetaObject::invokeMethod(m_worker, "closePort", Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait(3000);
    }
}

void SerialViewModel::refreshPorts()
{
    QStringList nextPorts;
    QStringList nextDisplay;
    QHash<QString, QString> nextHints;

    const auto ports = QSerialPortInfo::availablePorts();
    nextPorts.reserve(ports.size());
    nextDisplay.reserve(ports.size());

    for (const auto &portInfo : ports) {
        nextPorts << portInfo.portName();
        QString label = portInfo.portName();
        const QString desc = portInfo.description().trimmed();
        label += QStringLiteral(" — ") + (desc.isEmpty() ? QStringLiteral("Serial Port") : desc);
        const QString manu = portInfo.manufacturer().trimmed();
        if (!manu.isEmpty() && !desc.contains(manu, Qt::CaseInsensitive))
            label += QStringLiteral(" (") + manu + QStringLiteral(")");

        nextHints.insert(portInfo.portName(), desc + QStringLiteral(" ") + manu);
        nextDisplay << label;
    }

    m_portHints = nextHints;
    if (nextPorts != m_ports || nextDisplay != m_portDisplay) {
        m_ports = nextPorts;
        m_portDisplay = nextDisplay;
        emit availablePortsChanged();
    }
}

QString SerialViewModel::portNameAt(int index) const
{
    return (index >= 0 && index < m_ports.size()) ? m_ports.at(index) : QString();
}

int SerialViewModel::indexOfPort(const QString &portName) const
{
    if (portName.isEmpty()) return -1;
    for (int i = 0; i < m_ports.size(); ++i) {
        if (m_ports.at(i).compare(portName, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

bool SerialViewModel::openPort(const QString &portName,
                               int baudRate,
                               int dataBits,
                               int stopBits,
                               int parity,
                               int flowControl)
{
    const QString trimmed = portName.trimmed();
    if (trimmed.isEmpty()) {
        setLastError(QStringLiteral("No serial port selected"));
        return false;
    }
    if (baudRate <= 0) {
        setLastError(QStringLiteral("Invalid baud rate"));
        return false;
    }

    setLastError(QString());
    const QString hint = m_portHints.value(trimmed);
    QMetaObject::invokeMethod(m_worker, "openPort", Qt::QueuedConnection,
                              Q_ARG(QString, trimmed),
                              Q_ARG(int, baudRate),
                              Q_ARG(int, dataBits),
                              Q_ARG(int, stopBits),
                              Q_ARG(int, parity),
                              Q_ARG(int, flowControl),
                              Q_ARG(bool, m_dtr),
                              Q_ARG(bool, m_rts),
                              Q_ARG(QString, hint));
    return true;
}

void SerialViewModel::closePort()
{
    QMetaObject::invokeMethod(m_worker, "closePort", Qt::QueuedConnection);
}

QByteArray SerialViewModel::buildPayload(const QString &text,
                                         bool asHex,
                                         const QString &newlineMode,
                                         const QString &checksumMode,
                                         bool *ok) const
{
    if (ok) *ok = true;
    QByteArray payload;
    if (asHex) {
        payload = ProtocolUtils::parseHexPayload(text, ok);
        if (ok && !*ok)
            return QByteArray();
    } else {
        payload = text.toUtf8();
    }
    payload = ProtocolUtils::appendChecksum(payload, checksumMode);
    payload = ProtocolUtils::applyNewline(payload, newlineMode);
    return payload;
}

bool SerialViewModel::sendText(const QString &text,
                               bool asHex,
                               const QString &newlineMode,
                               const QString &checksumMode)
{
    if (!m_connected) {
        setLastError(QStringLiteral("Port is not open"));
        return false;
    }
    bool ok = true;
    const QByteArray payload = buildPayload(text, asHex, newlineMode, checksumMode, &ok);
    if (!ok) {
        setLastError(QStringLiteral("Invalid HEX format"));
        return false;
    }
    if (payload.isEmpty()) {
        setLastError(QStringLiteral("Payload is empty"));
        return false;
    }

    setLastError(QString());
    QMetaObject::invokeMethod(m_worker, "sendBytes", Qt::QueuedConnection, Q_ARG(QByteArray, payload));
    return true;
}

bool SerialViewModel::validateHex(const QString &text) const
{
    bool ok = true;
    ProtocolUtils::parseHexPayload(text, &ok);
    return ok;
}

int SerialViewModel::previewByteCount(const QString &text,
                                      bool asHex,
                                      const QString &newlineMode,
                                      const QString &checksumMode) const
{
    bool ok = true;
    const QByteArray payload = buildPayload(text, asHex, newlineMode, checksumMode, &ok);
    return ok ? payload.size() : -1;
}

QString SerialViewModel::previewChecksumHex(const QString &text,
                                            bool asHex,
                                            const QString &newlineMode,
                                            const QString &checksumMode) const
{
    Q_UNUSED(newlineMode)
    if (checksumMode.compare(QStringLiteral("None"), Qt::CaseInsensitive) == 0)
        return QString();
    bool ok = true;
    const QByteArray base = asHex ? ProtocolUtils::parseHexPayload(text, &ok) : text.toUtf8();
    if (!ok || base.isEmpty())
        return QString();
    const QByteArray withSum = ProtocolUtils::appendChecksum(base, checksumMode);
    return ProtocolUtils::formatHex(withSum.mid(base.size()));
}

void SerialViewModel::setDtr(bool enabled)
{
    if (m_dtr == enabled) return;
    m_dtr = enabled;
    emit lineControlChanged();
    QMetaObject::invokeMethod(m_worker, "setDtr", Qt::QueuedConnection, Q_ARG(bool, enabled));
}

void SerialViewModel::setRts(bool enabled)
{
    if (m_rts == enabled) return;
    m_rts = enabled;
    emit lineControlChanged();
    QMetaObject::invokeMethod(m_worker, "setRts", Qt::QueuedConnection, Q_ARG(bool, enabled));
}

void SerialViewModel::setFrameTimeoutMs(int ms)
{
    const int clamped = qBound(5, ms, 500);
    if (m_frameTimeoutMs == clamped) return;
    m_frameTimeoutMs = clamped;
    emit settingsChanged();
    QMetaObject::invokeMethod(m_worker, "setFrameTimeoutMs", Qt::QueuedConnection, Q_ARG(int, clamped));
}

void SerialViewModel::setBatchFlushMs(int ms)
{
    const int clamped = qBound(16, ms, 100);
    if (m_batchFlushMs == clamped) return;
    m_batchFlushMs = clamped;
    emit settingsChanged();
    QMetaObject::invokeMethod(m_worker, "setBatchFlushMs", Qt::QueuedConnection, Q_ARG(int, clamped));
}

void SerialViewModel::startCapture(const QString &filePath)
{
    QMetaObject::invokeMethod(m_worker, "startCapture", Qt::QueuedConnection, Q_ARG(QString, filePath));
}

void SerialViewModel::stopCapture()
{
    QMetaObject::invokeMethod(m_worker, "stopCapture", Qt::QueuedConnection);
}

void SerialViewModel::clearLog() { m_logModel.clear(); }

void SerialViewModel::resetStats()
{
    m_rxBytes = 0;
    m_txBytes = 0;
    m_rxWindowBytes = 0;
    m_txWindowBytes = 0;
    m_rxRateText = QStringLiteral("0 B/s");
    m_txRateText = QStringLiteral("0 B/s");
    emit statsChanged();
    emit rateChanged();
    m_logModel.appendEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("Counters reset"), false });
}

void SerialViewModel::exportLogAsync(const QString &format, const QString &targetPath)
{
    if (!m_exportService)
        return;
    if (m_exporting) {
        emit exportFinished(false, QString(), QStringLiteral("Export already in progress"));
        return;
    }

    const QString fmt = format.trimmed().toUpper();
    const QString suffix = (fmt == QStringLiteral("CSV")) ? QStringLiteral("csv")
                         : ((fmt == QStringLiteral("JSON")) ? QStringLiteral("json") : QStringLiteral("txt"));
    const QString filePath = ExportService::resolveFilePath(targetPath, QStringLiteral("serial-log"), suffix);
    const QVector<SerialLogEntry> entries = m_logModel.snapshotEntries();
    const QString viewMode = m_logModel.viewMode();
    const bool showTs = m_logModel.showTimestamp();

    m_exporting = true;
    emit exportingChanged();

    m_exportService->writeAsync(filePath, [entries, fmt, viewMode, showTs]() -> QByteArray {
        if (fmt == QStringLiteral("JSON")) {
            QJsonArray arr;
            for (const auto &e : entries) {
                QJsonObject obj;
                obj.insert(QStringLiteral("timestamp"), e.timestamp);
                obj.insert(QStringLiteral("tag"), e.tag);
                if (e.hasRawBytes) {
                    obj.insert(QStringLiteral("hex"), ProtocolUtils::formatHex(e.rawBytes));
                    obj.insert(QStringLiteral("ascii"), ProtocolUtils::formatAscii(e.rawBytes));
                    obj.insert(QStringLiteral("length"), e.rawBytes.size());
                } else {
                    obj.insert(QStringLiteral("message"), e.message);
                }
                arr.push_back(obj);
            }
            return QJsonDocument(arr).toJson(QJsonDocument::Indented);
        }
        if (fmt == QStringLiteral("CSV")) {
            QByteArray out;
            out.append("timestamp,tag,length,hex,ascii\n");
            for (const auto &e : entries) {
                out.append(ProtocolUtils::makeCsvField(e.timestamp).toUtf8());
                out.append(',');
                out.append(ProtocolUtils::makeCsvField(e.tag).toUtf8());
                out.append(',');
                out.append(QByteArray::number(e.hasRawBytes ? e.rawBytes.size() : 0));
                out.append(',');
                out.append(ProtocolUtils::makeCsvField(e.hasRawBytes ? ProtocolUtils::formatHex(e.rawBytes) : QString()).toUtf8());
                out.append(',');
                out.append(ProtocolUtils::makeCsvField(e.hasRawBytes ? ProtocolUtils::formatAscii(e.rawBytes) : e.message).toUtf8());
                out.append('\n');
            }
            return out;
        }
        QByteArray out;
        for (const auto &e : entries) {
            out.append(SerialLogModel::formatFullLine(e, viewMode, showTs).toUtf8());
            out.append('\n');
        }
        return out;
    }, [this](bool ok, const QString &path, const QString &err) {
        m_exporting = false;
        emit exportingChanged();
        if (ok) {
            setLastError(QString());
            m_logModel.appendEntry(SerialLogEntry{ nowTimestamp(), QStringLiteral("INFO"), {}, QStringLiteral("Exported: %1").arg(path), false });
        } else {
            setLastError(err);
        }
        emit exportFinished(ok, path, err);
    });
}

QString SerialViewModel::exportQuickSendConfig(const QString &jsonContent, const QString &targetPath)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonContent.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        setLastError(QStringLiteral("Invalid quick send config JSON"));
        return QString();
    }

    const QString filePath = ExportService::resolveFilePath(
        targetPath.trimmed().isEmpty() ? QStringLiteral("quick-send.json") : targetPath,
        QStringLiteral("quick-send"), QStringLiteral("json"));

    QFileInfo info(filePath);
    QDir dir = info.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        setLastError(QStringLiteral("Failed to create export directory"));
        return QString();
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        setLastError(file.errorString());
        return QString();
    }
    const qint64 written = file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
    if (written < 0) {
        setLastError(QStringLiteral("Failed to write quick send config"));
        return QString();
    }
    setLastError(QString());
    return filePath;
}

QString SerialViewModel::importQuickSendConfig(const QString &sourcePath)
{
    const QString trimmed = sourcePath.trimmed();
    if (trimmed.isEmpty()) {
        setLastError(QStringLiteral("Config path is empty"));
        return QString();
    }
    QFile file(trimmed);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setLastError(file.errorString());
        return QString();
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        setLastError(QStringLiteral("Invalid JSON array in quick send config"));
        return QString();
    }
    for (const auto &v : doc.array()) {
        if (!v.isObject()) {
            setLastError(QStringLiteral("Quick send items must be JSON objects"));
            return QString();
        }
    }
    setLastError(QString());
    return QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
}

void SerialViewModel::copyToClipboard(const QString &text) const
{
    if (m_clipboard)
        m_clipboard->copyText(text);
}

void SerialViewModel::onWorkerOpened(const QString &portName, int baudRate)
{
    m_connected = true;
    m_activePort = portName;
    m_activeBaudRate = baudRate;
    setLastError(QString());
    emit connectedChanged();
    emit activePortChanged();
}

void SerialViewModel::onWorkerClosed(const QString &portName, const QString &reason)
{
    Q_UNUSED(portName)
    m_connected = false;
    m_activePort.clear();
    if (!reason.isEmpty())
        setLastError(reason);
    emit connectedChanged();
    emit activePortChanged();
    refreshPorts();
}

void SerialViewModel::onWorkerError(const QString &message) { setLastError(message); }

void SerialViewModel::onWorkerEntriesReady(const QVector<SerialLogEntry> &entries, qint64 rxDelta, qint64 txDelta)
{
    if (rxDelta > 0 || txDelta > 0) {
        m_rxBytes += rxDelta;
        m_txBytes += txDelta;
        m_rxWindowBytes += rxDelta;
        m_txWindowBytes += txDelta;
        emit statsChanged();
    }
    if (!entries.isEmpty())
        m_logModel.appendEntries(entries);
}

void SerialViewModel::onWorkerCaptureChanged(bool active, const QString &path, const QString &error)
{
    m_capturing = active;
    m_capturePath = path;
    if (!error.isEmpty())
        setLastError(error);
    emit captureChanged();
}

void SerialViewModel::onRateTick()
{
    const QString nextRx = ProtocolUtils::formatByteRate(static_cast<double>(m_rxWindowBytes));
    const QString nextTx = ProtocolUtils::formatByteRate(static_cast<double>(m_txWindowBytes));
    m_rxWindowBytes = 0;
    m_txWindowBytes = 0;
    if (nextRx != m_rxRateText || nextTx != m_txRateText) {
        m_rxRateText = nextRx;
        m_txRateText = nextTx;
        emit rateChanged();
    }
}

void SerialViewModel::onHotplugTick()
{
    if (!m_connected)
        refreshPorts();
}

void SerialViewModel::setLastError(const QString &error)
{
    if (m_lastError == error) return;
    m_lastError = error;
    emit lastErrorChanged();
}
