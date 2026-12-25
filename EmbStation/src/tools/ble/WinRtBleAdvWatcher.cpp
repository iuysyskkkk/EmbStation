#include "WinRtBleAdvWatcher.h"

#include <QMetaObject>

#if defined(Q_OS_WIN) && defined(_MSC_VER)

#include <qt_windows.h>
#include <roapi.h>
#include <robuffer.h>
#include <wrl.h>
#include <wrl/event.h>
#include <windows.devices.bluetooth.advertisement.h>
#include <windows.foundation.collections.h>
#include <windows.storage.streams.h>

using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;
using namespace ABI::Windows::Devices::Bluetooth;
using namespace ABI::Windows::Devices::Bluetooth::Advertisement;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Foundation::Collections;
using namespace ABI::Windows::Storage::Streams;

namespace {
QString formatBleMac(UINT64 addr)
{
    return QStringLiteral("%1:%2:%3:%4:%5:%6")
        .arg((addr >> 40) & 0xFFu, 2, 16, QLatin1Char('0'))
        .arg((addr >> 32) & 0xFFu, 2, 16, QLatin1Char('0'))
        .arg((addr >> 24) & 0xFFu, 2, 16, QLatin1Char('0'))
        .arg((addr >> 16) & 0xFFu, 2, 16, QLatin1Char('0'))
        .arg((addr >> 8) & 0xFFu, 2, 16, QLatin1Char('0'))
        .arg(addr & 0xFFu, 2, 16, QLatin1Char('0'))
        .toUpper();
}

QString advTypeToString(BluetoothLEAdvertisementType t)
{
    switch (t) {
    case BluetoothLEAdvertisementType_ConnectableUndirected:    return QStringLiteral("ADV_IND");
    case BluetoothLEAdvertisementType_ConnectableDirected:      return QStringLiteral("ADV_DIRECT_IND");
    case BluetoothLEAdvertisementType_ScannableUndirected:      return QStringLiteral("ADV_SCAN_IND");
    case BluetoothLEAdvertisementType_NonConnectableUndirected: return QStringLiteral("ADV_NONCONN_IND");
    case BluetoothLEAdvertisementType_ScanResponse:             return QStringLiteral("SCAN_RSP");
    default:                                                    return QStringLiteral("EXT_ADV");
    }
}

QString addrTypeToString(BluetoothAddressType t)
{
    switch (t) {
    case BluetoothAddressType_Public:      return QStringLiteral("Public");
    case BluetoothAddressType_Random:      return QStringLiteral("Random");
    case BluetoothAddressType_Unspecified:
    default:                               return QStringLiteral("Unspecified");
    }
}
} // namespace

struct WinRtBleAdvWatcher::Impl {
    ComPtr<IBluetoothLEAdvertisementWatcher> watcher;
    EventRegistrationToken token{};
    bool hasToken = false;
    bool running = false;
};

WinRtBleAdvWatcher::WinRtBleAdvWatcher(QObject *parent)
    : QObject(parent)
    , m_impl(new Impl())
{
    qRegisterMetaType<WinRtBleAdvPacket>("WinRtBleAdvPacket");
    m_flushTimer.setInterval(150);
    connect(&m_flushTimer, &QTimer::timeout, this, &WinRtBleAdvWatcher::flushCoalescedPackets);
}

WinRtBleAdvWatcher::~WinRtBleAdvWatcher()
{
    stop();
    delete m_impl;
    m_impl = nullptr;
}

bool WinRtBleAdvWatcher::isSupported() const
{
    return true;
}

bool WinRtBleAdvWatcher::start(QString *errorOut)
{
    stop();

    const HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
    Q_UNUSED(hrInit) // S_OK, S_FALSE, or RPC_E_CHANGED_MODE (already initialized on Qt UI STA) are all fine

    HStringReference className(RuntimeClass_Windows_Devices_Bluetooth_Advertisement_BluetoothLEAdvertisementWatcher);
    ComPtr<IInspectable> insp;
    HRESULT hr = RoActivateInstance(className.Get(), &insp);
    if (FAILED(hr) || !insp) {
        if (errorOut) *errorOut = QStringLiteral("WinRT RoActivateInstance(BluetoothLEAdvertisementWatcher) failed: 0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
        return false;
    }

    hr = insp.As(&m_impl->watcher);
    if (FAILED(hr) || !m_impl->watcher) {
        if (errorOut) *errorOut = QStringLiteral("WinRT QueryInterface(IBluetoothLEAdvertisementWatcher) failed");
        return false;
    }

    // Active scanning requests Scan Response packets (needed for Local Name & vendor SCAN_RSP data).
    // Keep AllowExtendedAdvertisements=FALSE: on Windows BT controllers, enabling BLE 5.0 Extended
    // Scan significantly degrades legacy ADV_IND -> SCAN_REQ/SCAN_RSP reliability in dense RF environments.
    m_impl->watcher->put_ScanningMode(BluetoothLEScanningMode_Active);

    ComPtr<IBluetoothLEAdvertisementWatcher2> watcher2;
    if (SUCCEEDED(m_impl->watcher.As(&watcher2)) && watcher2) {
        watcher2->put_AllowExtendedAdvertisements(FALSE);
    }

    QObject *guard = this;
    // Use FtmBase (free-threaded agile delegate) so WinRT can deliver callbacks reliably even from Qt GUI STA
    auto handler = Callback<Implements<RuntimeClassFlags<ClassicCom>,
                                       ITypedEventHandler<BluetoothLEAdvertisementWatcher *, BluetoothLEAdvertisementReceivedEventArgs *>,
                                       FtmBase>>(
        [this, guard](IBluetoothLEAdvertisementWatcher *, IBluetoothLEAdvertisementReceivedEventArgs *args) -> HRESULT {
            if (!args)
                return S_OK;

            WinRtBleAdvPacket pkt;

            UINT64 rawAddr = 0;
            if (SUCCEEDED(args->get_BluetoothAddress(&rawAddr)))
                pkt.address = formatBleMac(rawAddr);
            if (pkt.address.isEmpty())
                return S_OK;

            INT16 rssi = -100;
            if (SUCCEEDED(args->get_RawSignalStrengthInDBm(&rssi)))
                pkt.rssi = static_cast<int>(rssi);

            BluetoothLEAdvertisementType advType = BluetoothLEAdvertisementType_ConnectableUndirected;
            if (SUCCEEDED(args->get_AdvertisementType(&advType))) {
                pkt.advType = advTypeToString(advType);
                if (advType == BluetoothLEAdvertisementType_ConnectableUndirected
                    || advType == BluetoothLEAdvertisementType_ConnectableDirected) {
                    pkt.connectable = true;
                    pkt.hasConnectableFlag = true;
                } else if (advType == BluetoothLEAdvertisementType_NonConnectableUndirected
                           || advType == BluetoothLEAdvertisementType_ScannableUndirected) {
                    pkt.connectable = false;
                    pkt.hasConnectableFlag = true;
                }
            }

            ComPtr<IBluetoothLEAdvertisementReceivedEventArgs2> args2;
            if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args2))) && args2) {
                BluetoothAddressType addrType = BluetoothAddressType_Unspecified;
                if (SUCCEEDED(args2->get_BluetoothAddressType(&addrType)))
                    pkt.addressType = addrTypeToString(addrType);

                boolean isConn = FALSE;
                if (SUCCEEDED(args2->get_IsConnectable(&isConn))) {
                    // Only override connectable on non-ScanResponse packets (ScanResponse itself has IsConnectable=false)
                    if (advType != BluetoothLEAdvertisementType_ScanResponse) {
                        pkt.connectable = (isConn != FALSE);
                        pkt.hasConnectableFlag = true;
                    }
                }

                ComPtr<IReference<INT16>> txRef;
                if (SUCCEEDED(args2->get_TransmitPowerLevelInDBm(&txRef)) && txRef) {
                    INT16 txVal = 0;
                    if (SUCCEEDED(txRef->get_Value(&txVal))) {
                        pkt.hasTxPower = true;
                        pkt.txPowerDbm = static_cast<int>(txVal);
                    }
                }
            }

            ComPtr<IBluetoothLEAdvertisement> adv;
            if (SUCCEEDED(args->get_Advertisement(&adv)) && adv) {
                HString winrtName;
                if (SUCCEEDED(adv->get_LocalName(winrtName.GetAddressOf()))) {
                    UINT32 nLen = 0;
                    const wchar_t *rawName = winrtName.GetRawBuffer(&nLen);
                    if (rawName && nLen > 0)
                        pkt.localName = QString::fromWCharArray(rawName, static_cast<int>(nLen)).trimmed();
                }

                ComPtr<IVector<BluetoothLEAdvertisementDataSection *>> sections;
                if (SUCCEEDED(adv->get_DataSections(&sections)) && sections) {
                    UINT32 secCount = 0;
                    if (SUCCEEDED(sections->get_Size(&secCount))) {
                        pkt.sections.reserve(static_cast<int>(secCount));
                        for (UINT32 i = 0; i < secCount; ++i) {
                            ComPtr<IBluetoothLEAdvertisementDataSection> sec;
                            if (FAILED(sections->GetAt(i, &sec)) || !sec)
                                continue;
                            BYTE adType = 0;
                            ComPtr<IBuffer> buf;
                            if (FAILED(sec->get_DataType(&adType)) || FAILED(sec->get_Data(&buf)) || !buf)
                                continue;

                            UINT32 len = 0;
                            if (FAILED(buf->get_Length(&len)))
                                continue;

                            BleAdSection s;
                            s.type = static_cast<quint8>(adType);
                            if (len > 0) {
                                ComPtr<Windows::Storage::Streams::IBufferByteAccess> byteAccess;
                                byte *rawPtr = nullptr;
                                if (SUCCEEDED(buf.As(&byteAccess)) && byteAccess
                                    && SUCCEEDED(byteAccess->Buffer(&rawPtr)) && rawPtr) {
                                    s.data = QByteArray(reinterpret_cast<const char *>(rawPtr), static_cast<int>(len));
                                }
                            }
                            pkt.sections.push_back(std::move(s));
                        }
                    }
                }
            }

            // Coalesce high-rate RF packets per (address, advType) off the GUI thread so
            // crowded BLE environments (150-400 adv/s) never flood the Qt event queue.
            const QString stageKey = pkt.address + QLatin1Char('|') + pkt.advType;
            {
                QMutexLocker lk(&m_stageMutex);
                auto it = m_stagedPackets.find(stageKey);
                if (it != m_stagedPackets.end()) {
                    const int prevCount = it->coalescedCount;
                    if (pkt.localName.isEmpty() && !it->localName.isEmpty())
                        pkt.localName = it->localName;
                    pkt.coalescedCount = prevCount + 1;
                    it.value() = std::move(pkt);
                } else if (m_stagedPackets.size() < 2048) {
                    m_stagedPackets.insert(stageKey, std::move(pkt));
                }
            }
            return S_OK;
        });

    hr = m_impl->watcher->add_Received(handler.Get(), &m_impl->token);
    if (FAILED(hr)) {
        if (errorOut) *errorOut = QStringLiteral("WinRT add_Received failed");
        m_impl->watcher.Reset();
        return false;
    }
    m_impl->hasToken = true;

    hr = m_impl->watcher->Start();
    if (FAILED(hr)) {
        if (errorOut) *errorOut = QStringLiteral("WinRT BluetoothLEAdvertisementWatcher::Start failed: 0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
        stop();
        return false;
    }

    m_impl->running = true;
    m_flushTimer.start();
    return true;
}

void WinRtBleAdvWatcher::flushCoalescedPackets()
{
    QVector<WinRtBleAdvPacket> batch;
    {
        QMutexLocker lk(&m_stageMutex);
        if (m_stagedPackets.isEmpty())
            return;
        batch.reserve(m_stagedPackets.size());
        for (auto it = m_stagedPackets.begin(); it != m_stagedPackets.end(); ++it)
            batch.push_back(std::move(it.value()));
        m_stagedPackets.clear();
    }
    for (const WinRtBleAdvPacket &pkt : batch)
        emit advertisementReceived(pkt);
}

void WinRtBleAdvWatcher::stop()
{
    m_flushTimer.stop();
    {
        QMutexLocker lk(&m_stageMutex);
        m_stagedPackets.clear();
    }
    if (!m_impl)
        return;
    if (m_impl->watcher) {
        if (m_impl->running) {
            m_impl->watcher->Stop();
            m_impl->running = false;
        }
        if (m_impl->hasToken) {
            m_impl->watcher->remove_Received(m_impl->token);
            m_impl->hasToken = false;
        }
        m_impl->watcher.Reset();
    }
}

#else

struct WinRtBleAdvWatcher::Impl {};

WinRtBleAdvWatcher::WinRtBleAdvWatcher(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<WinRtBleAdvPacket>("WinRtBleAdvPacket");
}

WinRtBleAdvWatcher::~WinRtBleAdvWatcher() = default;
bool WinRtBleAdvWatcher::isSupported() const { return false; }
bool WinRtBleAdvWatcher::start(QString *) { return false; }
void WinRtBleAdvWatcher::stop() {}
void WinRtBleAdvWatcher::flushCoalescedPackets() {}

#endif
