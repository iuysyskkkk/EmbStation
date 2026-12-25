#ifndef JLINKSESSIONHUB_H
#define JLINKSESSIONHUB_H

#include "ITransportSource.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QPair>
#include <QQueue>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <functional>

struct JLinkDeviceEntry {
    QString name;
    QString nameLower;
    QString manufacturer;
    QString manufacturerLower;
    quint32 flashSize = 0;
    quint32 ramSize = 0;
};

struct JLinkSessionConfig {
    QString dllPath;
    QString device;
    QString iface = QStringLiteral("SWD");
    int speedKhz = 4000;
    QString rttAddress;
    QString usbSerial;
    bool forceGo = true;
};

// Process-wide single-probe SEGGER J-Link RTT hub.
// Maintains ONE physical SWD/JTAG connection via dynamically loaded JLink_x64.dll
// and multiplexes multiple RTT Up/Down channels (e.g. Ch0 -> Serial/RTT console,
// Ch1 -> Wave Scope binary telemetry) simultaneously without probe contention.
class JLinkSessionHub : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int catalogCount READ catalogCount NOTIFY catalogChanged)
    Q_PROPERTY(QStringList recentDevices READ recentDevices NOTIFY recentConfigsChanged)
    Q_PROPERTY(QVariantList recentConfigs READ recentConfigs NOTIFY recentConfigsChanged)
    Q_PROPERTY(bool sessionConnected READ isSessionConnected NOTIFY sessionStateChanged)
    Q_PROPERTY(QString activeDevice READ activeDevice NOTIFY sessionStateChanged)
    Q_PROPERTY(QString activeInterface READ activeInterface NOTIFY sessionStateChanged)
    Q_PROPERTY(int activeSpeedKhz READ activeSpeedKhz NOTIFY sessionStateChanged)
    Q_PROPERTY(QString activeRttAddress READ activeRttAddress NOTIFY sessionStateChanged)
    Q_PROPERTY(QVariantList upChannelsInfo READ upChannelsInfo NOTIFY rttChannelsChanged)
    Q_PROPERTY(QVariantList downChannelsInfo READ downChannelsInfo NOTIFY rttChannelsChanged)
    Q_PROPERTY(QString rttSummaryText READ rttSummaryText NOTIFY rttChannelsChanged)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY autoReconnectChanged)
public:
    struct SubscriptionCallbacks {
        std::function<void(const QByteArray &)> onBytes;
        std::function<void(bool)> onConnectedChanged;
        std::function<void(const QString &)> onError;
        std::function<void(const QString &)> onInfo;
    };

    static JLinkSessionHub &instance();
    static QString detectJLinkDllPath();

    // SEGGER J-Link Device Database (reads all 14,000+ MCUs directly from JLink_x64.dll)
    int catalogCount() const;
    Q_INVOKABLE int ensureCatalogLoaded(const QString &dllPath = QString());
    Q_INVOKABLE QVariantList searchDevices(const QString &query, int maxResults = 80) const;

    // Persistent MRU Recent J-Link Configurations (Device + Interface + Speed + Channels + RTT Addr)
    QStringList recentDevices() const;
    QVariantList recentConfigs() const;
    Q_INVOKABLE void recordRecentConfig(const QString &device,
                                        const QString &iface,
                                        int speedKhz,
                                        int upChannel,
                                        int downChannel,
                                        const QString &rttAddress);
    Q_INVOKABLE QVariantMap findRecentConfig(const QString &device) const;
    Q_INVOKABLE void removeRecentConfig(const QString &device);

signals:
    void catalogChanged();
    void recentConfigsChanged();
    void sessionStateChanged();
    void rttChannelsChanged();
    void autoReconnectChanged();

public:

    // Subscribe to an RTT Up/Down channel pair. Opens the shared J-Link session if not yet active;
    // attaches immediately if another tool already opened the J-Link session.
    // Returns subscriberId > 0 on success, or 0 on validation failure.
    int subscribe(const JLinkSessionConfig &cfg,
                  int upChannel,
                  int downChannel,
                  SubscriptionCallbacks callbacks,
                  QString *errorOut,
                  bool dryRunLoopback = false);

    bool updateSubscriptionChannels(int subscriberId, int upChannel, int downChannel);
    void unsubscribe(int subscriberId);
    bool writeDownChannel(int downChannel, const QByteArray &data, QString *errorOut);

    bool isSessionConnected() const { return m_connected.load(); }
    int activeSubscriberCount() const;
    QString activeDevice() const;
    QString activeInterface() const;
    int activeSpeedKhz() const;
    QString activeRttAddress() const;

    QVariantList upChannelsInfo() const;
    QVariantList downChannelsInfo() const;
    QString rttSummaryText() const;
    Q_INVOKABLE void refreshRttChannels();

    bool autoReconnect() const { return m_autoReconnect.load(std::memory_order_acquire); }
    void setAutoReconnect(bool enabled);

    // Test / loopback helper: routes bytes to all subscribers listening on upChannel
    void dispatchUpChannelBytes(int upChannel, const QByteArray &data);
    void setSimulatedRttChannelsInfo(const QVariantList &upList, const QVariantList &downList);

private:
    explicit JLinkSessionHub(QObject *parent = nullptr);
    ~JLinkSessionHub() override;

    struct Subscriber {
        int id = 0;
        int upChannel = 0;
        int downChannel = 0;
        SubscriptionCallbacks cb;
    };

    void runWorker();
    void stopWorkerLocked();
    void rebuildActiveUpMaskLocked();
    void notifyAllConnected(bool connected);
    void notifyAllError(const QString &err);
    void notifyAllInfo(const QString &info);
    void clearRttChannelsInfo();
    void loadRecentConfigsFromSettings();
    void saveRecentConfigsToSettings() const;

    mutable QMutex m_mutex;
    int m_nextSubId = 1;
    QHash<int, Subscriber> m_subscribers;
    JLinkSessionConfig m_config;
    bool m_dryRunLoopback = false;

    mutable QMutex m_catalogMutex;
    QString m_catalogDllPath;
    QVector<JLinkDeviceEntry> m_catalog;
    QVariantList m_recentConfigs;
    QVariantList m_upChannelsInfo;
    QVariantList m_downChannelsInfo;
    QString m_rttSummaryText;

    QThread *m_worker = nullptr;
    std::atomic<bool> m_workerRunning{ false };
    std::atomic<bool> m_stop{ false };
    std::atomic<bool> m_connected{ false };
    std::atomic<bool> m_refreshChannelsRequested{ false };
    std::atomic<bool> m_autoReconnect{ false };
    std::atomic<uint16_t> m_activeUpMask{ 0 };
    std::atomic<uint64_t> m_subVersion{ 0 };
    std::atomic<bool> m_txPending{ false };

    QMutex m_txMutex;
    QQueue<QPair<int, QByteArray>> m_txQueue; // (downChannel, payload)
};

// Thin per-tool transport client backed by the shared JLinkSessionHub.
// Multiple tools (Serial / RTT + Wave Scope) can run simultaneously on one J-Link probe!
class JLinkRttTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit JLinkRttTelemetrySource(QObject *parent = nullptr);
    ~JLinkRttTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("J-Link RTT (Native)"); }
    bool isConnected() const override { return m_connected.load(); }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;
    void setChannels(int upChannel, int downChannel);
    int upChannel() const { return m_upChannel; }
    int downChannel() const { return m_downChannel; }

    static QString detectJLinkDllPath() { return JLinkSessionHub::detectJLinkDllPath(); }

signals:
    void infoMessage(const QString &message);

private:
    void dispatchPendingRx();

    int m_subId = 0;
    std::atomic<bool> m_connected{ false };
    QMutex m_rxMutex;
    QByteArray m_pendingRx;
    std::atomic<bool> m_rxScheduled{ false };
    QString m_device;
    QString m_interface = QStringLiteral("SWD");
    int m_speedKhz = 4000;
    int m_upChannel = 1;
    int m_downChannel = 0;
};

#endif // JLINKSESSIONHUB_H
