#include "JLinkSessionHub.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QMetaObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace {
using JLinkLogFn         = void (*)(const char *);
using JLinkOpenExFn      = const char *(*)(JLinkLogFn, JLinkLogFn);
using JLinkCloseFn       = void (*)(void);
using JLinkConnectFn     = int (*)(void);
using JLinkExecCmdFn     = int (*)(const char *, char *, int);
using JLinkTifSelectFn   = int (*)(int);
using JLinkSetSpeedFn    = void (*)(quint32);
using JLinkSelectUsbSnFn = int (*)(quint32);
using JLinkIsHaltedFn    = char (*)(void);
using JLinkGoFn          = void (*)(void);
using JLinkRttControlFn  = int (*)(quint32, void *);
using JLinkRttReadFn     = int (*)(quint32, char *, quint32);
using JLinkRttWriteFn    = int (*)(quint32, const char *, quint32);

constexpr quint32 kJLinkRttCmdStart     = 0u;
constexpr quint32 kJLinkRttCmdStop      = 1u;
constexpr quint32 kJLinkRttCmdGetDesc   = 2u;
constexpr quint32 kJLinkRttCmdGetNumBuf = 3u;

// Standard SEGGER JLINK_RTTERMINAL_BUFDESC (48 bytes)
struct JLinkRttBufDescRaw {
    qint32  BufferIndex;
    quint32 Direction; // 0 = UP, 1 = DOWN
    char    acName[32];
    quint32 SizeOfBuffer;
    quint32 Flags;
};

QString rttModeFlagsToString(quint32 flags)
{
    switch (flags & 0x03u) {
    case 0: return QStringLiteral("NoBlockSkip");
    case 1: return QStringLiteral("NoBlockTrim");
    case 2: return QStringLiteral("BlockIfFull");
    default: return QStringLiteral("Mode%1").arg(flags & 0x03u);
    }
}

QString formatRttChannelLabel(int idx, const QString &name, quint32 sizeBytes)
{
    QString lbl = QString::number(idx);
    if (!name.isEmpty())
        lbl += QStringLiteral(" · ") + name;
    if (sizeBytes > 0)
        lbl += QStringLiteral(" (%1B)").arg(sizeBytes);
    return lbl;
}

bool isExternalDebuggerRunning()
{
#ifdef Q_OS_WIN
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            const QString exe = QString::fromWCharArray(pe.szExeFile).toLower();
            if (exe == QStringLiteral("ozone.exe")
                || exe == QStringLiteral("jlinkgdbserver.exe")
                || exe == QStringLiteral("jlinkgdbservercl.exe")) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
#else
    return false;
#endif
}

// Standard SEGGER JLINKARM_DEVICE_INFO ABI (64-bit natural alignment, 632 bytes)
struct JLinkFlashArea {
    quint32 Addr;
    quint32 Size;
};

struct JLinkDeviceInfoRaw {
    quint32 SizeOfStruct;
    const char *sName;
    quint32 CoreId;
    quint32 FlashAddr;
    quint32 RAMAddr;
    char EndianMode;
    quint32 FlashSize;
    quint32 RAMSize;
    const char *sManu;
    JLinkFlashArea aFlashArea[32];
    JLinkFlashArea aRamArea[32];
    quint32 Core;
    quint32 aDummy[16];
};

using JLinkDeviceGetInfoFn = int (*)(int, JLinkDeviceInfoRaw *);

QString formatMemSize(quint32 bytes)
{
    if (bytes == 0)
        return QStringLiteral("-");
    if (bytes >= 1024u * 1024u)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', (bytes % (1024u * 1024u) == 0) ? 0 : 1);
    if (bytes >= 1024u)
        return QStringLiteral("%1 KB").arg(bytes / 1024u);
    return QStringLiteral("%1 B").arg(bytes);
}

static thread_local QString tl_hubLastError;

void hubQuietLogCb(const char *) {}

void hubErrorCb(const char *msg)
{
    if (msg && msg[0] != '\0')
        tl_hubLastError = QString::fromLocal8Bit(msg).trimmed();
}
} // namespace

// ════════════════════════════════════════════════════════════════════════
//  JLinkSessionHub (Process-wide Single-Probe Multi-Channel RTT Engine)
// ════════════════════════════════════════════════════════════════════════

JLinkSessionHub &JLinkSessionHub::instance()
{
    static JLinkSessionHub hub;
    return hub;
}

JLinkSessionHub::JLinkSessionHub(QObject *parent)
    : QObject(parent)
{
    loadRecentConfigsFromSettings();
    QSettings s;
    s.beginGroup(QStringLiteral("JLinkHub"));
    m_autoReconnect.store(s.value(QStringLiteral("autoReconnect"), false).toBool(), std::memory_order_release);
    s.endGroup();
}

void JLinkSessionHub::setAutoReconnect(bool enabled)
{
    if (m_autoReconnect.exchange(enabled, std::memory_order_acq_rel) == enabled)
        return;
    QSettings s;
    s.beginGroup(QStringLiteral("JLinkHub"));
    s.setValue(QStringLiteral("autoReconnect"), enabled);
    s.endGroup();
    emit autoReconnectChanged();
}

JLinkSessionHub::~JLinkSessionHub()
{
    QThread *toJoin = nullptr;
    {
        QMutexLocker lk(&m_mutex);
        m_subscribers.clear();
        m_stop.store(true);
        toJoin = m_worker;
        m_worker = nullptr;
    }
    if (toJoin) {
        toJoin->wait(4000);
        delete toJoin;
    }
}

QString JLinkSessionHub::detectJLinkDllPath()
{
#ifdef Q_OS_WIN
    const QStringList roots = {
        QStringLiteral("C:/Program Files/SEGGER"),
        QStringLiteral("C:/Program Files (x86)/SEGGER")
    };

    QStringList candidates;
    for (const QString &root : roots) {
        QDir dir(root);
        if (!dir.exists())
            continue;
        const QStringList subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const QString &sub : subdirs) {
            if (sub.startsWith(QStringLiteral("JLink"), Qt::CaseInsensitive)) {
                const QString p = dir.filePath(sub + QStringLiteral("/JLink_x64.dll"));
                if (QFileInfo::exists(p))
                    candidates << QDir::toNativeSeparators(p);
            }
        }
        const QString ozoneDll = dir.filePath(QStringLiteral("Ozone/JLink_x64.dll"));
        if (QFileInfo::exists(ozoneDll))
            candidates << QDir::toNativeSeparators(ozoneDll);
    }

    if (!candidates.isEmpty())
        return candidates.first();
#endif
    return {};
}

int JLinkSessionHub::activeSubscriberCount() const
{
    QMutexLocker lk(&m_mutex);
    return m_subscribers.size();
}

QString JLinkSessionHub::activeDevice() const
{
    QMutexLocker lk(&m_mutex);
    return m_config.device;
}

QString JLinkSessionHub::activeInterface() const
{
    QMutexLocker lk(&m_mutex);
    return m_config.iface;
}

int JLinkSessionHub::activeSpeedKhz() const
{
    QMutexLocker lk(&m_mutex);
    return m_config.speedKhz;
}

QString JLinkSessionHub::activeRttAddress() const
{
    QMutexLocker lk(&m_mutex);
    return m_config.rttAddress;
}

int JLinkSessionHub::catalogCount() const
{
    QMutexLocker lk(&m_catalogMutex);
    return m_catalog.size();
}

int JLinkSessionHub::ensureCatalogLoaded(const QString &dllPath)
{
    QString effectiveDll = dllPath.trimmed();
    if (effectiveDll.isEmpty())
        effectiveDll = detectJLinkDllPath();
    if (effectiveDll.isEmpty() || !QFileInfo::exists(effectiveDll))
        return catalogCount();

    {
        QMutexLocker lk(&m_catalogMutex);
        if (!m_catalog.isEmpty() && m_catalogDllPath.compare(effectiveDll, Qt::CaseInsensitive) == 0)
            return m_catalog.size();
    }

    QLibrary lib(effectiveDll);
    if (!lib.load())
        return catalogCount();

    auto fnGetInfo = reinterpret_cast<JLinkDeviceGetInfoFn>(lib.resolve("JLINKARM_DEVICE_GetInfo"));
    if (!fnGetInfo)
        return catalogCount();

    const int total = fnGetInfo(-1, nullptr);
    if (total <= 0)
        return catalogCount();

    QVector<JLinkDeviceEntry> loaded;
    loaded.reserve(total);

    JLinkDeviceInfoRaw raw{};
    for (int i = 0; i < total; ++i) {
        std::memset(&raw, 0, sizeof(raw));
        raw.SizeOfStruct = sizeof(JLinkDeviceInfoRaw);
        if (fnGetInfo(i, &raw) != 0 || !raw.sName || raw.sName[0] == '\0')
            continue;
        JLinkDeviceEntry entry;
        entry.name = QString::fromUtf8(raw.sName).trimmed();
        if (entry.name.isEmpty())
            continue;
        entry.nameLower = entry.name.toLower();
        entry.manufacturer = raw.sManu ? QString::fromUtf8(raw.sManu).trimmed() : QString();
        entry.manufacturerLower = entry.manufacturer.toLower();
        entry.flashSize = raw.FlashSize;
        entry.ramSize = raw.RAMSize;
        loaded.push_back(std::move(entry));
    }

    {
        QMutexLocker lk(&m_catalogMutex);
        m_catalog = std::move(loaded);
        m_catalogDllPath = effectiveDll;
    }

    emit catalogChanged();
    return catalogCount();
}

QVariantList JLinkSessionHub::searchDevices(const QString &query, int maxResults) const
{
    const int limit = qBound(10, maxResults, 300);
    const QString q = query.trimmed().toLower();
    const QStringList tokens = q.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);

    QMutexLocker lk(&m_catalogMutex);
    QVector<int> prefixMatches;
    QVector<int> containsMatches;
    prefixMatches.reserve(limit);
    containsMatches.reserve(limit);

    for (int i = 0; i < m_catalog.size(); ++i) {
        const JLinkDeviceEntry &e = m_catalog.at(i);
        if (tokens.isEmpty()) {
            containsMatches.push_back(i);
            if (containsMatches.size() >= limit)
                break;
            continue;
        }
        bool allMatch = true;
        for (const QString &tok : tokens) {
            if (!e.nameLower.contains(tok) && !e.manufacturerLower.contains(tok)) {
                allMatch = false;
                break;
            }
        }
        if (!allMatch)
            continue;

        if (e.nameLower.startsWith(tokens.first()))
            prefixMatches.push_back(i);
        else
            containsMatches.push_back(i);

        if (prefixMatches.size() >= limit)
            break;
    }

    QVariantList out;
    auto appendIdx = [&](int idx) {
        const JLinkDeviceEntry &e = m_catalog.at(idx);
        out.append(QVariantMap{
            { QStringLiteral("name"), e.name },
            { QStringLiteral("manufacturer"), e.manufacturer },
            { QStringLiteral("flashText"), formatMemSize(e.flashSize) },
            { QStringLiteral("ramText"), formatMemSize(e.ramSize) }
        });
    };

    for (int idx : prefixMatches) {
        if (out.size() >= limit)
            break;
        appendIdx(idx);
    }
    for (int idx : containsMatches) {
        if (out.size() >= limit)
            break;
        appendIdx(idx);
    }
    return out;
}

QStringList JLinkSessionHub::recentDevices() const
{
    QMutexLocker lk(&m_catalogMutex);
    QStringList out;
    out.reserve(m_recentConfigs.size());
    for (const QVariant &v : m_recentConfigs) {
        const QString dev = v.toMap().value(QStringLiteral("device")).toString().trimmed();
        if (!dev.isEmpty() && !out.contains(dev, Qt::CaseInsensitive))
            out << dev;
    }
    return out;
}

QVariantList JLinkSessionHub::recentConfigs() const
{
    QMutexLocker lk(&m_catalogMutex);
    return m_recentConfigs;
}

void JLinkSessionHub::recordRecentConfig(const QString &device,
                                         const QString &iface,
                                         int speedKhz,
                                         int upChannel,
                                         int downChannel,
                                         const QString &rttAddress)
{
    const QString dev = device.trimmed();
    if (dev.isEmpty())
        return;

    QVariantMap item;
    item.insert(QStringLiteral("device"), dev);
    item.insert(QStringLiteral("iface"), (iface.trimmed().toUpper() == QStringLiteral("JTAG"))
                                             ? QStringLiteral("JTAG") : QStringLiteral("SWD"));
    item.insert(QStringLiteral("speedKhz"), qBound(10, speedKhz, 50000));
    item.insert(QStringLiteral("upChannel"), qBound(0, upChannel, 15));
    item.insert(QStringLiteral("downChannel"), qBound(0, downChannel, 15));
    item.insert(QStringLiteral("rttAddress"), rttAddress.trimmed());

    {
        QMutexLocker lk(&m_catalogMutex);
        for (int i = m_recentConfigs.size() - 1; i >= 0; --i) {
            if (m_recentConfigs.at(i).toMap().value(QStringLiteral("device")).toString()
                    .compare(dev, Qt::CaseInsensitive) == 0) {
                m_recentConfigs.removeAt(i);
            }
        }
        m_recentConfigs.prepend(item);
        while (m_recentConfigs.size() > 12)
            m_recentConfigs.removeLast();
        saveRecentConfigsToSettings();
    }

    emit recentConfigsChanged();
}

QVariantMap JLinkSessionHub::findRecentConfig(const QString &device) const
{
    const QString dev = device.trimmed();
    if (dev.isEmpty())
        return {};
    QMutexLocker lk(&m_catalogMutex);
    for (const QVariant &v : m_recentConfigs) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("device")).toString().compare(dev, Qt::CaseInsensitive) == 0)
            return m;
    }
    return {};
}

void JLinkSessionHub::removeRecentConfig(const QString &device)
{
    const QString dev = device.trimmed();
    if (dev.isEmpty())
        return;
    bool changed = false;
    {
        QMutexLocker lk(&m_catalogMutex);
        for (int i = m_recentConfigs.size() - 1; i >= 0; --i) {
            if (m_recentConfigs.at(i).toMap().value(QStringLiteral("device")).toString()
                    .compare(dev, Qt::CaseInsensitive) == 0) {
                m_recentConfigs.removeAt(i);
                changed = true;
            }
        }
        if (changed)
            saveRecentConfigsToSettings();
    }
    if (changed)
        emit recentConfigsChanged();
}

void JLinkSessionHub::loadRecentConfigsFromSettings()
{
    QSettings s;
    const QByteArray raw = s.value(QStringLiteral("JLinkRtt/RecentConfigsJson")).toByteArray();
    if (raw.isEmpty())
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isArray())
        return;
    QVariantList list;
    for (const QJsonValue &v : doc.array()) {
        if (!v.isObject())
            continue;
        const QVariantMap m = v.toObject().toVariantMap();
        if (!m.value(QStringLiteral("device")).toString().trimmed().isEmpty())
            list.append(m);
    }
    QMutexLocker lk(&m_catalogMutex);
    m_recentConfigs = list;
}

void JLinkSessionHub::saveRecentConfigsToSettings() const
{
    QJsonArray arr;
    for (const QVariant &v : m_recentConfigs)
        arr.append(QJsonObject::fromVariantMap(v.toMap()));
    QSettings s;
    s.setValue(QStringLiteral("JLinkRtt/RecentConfigsJson"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

int JLinkSessionHub::subscribe(const JLinkSessionConfig &cfg,
                               int upChannel,
                               int downChannel,
                               SubscriptionCallbacks callbacks,
                               QString *errorOut,
                               bool dryRunLoopback)
{
    JLinkSessionConfig cleanCfg = cfg;
    cleanCfg.device = cleanCfg.device.trimmed();
    cleanCfg.iface = (cleanCfg.iface.trimmed().toUpper() == QStringLiteral("JTAG"))
                         ? QStringLiteral("JTAG") : QStringLiteral("SWD");
    cleanCfg.speedKhz = qBound(10, cleanCfg.speedKhz, 50000);
    cleanCfg.rttAddress = cleanCfg.rttAddress.trimmed();
    cleanCfg.usbSerial = cleanCfg.usbSerial.trimmed();
    cleanCfg.dllPath = cleanCfg.dllPath.trimmed();
    if (cleanCfg.dllPath.isEmpty() && !dryRunLoopback)
        cleanCfg.dllPath = detectJLinkDllPath();

    if (cleanCfg.device.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Please specify a J-Link target Device (e.g. STM32F407VG, NRF52840_XXAA)");
        return 0;
    }
    if (!dryRunLoopback) {
        if (cleanCfg.dllPath.isEmpty()) {
            if (errorOut) *errorOut = QStringLiteral("JLink_x64.dll not found. Install SEGGER J-Link Software Pack or locate DLL.");
            return 0;
        }
        if (!QFileInfo::exists(cleanCfg.dllPath)) {
            if (errorOut) *errorOut = QStringLiteral("J-Link DLL not found: %1").arg(cleanCfg.dllPath);
            return 0;
        }
    }

    bool alreadyConnected = false;
    int subId = 0;
    QThread *deadWorkerToJoin = nullptr;

    {
        QMutexLocker lk(&m_mutex);
        // Clean up any previously exited/failed worker thread before deciding whether to start
        if (m_worker && !m_workerRunning.load()) {
            deadWorkerToJoin = m_worker;
            m_worker = nullptr;
        }
    }
    if (deadWorkerToJoin) {
        deadWorkerToJoin->wait(2000);
        delete deadWorkerToJoin;
    }

    {
        QMutexLocker lk(&m_mutex);
        const bool needStart = (m_worker == nullptr && !m_dryRunLoopback);

        subId = m_nextSubId++;
        Subscriber sub;
        sub.id = subId;
        sub.upChannel = qBound(0, upChannel, 15);
        sub.downChannel = qBound(0, downChannel, 15);
        sub.cb = std::move(callbacks);
        m_subscribers.insert(subId, sub);
        rebuildActiveUpMaskLocked();

        if (needStart) {
            m_config = cleanCfg;
            m_dryRunLoopback = dryRunLoopback;
            {
                QMutexLocker txLk(&m_txMutex);
                m_txQueue.clear();
                m_txPending.store(false, std::memory_order_release);
            }
            if (dryRunLoopback) {
                m_connected.store(true);
                alreadyConnected = true;
            } else {
                m_stop.store(false);
                m_connected.store(false);
                m_workerRunning.store(true);
                m_worker = QThread::create([this]() { runWorker(); });
                m_worker->start();
            }
        } else {
            alreadyConnected = m_connected.load();
        }
    }

    if (alreadyConnected) {
        SubscriptionCallbacks cbCopy;
        {
            QMutexLocker lk(&m_mutex);
            if (m_subscribers.contains(subId))
                cbCopy = m_subscribers.value(subId).cb;
        }
        if (cbCopy.onConnectedChanged)
            cbCopy.onConnectedChanged(true);
    }

    return subId;
}

bool JLinkSessionHub::updateSubscriptionChannels(int subscriberId, int upChannel, int downChannel)
{
    if (subscriberId <= 0)
        return false;
    QMutexLocker lk(&m_mutex);
    auto it = m_subscribers.find(subscriberId);
    if (it == m_subscribers.end())
        return false;
    it->upChannel = qBound(0, upChannel, 15);
    it->downChannel = qBound(0, downChannel, 15);
    rebuildActiveUpMaskLocked();
    return true;
}

void JLinkSessionHub::rebuildActiveUpMaskLocked()
{
    uint16_t mask = 0;
    for (auto it = m_subscribers.constBegin(); it != m_subscribers.constEnd(); ++it)
        mask |= static_cast<uint16_t>(1u << static_cast<unsigned>(it->upChannel & 15));
    m_activeUpMask.store(mask, std::memory_order_release);
    m_subVersion.fetch_add(1, std::memory_order_acq_rel);
}

void JLinkSessionHub::unsubscribe(int subscriberId)
{
    if (subscriberId <= 0)
        return;

    QThread *toJoin = nullptr;
    {
        QMutexLocker lk(&m_mutex);
        m_subscribers.remove(subscriberId);
        rebuildActiveUpMaskLocked();
        if (m_subscribers.isEmpty()) {
            m_stop.store(true);
            toJoin = m_worker;
            m_worker = nullptr;
            if (m_dryRunLoopback) {
                m_dryRunLoopback = false;
                m_connected.store(false);
            }
        }
    }

    if (toJoin) {
        toJoin->wait(4000);
        delete toJoin;
        m_connected.store(false);
        clearRttChannelsInfo();
        emit sessionStateChanged();
    } else if (!m_connected.load()) {
        clearRttChannelsInfo();
        emit sessionStateChanged();
    }
}

QVariantList JLinkSessionHub::upChannelsInfo() const
{
    QMutexLocker lk(&m_catalogMutex);
    return m_upChannelsInfo;
}

QVariantList JLinkSessionHub::downChannelsInfo() const
{
    QMutexLocker lk(&m_catalogMutex);
    return m_downChannelsInfo;
}

QString JLinkSessionHub::rttSummaryText() const
{
    QMutexLocker lk(&m_catalogMutex);
    return m_rttSummaryText;
}

void JLinkSessionHub::refreshRttChannels()
{
    m_refreshChannelsRequested.store(true);
}

void JLinkSessionHub::setSimulatedRttChannelsInfo(const QVariantList &upList, const QVariantList &downList)
{
    {
        QMutexLocker lk(&m_catalogMutex);
        m_upChannelsInfo = upList;
        m_downChannelsInfo = downList;
        m_rttSummaryText = QStringLiteral("RTT: %1 Up / %2 Down").arg(upList.size()).arg(downList.size());
    }
    emit rttChannelsChanged();
}

void JLinkSessionHub::clearRttChannelsInfo()
{
    bool hadAny = false;
    {
        QMutexLocker lk(&m_catalogMutex);
        hadAny = !m_upChannelsInfo.isEmpty() || !m_downChannelsInfo.isEmpty() || !m_rttSummaryText.isEmpty();
        m_upChannelsInfo.clear();
        m_downChannelsInfo.clear();
        m_rttSummaryText.clear();
    }
    if (hadAny)
        emit rttChannelsChanged();
}

bool JLinkSessionHub::writeDownChannel(int downChannel, const QByteArray &data, QString *errorOut)
{
    if (!m_connected.load()) {
        if (errorOut) *errorOut = QStringLiteral("J-Link RTT session is not connected");
        return false;
    }
    if (data.isEmpty())
        return true;

    QMutexLocker lk(&m_txMutex);
    constexpr int kMaxTxChunks = 4096;
    if (m_txQueue.size() >= kMaxTxChunks) {
        if (errorOut)
            *errorOut = QStringLiteral("J-Link RTT TX queue full (target halted?)");
        return false;
    }
    m_txQueue.enqueue(qMakePair(qBound(0, downChannel, 15), data));
    m_txPending.store(true, std::memory_order_release);
    return true;
}

void JLinkSessionHub::dispatchUpChannelBytes(int upChannel, const QByteArray &data)
{
    if (data.isEmpty())
        return;
    QVector<std::function<void(const QByteArray &)>> targets;
    {
        QMutexLocker lk(&m_mutex);
        for (auto it = m_subscribers.constBegin(); it != m_subscribers.constEnd(); ++it) {
            if (it->upChannel == upChannel && it->cb.onBytes)
                targets.push_back(it->cb.onBytes);
        }
    }
    for (const auto &fn : targets)
        fn(data);
}

void JLinkSessionHub::notifyAllConnected(bool connected)
{
    QVector<std::function<void(bool)>> targets;
    {
        QMutexLocker lk(&m_mutex);
        for (auto it = m_subscribers.constBegin(); it != m_subscribers.constEnd(); ++it) {
            if (it->cb.onConnectedChanged)
                targets.push_back(it->cb.onConnectedChanged);
        }
    }
    for (const auto &fn : targets)
        fn(connected);
}

void JLinkSessionHub::notifyAllError(const QString &err)
{
    QVector<std::function<void(const QString &)>> targets;
    {
        QMutexLocker lk(&m_mutex);
        for (auto it = m_subscribers.constBegin(); it != m_subscribers.constEnd(); ++it) {
            if (it->cb.onError)
                targets.push_back(it->cb.onError);
        }
    }
    for (const auto &fn : targets)
        fn(err);
}

void JLinkSessionHub::notifyAllInfo(const QString &info)
{
    QVector<std::function<void(const QString &)>> targets;
    {
        QMutexLocker lk(&m_mutex);
        for (auto it = m_subscribers.constBegin(); it != m_subscribers.constEnd(); ++it) {
            if (it->cb.onInfo)
                targets.push_back(it->cb.onInfo);
        }
    }
    for (const auto &fn : targets)
        fn(info);
}

void JLinkSessionHub::runWorker()
{
    struct WorkerGuard {
        std::atomic<bool> &flag;
        ~WorkerGuard() { flag.store(false); }
    } runningGuard{ m_workerRunning };

    JLinkSessionConfig cfg;
    {
        QMutexLocker lk(&m_mutex);
        cfg = m_config;
    }

    QLibrary lib(cfg.dllPath);
    if (!lib.load()) {
        notifyAllError(QStringLiteral("Failed to load %1: %2").arg(cfg.dllPath, lib.errorString()));
        notifyAllConnected(false);
        return;
    }

    auto fnOpenEx      = reinterpret_cast<JLinkOpenExFn>(lib.resolve("JLINKARM_OpenEx"));
    auto fnClose       = reinterpret_cast<JLinkCloseFn>(lib.resolve("JLINKARM_Close"));
    auto fnConnect     = reinterpret_cast<JLinkConnectFn>(lib.resolve("JLINKARM_Connect"));
    auto fnExecCmd     = reinterpret_cast<JLinkExecCmdFn>(lib.resolve("JLINKARM_ExecCommand"));
    auto fnTifSelect   = reinterpret_cast<JLinkTifSelectFn>(lib.resolve("JLINKARM_TIF_Select"));
    auto fnSetSpeed    = reinterpret_cast<JLinkSetSpeedFn>(lib.resolve("JLINKARM_SetSpeed"));
    auto fnSelectUsbSn = reinterpret_cast<JLinkSelectUsbSnFn>(lib.resolve("JLINKARM_EMU_SelectByUSBSN"));
    auto fnIsHalted    = reinterpret_cast<JLinkIsHaltedFn>(lib.resolve("JLINKARM_IsHalted"));
    auto fnGo          = reinterpret_cast<JLinkGoFn>(lib.resolve("JLINKARM_Go"));
    auto fnRttControl  = reinterpret_cast<JLinkRttControlFn>(lib.resolve("JLINK_RTTERMINAL_Control"));
    auto fnRttRead     = reinterpret_cast<JLinkRttReadFn>(lib.resolve("JLINK_RTTERMINAL_Read"));
    auto fnRttWrite    = reinterpret_cast<JLinkRttWriteFn>(lib.resolve("JLINK_RTTERMINAL_Write"));

    if (!fnOpenEx || !fnClose || !fnConnect || !fnExecCmd || !fnTifSelect || !fnSetSpeed
        || !fnRttControl || !fnRttRead || !fnRttWrite) {
        notifyAllError(QStringLiteral("Incompatible JLink_x64.dll (missing RTT API exports)"));
        notifyAllConnected(false);
        return;
    }

    tl_hubLastError.clear();
    if (!cfg.usbSerial.isEmpty() && fnSelectUsbSn) {
        bool ok = false;
        const quint32 sn = cfg.usbSerial.toUInt(&ok);
        if (ok && sn > 0)
            fnSelectUsbSn(sn);
    }

    const char *openErr = fnOpenEx(&hubQuietLogCb, &hubErrorCb);
    if (openErr && openErr[0] != '\0') {
        notifyAllError(QStringLiteral("J-Link Open failed: %1").arg(QString::fromLocal8Bit(openErr)));
        notifyAllConnected(false);
        return;
    }

    auto execCmd = [&](const QString &cmd, QString *errOut) -> bool {
        char errBuf[512] = { 0 };
        const QByteArray raw = cmd.toLocal8Bit();
        const int r = fnExecCmd(raw.constData(), errBuf, static_cast<int>(sizeof(errBuf)));
        if (r < 0 || errBuf[0] != '\0') {
            if (errOut) {
                *errOut = (errBuf[0] != '\0')
                              ? QString::fromLocal8Bit(errBuf).trimmed()
                              : QStringLiteral("Command failed (%1): %2").arg(r).arg(cmd);
            }
            return false;
        }
        return true;
    };

    QString cmdErr;
    execCmd(QStringLiteral("SuppressGUI = 1"), nullptr);

    if (!execCmd(QStringLiteral("Device = %1").arg(cfg.device), &cmdErr)) {
        notifyAllError(QStringLiteral("J-Link Device error: %1").arg(cmdErr));
        fnClose();
        notifyAllConnected(false);
        return;
    }

    const int tif = (cfg.iface == QStringLiteral("JTAG")) ? 0 : 1;
    if (fnTifSelect(tif) != 0) {
        notifyAllError(QStringLiteral("J-Link failed to select %1 interface").arg(cfg.iface));
        fnClose();
        notifyAllConnected(false);
        return;
    }

    fnSetSpeed(static_cast<quint32>(cfg.speedKhz));

    if (fnConnect() < 0) {
        const QString detail = tl_hubLastError.isEmpty()
                                   ? QStringLiteral("Check SWD/JTAG wiring, target power, and Device name")
                                   : tl_hubLastError;
        notifyAllError(QStringLiteral("J-Link Connect failed: %1").arg(detail));
        fnClose();
        notifyAllConnected(false);
        return;
    }

    // Match SEGGER RTT Viewer "Force go on connect" when standalone,
    // but NEVER resume a halted MCU if an external debugger (e.g. Ozone) is active!
    if (fnIsHalted && fnIsHalted() == 1) {
        if (isExternalDebuggerRunning()) {
            notifyAllInfo(QStringLiteral("Target MCU is halted (debugger active) — keeping halted state"));
        } else if (cfg.forceGo && fnGo) {
            fnGo();
        }
    }

    auto applyRttAddressConfig = [&](QString *errOut) -> bool {
        if (cfg.rttAddress.isEmpty())
            return true;
        const QStringList parts = cfg.rttAddress.split(QRegularExpression(QStringLiteral("[\\s,;]+")), Qt::SkipEmptyParts);
        if (parts.size() >= 2)
            return execCmd(QStringLiteral("SetRTTSearchRanges %1 %2").arg(parts[0], parts[1]), errOut);
        if (parts.size() == 1)
            return execCmd(QStringLiteral("SetRTTAddr %1").arg(parts[0]), errOut);
        return true;
    };

    if (!applyRttAddressConfig(&cmdErr)) {
        notifyAllError(QStringLiteral("RTT address config failed: %1").arg(cmdErr));
        fnClose();
        notifyAllConnected(false);
        return;
    }

    if (fnRttControl(kJLinkRttCmdStart, nullptr) < 0) {
        notifyAllError(QStringLiteral("J-Link RTT Start failed (check RTT Control Block address)"));
        fnClose();
        notifyAllConnected(false);
        return;
    }

    // Helper: query SEGGER RTT Control Block for all Up/Down channel descriptors
    auto probeRttDescriptors = [&](bool emitLogSummary) -> bool {
        quint32 upDir = 0u;
        quint32 dnDir = 1u;
        const int nUp = fnRttControl(kJLinkRttCmdGetNumBuf, &upDir);
        const int nDn = fnRttControl(kJLinkRttCmdGetNumBuf, &dnDir);
        if (nUp <= 0 && nDn <= 0)
            return false;

        const int safeUp = qBound(0, nUp, 16);
        const int safeDn = qBound(0, nDn, 16);
        QVariantList upList;
        QVariantList dnList;
        QStringList upNames;
        QStringList dnNames;

        auto readDir = [&](quint32 dir, int count, QVariantList &dest, QStringList &summaryParts) {
            for (int i = 0; i < count; ++i) {
                JLinkRttBufDescRaw desc{};
                desc.BufferIndex = i;
                desc.Direction = dir;
                QString chName;
                quint32 sz = 0;
                quint32 flags = 0;
                if (fnRttControl(kJLinkRttCmdGetDesc, &desc) >= 0) {
                    desc.acName[31] = '\0';
                    chName = QString::fromUtf8(desc.acName).trimmed();
                    sz = desc.SizeOfBuffer;
                    flags = desc.Flags;
                }
                const QString lbl = formatRttChannelLabel(i, chName, sz);
                const QString modeTxt = rttModeFlagsToString(flags);
                dest.append(QVariantMap{
                    { QStringLiteral("index"), i },
                    { QStringLiteral("name"), chName },
                    { QStringLiteral("size"), static_cast<int>(sz) },
                    { QStringLiteral("flags"), static_cast<int>(flags) },
                    { QStringLiteral("mode"), modeTxt },
                    { QStringLiteral("label"), lbl }
                });
                summaryParts << lbl;
            }
        };

        readDir(0u, safeUp, upList, upNames);
        readDir(1u, safeDn, dnList, dnNames);

        const QString summary = QStringLiteral("RTT CB: Up(%1) [%2] | Down(%3) [%4]")
                                    .arg(safeUp)
                                    .arg(upNames.join(QStringLiteral(", ")))
                                    .arg(safeDn)
                                    .arg(dnNames.join(QStringLiteral(", ")));
        {
            QMutexLocker lk(&m_catalogMutex);
            m_upChannelsInfo = upList;
            m_downChannelsInfo = dnList;
            m_rttSummaryText = summary;
        }
        QMetaObject::invokeMethod(this, &JLinkSessionHub::rttChannelsChanged, Qt::QueuedConnection);
        if (emitLogSummary)
            notifyAllInfo(summary);
        return true;
    };

    // Require an actual SEGGER RTT Control Block before reporting Connected!
    // Poll briefly (~1.2s) in case J-Link's auto RAM scan finishes asynchronously.
    bool channelsDiscovered = false;
    for (int attempt = 0; attempt < 24 && !m_stop.load(); ++attempt) {
        if (probeRttDescriptors(false)) {
            channelsDiscovered = true;
            break;
        }
        QThread::msleep(50);
    }

    if (m_stop.load()) {
        fnRttControl(kJLinkRttCmdStop, nullptr);
        fnClose();
        clearRttChannelsInfo();
        notifyAllConnected(false);
        return;
    }

    if (!channelsDiscovered) {
        const QString reason = cfg.rttAddress.isEmpty()
                                   ? QStringLiteral("J-Link connected to %1 (%2), but no RTT Control Block found in default RAM — specify RTT Addr or Search Range (e.g. 0x9fec0)")
                                         .arg(cfg.device, cfg.iface)
                                   : QStringLiteral("J-Link connected to %1 (%2), but no RTT Control Block found at %3 — verify address & firmware RTT init")
                                         .arg(cfg.device, cfg.iface, cfg.rttAddress);
        notifyAllError(reason);
        fnRttControl(kJLinkRttCmdStop, nullptr);
        fnClose();
        clearRttChannelsInfo();
        notifyAllConnected(false);
        return;
    }

    m_connected.store(true);
    notifyAllConnected(true);
    QMetaObject::invokeMethod(this, &JLinkSessionHub::sessionStateChanged, Qt::QueuedConnection);
    notifyAllInfo(rttSummaryText());
    m_refreshChannelsRequested.store(false);

    // Persist ONLY verified RTT connections into MRU recent devices (on main Qt thread)
    int firstUpCh = 0;
    int firstDnCh = 0;
    {
        QMutexLocker lk(&m_mutex);
        if (!m_subscribers.isEmpty()) {
            const auto &sub = m_subscribers.constBegin().value();
            firstUpCh = sub.upChannel;
            firstDnCh = sub.downChannel;
        }
    }
    QMetaObject::invokeMethod(this, [this, cfg, firstUpCh, firstDnCh]() {
        recordRecentConfig(cfg.device, cfg.iface, cfg.speedKhz, firstUpCh, firstDnCh, cfg.rttAddress);
    }, Qt::QueuedConnection);

    QByteArray readBuf(16384, Qt::Uninitialized);
    uint64_t cachedSubVer = 0;
    QVector<std::function<void(const QByteArray &)>> cachedUpCallbacks[16];
    auto refreshCallbacksIfNeeded = [&]() {
        const uint64_t ver = m_subVersion.load(std::memory_order_acquire);
        if (ver == cachedSubVer)
            return;
        for (int c = 0; c < 16; ++c)
            cachedUpCallbacks[c].clear();
        {
            QMutexLocker lk(&m_mutex);
            for (auto it = m_subscribers.constBegin(); it != m_subscribers.constEnd(); ++it) {
                if (it->cb.onBytes)
                    cachedUpCallbacks[it->upChannel & 15].push_back(it->cb.onBytes);
            }
        }
        cachedSubVer = ver;
    };

    while (!m_stop.load()) {
        // 0. Re-probe RTT channel descriptors on user request
        if (m_refreshChannelsRequested.exchange(false)) {
            if (!probeRttDescriptors(true))
                notifyAllInfo(QStringLiteral("RTT Control Block not reachable right now"));
        }
        // 1. Drain outbound TX queue across all Down channels (lock-free skip when idle)
        if (m_txPending.load(std::memory_order_acquire)) {
            for (;;) {
                QPair<int, QByteArray> tx;
                {
                    QMutexLocker lk(&m_txMutex);
                    if (m_txQueue.isEmpty()) {
                        m_txPending.store(false, std::memory_order_release);
                        break;
                    }
                    tx = m_txQueue.dequeue();
                    if (m_txQueue.isEmpty())
                        m_txPending.store(false, std::memory_order_release);
                }
                if (!tx.second.isEmpty()) {
                    fnRttWrite(static_cast<quint32>(tx.first),
                               tx.second.constData(),
                               static_cast<quint32>(tx.second.size()));
                }
            }
        }

        // 2. Lock-free active Up-channel bitmask + versioned callback cache (zero per-iter heap allocs!)
        const uint16_t activeMask = m_activeUpMask.load(std::memory_order_acquire);
        if (activeMask == 0)
            break;
        refreshCallbacksIfNeeded();

        bool gotAnyData = false;
        bool readFailed = false;
        int failedCh = -1;
        int failedCode = 0;
        for (int ch = 0; ch < 16; ++ch) {
            if ((activeMask & (1u << static_cast<unsigned>(ch))) == 0)
                continue;
            const int n = fnRttRead(static_cast<quint32>(ch),
                                    readBuf.data(),
                                    static_cast<quint32>(readBuf.size()));
            if (n > 0) {
                gotAnyData = true;
                const QByteArray payload(readBuf.constData(), n);
                const auto &targets = cachedUpCallbacks[ch];
                for (const auto &fn : targets)
                    fn(payload);
            } else if (n < 0) {
                failedCh = ch;
                failedCode = n;
                readFailed = true;
                break;
            }
        }
        if (readFailed) {
            if (!m_autoReconnect.load(std::memory_order_acquire)) {
                // Safe non-preemptive default: release J-Link immediately and notify user instead
                // of repeatedly calling JLINKARM_Connect() while another debugger/flasher uses the probe.
                if (!m_stop.load()) {
                    notifyAllError(QStringLiteral("J-Link RTT disconnected (code %1 on Ch%2) — probe released; click Connect to reconnect")
                                       .arg(failedCode).arg(failedCh));
                }
                break;
            }

            // Opt-in auto-reattach: tolerate brief J-Link bus hiccups during target reset / attach
            notifyAllInfo(QStringLiteral("J-Link bus busy (debugger attach / target reset?), re-attaching RTT..."));
            bool recovered = false;
            for (int attempt = 0; attempt < 40 && !m_stop.load() && m_autoReconnect.load(std::memory_order_acquire); ++attempt) {
                QThread::msleep(150);
                if (m_stop.load() || !m_autoReconnect.load(std::memory_order_acquire))
                    break;
                fnRttControl(kJLinkRttCmdStop, nullptr);
                if (fnConnect() >= 0) {
                    applyRttAddressConfig(nullptr);
                    if (fnRttControl(kJLinkRttCmdStart, nullptr) >= 0) {
                        const int probe = fnRttRead(static_cast<quint32>(failedCh),
                                                    readBuf.data(),
                                                    static_cast<quint32>(readBuf.size()));
                        if (probe >= 0) {
                            if (probe > 0)
                                dispatchUpChannelBytes(failedCh, QByteArray(readBuf.constData(), probe));
                            probeRttDescriptors(false);
                            notifyAllInfo(QStringLiteral("J-Link RTT resumed"));
                            recovered = true;
                            break;
                        }
                    }
                }
            }
            if (!recovered) {
                if (!m_stop.load()) {
                    notifyAllError(QStringLiteral("J-Link RTT disconnected (%1 on Ch%2) — probe released; click Connect to reconnect")
                                       .arg(failedCode).arg(failedCh));
                }
                break;
            }
            continue;
        }

        if (!gotAnyData)
            QThread::msleep(1);
    }

    fnRttControl(kJLinkRttCmdStop, nullptr);
    fnClose();
    clearRttChannelsInfo();

    if (m_connected.exchange(false)) {
        notifyAllConnected(false);
        QMetaObject::invokeMethod(this, &JLinkSessionHub::sessionStateChanged, Qt::QueuedConnection);
    }
}

// ════════════════════════════════════════════════════════════════════════
//  JLinkRttTelemetrySource (Per-tool handle onto shared JLinkSessionHub)
// ════════════════════════════════════════════════════════════════════════

JLinkRttTelemetrySource::JLinkRttTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
}

JLinkRttTelemetrySource::~JLinkRttTelemetrySource()
{
    close();
}

QString JLinkRttTelemetrySource::endpointSummary() const
{
    return QStringLiteral("J-Link RTT · %1 · %2 %3kHz · Ch%4")
        .arg(m_device.isEmpty() ? QStringLiteral("Auto") : m_device)
        .arg(m_interface)
        .arg(m_speedKhz)
        .arg(m_upChannel);
}

bool JLinkRttTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();

    JLinkSessionConfig cfg;
    cfg.device = params.value(QStringLiteral("device")).toString().trimmed();
    cfg.iface = params.value(QStringLiteral("interface"), QStringLiteral("SWD")).toString().trimmed().toUpper();
    if (cfg.iface != QStringLiteral("JTAG"))
        cfg.iface = QStringLiteral("SWD");
    cfg.speedKhz = qBound(10, params.value(QStringLiteral("speedKhz"), 4000).toInt(), 50000);
    cfg.rttAddress = params.value(QStringLiteral("rttAddress")).toString().trimmed();
    cfg.usbSerial = params.value(QStringLiteral("usbSerial")).toString().trimmed();
    cfg.dllPath = params.value(QStringLiteral("dllPath")).toString().trimmed();
    cfg.forceGo = params.value(QStringLiteral("forceGo"), true).toBool();

    m_device = cfg.device;
    m_interface = cfg.iface;
    m_speedKhz = cfg.speedKhz;
    m_upChannel = qBound(0, params.value(QStringLiteral("upChannel"), 1).toInt(), 15);
    m_downChannel = qBound(0, params.value(QStringLiteral("downChannel"), 0).toInt(), 15);
    const bool dryRun = params.value(QStringLiteral("dryRunLoopback"), false).toBool();

    {
        QMutexLocker rxLk(&m_rxMutex);
        m_pendingRx.clear();
    }
    m_rxScheduled.store(false, std::memory_order_release);

    JLinkSessionHub::SubscriptionCallbacks cbs;
    cbs.onBytes = [this](const QByteArray &chunk) {
        if (chunk.isEmpty())
            return;
        bool scheduleNow = false;
        {
            QMutexLocker rxLk(&m_rxMutex);
            constexpr qsizetype kMaxPendingRxBytes = 2 * 1024 * 1024;
            if (m_pendingRx.size() + chunk.size() > kMaxPendingRxBytes) {
                const qsizetype drop = (m_pendingRx.size() + chunk.size()) - kMaxPendingRxBytes;
                if (drop >= m_pendingRx.size())
                    m_pendingRx.clear();
                else
                    m_pendingRx.remove(0, drop);
            }
            m_pendingRx.append(chunk);
            if (!m_rxScheduled.exchange(true, std::memory_order_acq_rel))
                scheduleNow = true;
        }
        if (scheduleNow)
            QMetaObject::invokeMethod(this, &JLinkRttTelemetrySource::dispatchPendingRx, Qt::QueuedConnection);
    };
    cbs.onConnectedChanged = [this](bool conn) {
        QMetaObject::invokeMethod(this, [this, conn]() {
            if (m_subId > 0 && m_connected.exchange(conn) != conn)
                emit connectedChanged(conn);
        }, Qt::QueuedConnection);
    };
    cbs.onError = [this](const QString &err) {
        QMetaObject::invokeMethod(this, [this, err]() {
            if (m_subId > 0)
                emit errorOccurred(err);
        }, Qt::QueuedConnection);
    };
    cbs.onInfo = [this](const QString &info) {
        QMetaObject::invokeMethod(this, [this, info]() {
            if (m_subId > 0)
                emit infoMessage(info);
        }, Qt::QueuedConnection);
    };

    const int id = JLinkSessionHub::instance().subscribe(cfg, m_upChannel, m_downChannel, std::move(cbs), errorOut, dryRun);
    if (id <= 0)
        return false;

    m_subId = id;
    return true;
}

void JLinkRttTelemetrySource::setChannels(int upChannel, int downChannel)
{
    m_upChannel = qBound(0, upChannel, 15);
    m_downChannel = qBound(0, downChannel, 15);
    if (m_subId > 0)
        JLinkSessionHub::instance().updateSubscriptionChannels(m_subId, m_upChannel, m_downChannel);
}

void JLinkRttTelemetrySource::dispatchPendingRx()
{
    QByteArray batch;
    {
        QMutexLocker rxLk(&m_rxMutex);
        batch.swap(m_pendingRx);
        m_rxScheduled.store(false, std::memory_order_release);
    }
    if (m_subId > 0 && !batch.isEmpty())
        emit bytesReceived(batch);
}

void JLinkRttTelemetrySource::close()
{
    if (m_subId > 0) {
        const int oldId = m_subId;
        m_subId = 0;
        JLinkSessionHub::instance().unsubscribe(oldId);
    }
    {
        QMutexLocker rxLk(&m_rxMutex);
        m_pendingRx.clear();
    }
    m_rxScheduled.store(false, std::memory_order_release);
    if (m_connected.exchange(false))
        emit connectedChanged(false);
}

bool JLinkRttTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!m_connected.load() || m_subId <= 0) {
        if (errorOut) *errorOut = QStringLiteral("J-Link RTT is not connected");
        return false;
    }
    return JLinkSessionHub::instance().writeDownChannel(m_downChannel, data, errorOut);
}
