#ifndef WINRTBLEADVWATCHER_H
#define WINRTBLEADVWATCHER_H

#include "BleAdvParser.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

struct WinRtBleAdvPacket {
    QString address;          // "AA:BB:CC:DD:EE:FF"
    int rssi = -100;
    QString advType;          // "ADV_IND", "SCAN_RSP", "ADV_NONCONN_IND", ...
    QString addressType;      // "Public", "Random", "Unspecified"
    QString localName;        // Direct WinRT Advertisement.LocalName fallback
    bool connectable = true;
    bool hasConnectableFlag = false;
    bool hasTxPower = false;
    int txPowerDbm = 0;
    int coalescedCount = 1;   // How many raw packets were merged during coalescing window
    QVector<BleAdSection> sections;
};

Q_DECLARE_METATYPE(WinRtBleAdvPacket)

// Native Windows WinRT BluetoothLEAdvertisementWatcher (Active Scan + Extended Adv + full raw DataSections).
// Gracefully compiles as a no-op stub on non-MSVC/non-Windows platforms.
class WinRtBleAdvWatcher : public QObject
{
    Q_OBJECT
public:
    explicit WinRtBleAdvWatcher(QObject *parent = nullptr);
    ~WinRtBleAdvWatcher() override;

    bool isSupported() const;
    bool start(QString *errorOut = nullptr);
    void stop();

signals:
    void advertisementReceived(const WinRtBleAdvPacket &packet);

private:
    void flushCoalescedPackets();

    struct Impl;
    Impl *m_impl = nullptr;
    QMutex m_stageMutex;
    QHash<QString, WinRtBleAdvPacket> m_stagedPackets;
    QTimer m_flushTimer;
};

#endif // WINRTBLEADVWATCHER_H
