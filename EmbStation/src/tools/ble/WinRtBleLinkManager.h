#ifndef WINRTBLELINKMANAGER_H
#define WINRTBLELINKMANAGER_H

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <memory>

// Native Windows WinRT BLE Link-Layer Manager (IBluetoothLEDevice3/5/6 + IBluetoothAdapter4):
// - Reads & monitors real negotiated Connection Interval, Slave Latency, and Supervision Timeout
// - Reads & monitors active TX / RX PHY (1M / 2M / Coded) & LE Secure Connections (LESC) status
// - Queries local Bluetooth adapter hardware capabilities (2M PHY, Coded PHY, LESC, ExtAdv)
// - Requests Windows preferred connection parameter presets (Throughput / Balanced / Power / Default)
// - Refreshes Windows GATT device cache (BluetoothCacheMode_Uncached) just like nRF Connect
class WinRtBleLinkManager : public QObject
{
    Q_OBJECT

public:
    explicit WinRtBleLinkManager(QObject *parent = nullptr);
    ~WinRtBleLinkManager() override;

    bool isSupported() const;
    QVariantMap presetProfiles() const;
    QVariantMap adapterCapabilities() const;

    static QString normalizePresetName(const QString &preset);
    static double rawIntervalToMs(quint16 rawUnits);
    static int rawTimeoutToMs(quint16 rawUnits);
    static QString formatPhyLabel(bool phy1m, bool phy2m, bool coded);
    static QString formatCompactPhy(const QString &txPhy, const QString &rxPhy);

    void attach(const QString &address, const QString &addressType = QString());
    void detach();
    void refresh();
    void requestPreset(const QString &preset);
    void refreshGattCache();

signals:
    void linkParametersUpdated(const QString &address,
                               int rawInterval,
                               double intervalMs,
                               int latency,
                               int timeoutMs,
                               bool fromEvent);
    void phyUpdated(const QString &address,
                    const QString &txPhy,
                    const QString &rxPhy,
                    bool fromEvent);
    void securityInfoUpdated(const QString &address, bool wasSecureConnection);
    void adapterCapabilitiesUpdated(const QVariantMap &caps);
    void presetRequestCompleted(const QString &address,
                                bool ok,
                                const QString &preset,
                                const QString &status,
                                const QString &message);
    void gattCacheRefreshed(const QString &address,
                            bool ok,
                            int serviceCount,
                            const QString &message);
    void linkLog(const QString &operation, const QString &status, const QString &message);

private:
    struct SharedState;
    std::shared_ptr<SharedState> m_state;
};

#endif // WINRTBLELINKMANAGER_H
