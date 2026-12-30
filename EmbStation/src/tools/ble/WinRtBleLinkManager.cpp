#include "WinRtBleLinkManager.h"
#include "WinRtBlePairingManager.h"

#include <QMetaObject>
#include <QPointer>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#if defined(Q_OS_WIN) && defined(_MSC_VER)

#include <qt_windows.h>
#include <roapi.h>
#include <wrl.h>
#include <wrl/event.h>
#include <windows.devices.bluetooth.h>
#include <windows.devices.bluetooth.genericattributeprofile.h>
#include <windows.foundation.h>
#include <windows.foundation.collections.h>

using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;
using namespace ABI::Windows::Devices::Bluetooth;
using namespace ABI::Windows::Devices::Bluetooth::GenericAttributeProfile;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Foundation::Collections;

#endif

QString WinRtBleLinkManager::normalizePresetName(const QString &preset)
{
    const QString norm = preset.trimmed().toLower();
    if (norm == QStringLiteral("throughput")
        || norm == QStringLiteral("throughputoptimized")
        || norm == QStringLiteral("throughput_optimized")
        || norm == QStringLiteral("fast")
        || norm == QStringLiteral("high")) {
        return QStringLiteral("Throughput");
    }
    if (norm == QStringLiteral("balanced") || norm == QStringLiteral("normal")) {
        return QStringLiteral("Balanced");
    }
    if (norm == QStringLiteral("power")
        || norm == QStringLiteral("poweroptimized")
        || norm == QStringLiteral("power_optimized")
        || norm == QStringLiteral("lowpower")
        || norm == QStringLiteral("low")) {
        return QStringLiteral("Power");
    }
    return QStringLiteral("Default");
}

double WinRtBleLinkManager::rawIntervalToMs(quint16 rawUnits)
{
    return static_cast<double>(rawUnits) * 1.25;
}

int WinRtBleLinkManager::rawTimeoutToMs(quint16 rawUnits)
{
    return static_cast<int>(rawUnits) * 10;
}

QString WinRtBleLinkManager::formatPhyLabel(bool phy1m, bool phy2m, bool coded)
{
    if (phy2m)
        return QStringLiteral("2M");
    if (phy1m)
        return QStringLiteral("1M");
    if (coded)
        return QStringLiteral("Coded");
    return QStringLiteral("Unknown");
}

QString WinRtBleLinkManager::formatCompactPhy(const QString &txPhy, const QString &rxPhy)
{
    const bool hasTx = !txPhy.isEmpty() && txPhy != QStringLiteral("Unknown");
    const bool hasRx = !rxPhy.isEmpty() && rxPhy != QStringLiteral("Unknown");
    if (!hasTx && !hasRx)
        return QString();
    if (hasTx && hasRx) {
        if (txPhy == rxPhy)
            return txPhy;
        return QStringLiteral("%1/%2").arg(txPhy, rxPhy);
    }
    return hasTx ? txPhy : rxPhy;
}

#if defined(Q_OS_WIN) && defined(_MSC_VER)

namespace {

struct ScopedLinkEvent {
    HANDLE handle = nullptr;
    ScopedLinkEvent() : handle(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~ScopedLinkEvent() { if (handle) CloseHandle(handle); }
    ScopedLinkEvent(const ScopedLinkEvent &) = delete;
    ScopedLinkEvent &operator=(const ScopedLinkEvent &) = delete;
};

struct ScopedLinkRoMta {
    bool needsUninit = false;
    bool initialized = false;
    ScopedLinkRoMta()
    {
        const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
        if (hr == S_OK || hr == S_FALSE) {
            needsUninit = true;
            initialized = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            // Thread is already COM/WinRT initialized (e.g. Qt GUI STA thread):
            // WinRT activation calls work directly, and we must NOT call RoUninitialize().
            initialized = true;
        }
    }
    ~ScopedLinkRoMta()
    {
        if (needsUninit)
            RoUninitialize();
    }
};

struct SharedLinkWaitState {
    HANDLE event = nullptr;
    std::atomic<AsyncStatus> status{ AsyncStatus::Started };

    SharedLinkWaitState()
        : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
    {}
    ~SharedLinkWaitState()
    {
        if (event) {
            CloseHandle(event);
            event = nullptr;
        }
    }
};

template <typename TResult, typename TOut>
bool awaitLinkAsyncOp(IAsyncOperation<TResult> *op,
                      TOut *outResult,
                      DWORD timeoutMs,
                      HRESULT *outHr = nullptr)
{
    if (!op)
        return false;
    auto state = std::make_shared<SharedLinkWaitState>();
    if (!state->event)
        return false;

    auto cb = Callback<Implements<RuntimeClassFlags<ClassicCom>,
                                  IAsyncOperationCompletedHandler<TResult>,
                                  FtmBase>>(
        [state](IAsyncOperation<TResult> *, AsyncStatus status) -> HRESULT {
            state->status.store(status);
            SetEvent(state->event);
            return S_OK;
        });

    HRESULT hr = op->put_Completed(cb.Get());
    if (FAILED(hr)) {
        if (outHr) *outHr = hr;
        return false;
    }

    const DWORD waitRes = WaitForSingleObject(state->event, timeoutMs);
    if (waitRes != WAIT_OBJECT_0) {
        ComPtr<IAsyncInfo> asyncInfo;
        if (SUCCEEDED(op->QueryInterface(IID_PPV_ARGS(&asyncInfo))) && asyncInfo)
            asyncInfo->Cancel();
        if (outHr) *outHr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        return false;
    }

    if (state->status.load() != AsyncStatus::Completed) {
        ComPtr<IAsyncInfo> asyncInfo;
        HRESULT errHr = E_FAIL;
        if (SUCCEEDED(op->QueryInterface(IID_PPV_ARGS(&asyncInfo))) && asyncInfo)
            asyncInfo->get_ErrorCode(&errHr);
        if (outHr) *outHr = errHr;
        return false;
    }

    hr = op->GetResults(outResult);
    if (outHr) *outHr = hr;
    return SUCCEEDED(hr);
}

void closeWinRtObject(IInspectable *obj)
{
    if (!obj)
        return;
    ComPtr<IClosable> closable;
    if (SUCCEEDED(obj->QueryInterface(IID_PPV_ARGS(&closable))) && closable)
        closable->Close();
}

ComPtr<IBluetoothLEDevice> openBleDeviceForLink(quint64 mac, const QString &addressType)
{
    HStringReference bleClass(RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEDevice);
    ComPtr<IBluetoothLEDevice> device;

    const bool hasExplicitType =
        addressType.compare(QStringLiteral("Public"), Qt::CaseInsensitive) == 0
        || addressType.compare(QStringLiteral("Random"), Qt::CaseInsensitive) == 0;

    if (hasExplicitType) {
        ComPtr<IBluetoothLEDeviceStatics2> statics2;
        if (SUCCEEDED(RoGetActivationFactory(bleClass.Get(), IID_PPV_ARGS(&statics2))) && statics2) {
            const BluetoothAddressType btType =
                addressType.compare(QStringLiteral("Public"), Qt::CaseInsensitive) == 0
                    ? BluetoothAddressType_Public
                    : BluetoothAddressType_Random;
            ComPtr<IAsyncOperation<BluetoothLEDevice *>> op;
            if (SUCCEEDED(statics2->FromBluetoothAddressWithBluetoothAddressTypeAsync(mac, btType, &op)) && op) {
                awaitLinkAsyncOp(op.Get(), device.GetAddressOf(), 8000);
            }
        }
    }

    if (!device) {
        ComPtr<IBluetoothLEDeviceStatics> statics;
        if (SUCCEEDED(RoGetActivationFactory(bleClass.Get(), IID_PPV_ARGS(&statics))) && statics) {
            ComPtr<IAsyncOperation<BluetoothLEDevice *>> op;
            if (SUCCEEDED(statics->FromBluetoothAddressAsync(mac, &op)) && op) {
                awaitLinkAsyncOp(op.Get(), device.GetAddressOf(), 8000);
            }
        }
    }
    return device;
}

QString requestStatusToText(BluetoothLEPreferredConnectionParametersRequestStatus status)
{
    switch (status) {
    case BluetoothLEPreferredConnectionParametersRequestStatus_Success:
        return QStringLiteral("Success");
    case BluetoothLEPreferredConnectionParametersRequestStatus_DeviceNotAvailable:
        return QStringLiteral("DeviceNotAvailable");
    case BluetoothLEPreferredConnectionParametersRequestStatus_AccessDenied:
        return QStringLiteral("AccessDenied");
    case BluetoothLEPreferredConnectionParametersRequestStatus_Unspecified:
    default:
        return QStringLiteral("Unspecified");
    }
}

QVariantMap extractPreferredParamsMap(IBluetoothLEPreferredConnectionParameters *p)
{
    QVariantMap m;
    if (!p)
        return m;
    UINT16 minInt = 0, maxInt = 0, lat = 0, timeout = 0;
    p->get_MinConnectionInterval(&minInt);
    p->get_MaxConnectionInterval(&maxInt);
    p->get_ConnectionLatency(&lat);
    p->get_LinkTimeout(&timeout);
    const double minMs = WinRtBleLinkManager::rawIntervalToMs(minInt);
    const double maxMs = WinRtBleLinkManager::rawIntervalToMs(maxInt);
    const int timeoutMs = WinRtBleLinkManager::rawTimeoutToMs(timeout);
    m.insert(QStringLiteral("minIntervalRaw"), static_cast<int>(minInt));
    m.insert(QStringLiteral("maxIntervalRaw"), static_cast<int>(maxInt));
    m.insert(QStringLiteral("minIntervalMs"), minMs);
    m.insert(QStringLiteral("maxIntervalMs"), maxMs);
    m.insert(QStringLiteral("latency"), static_cast<int>(lat));
    m.insert(QStringLiteral("timeoutMs"), timeoutMs);
    m.insert(QStringLiteral("summary"),
             QStringLiteral("%1–%2 ms · Lat %3 · TO %4 ms")
                 .arg(minMs, 0, 'f', 2)
                 .arg(maxMs, 0, 'f', 2)
                 .arg(lat)
                 .arg(timeoutMs));
    return m;
}

bool readConnectionParams(IBluetoothLEDevice6 *dev6,
                          quint16 *outRawInterval,
                          quint16 *outLatency,
                          quint16 *outRawTimeout)
{
    if (!dev6)
        return false;
    ComPtr<IBluetoothLEConnectionParameters> params;
    if (FAILED(dev6->GetConnectionParameters(&params)) || !params)
        return false;
    UINT16 interval = 0, latency = 0, timeout = 0;
    if (FAILED(params->get_ConnectionInterval(&interval)))
        return false;
    params->get_ConnectionLatency(&latency);
    params->get_LinkTimeout(&timeout);
    if (outRawInterval) *outRawInterval = interval;
    if (outLatency)     *outLatency = latency;
    if (outRawTimeout)  *outRawTimeout = timeout;
    return true;
}

bool readConnectionPhy(IBluetoothLEDevice6 *dev6, QString *outTx, QString *outRx)
{
    if (!dev6)
        return false;
    ComPtr<IBluetoothLEConnectionPhy> phy;
    if (FAILED(dev6->GetConnectionPhy(&phy)) || !phy)
        return false;

    auto decodeInfo = [](IBluetoothLEConnectionPhyInfo *info) -> QString {
        if (!info)
            return QStringLiteral("Unknown");
        boolean is1m = FALSE, is2m = FALSE, isCoded = FALSE;
        info->get_IsUncoded1MPhy(&is1m);
        info->get_IsUncoded2MPhy(&is2m);
        info->get_IsCodedPhy(&isCoded);
        return WinRtBleLinkManager::formatPhyLabel(is1m != FALSE, is2m != FALSE, isCoded != FALSE);
    };

    ComPtr<IBluetoothLEConnectionPhyInfo> txInfo, rxInfo;
    phy->get_TransmitInfo(&txInfo);
    phy->get_ReceiveInfo(&rxInfo);
    if (outTx) *outTx = decodeInfo(txInfo.Get());
    if (outRx) *outRx = decodeInfo(rxInfo.Get());
    return true;
}

} // namespace

struct WinRtBleLinkManager::SharedState {
    std::mutex mutex;
    std::atomic<quint64> generation{ 0 };
    QString attachedAddress;
    ComPtr<IBluetoothLEDevice> device;
    ComPtr<IBluetoothLEDevice6> device6;
    ComPtr<IBluetoothLEPreferredConnectionParametersRequest> activeRequest;
    EventRegistrationToken paramsToken{ 0 };
    EventRegistrationToken phyToken{ 0 };
    bool hasParamsToken = false;
    bool hasPhyToken = false;
    bool supported = false;
    QVariantMap presetProfiles;
    QVariantMap adapterCaps;
};

WinRtBleLinkManager::WinRtBleLinkManager(QObject *parent)
    : QObject(parent)
    , m_state(std::make_shared<SharedState>())
{
    // Probe IBluetoothLEPreferredConnectionParametersStatics (UniversalApiContract v13.0+ / Win11+)
    ScopedLinkRoMta ro;
    if (!ro.initialized)
        return;

    HStringReference prefClass(RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEPreferredConnectionParameters);
    ComPtr<IBluetoothLEPreferredConnectionParametersStatics> statics;
    if (SUCCEEDED(RoGetActivationFactory(prefClass.Get(), IID_PPV_ARGS(&statics))) && statics) {
        m_state->supported = true;

        ComPtr<IBluetoothLEPreferredConnectionParameters> throughput, balanced, power;
        if (SUCCEEDED(statics->get_ThroughputOptimized(&throughput)) && throughput)
            m_state->presetProfiles.insert(QStringLiteral("Throughput"), extractPreferredParamsMap(throughput.Get()));
        if (SUCCEEDED(statics->get_Balanced(&balanced)) && balanced)
            m_state->presetProfiles.insert(QStringLiteral("Balanced"), extractPreferredParamsMap(balanced.Get()));
        if (SUCCEEDED(statics->get_PowerOptimized(&power)) && power)
            m_state->presetProfiles.insert(QStringLiteral("Power"), extractPreferredParamsMap(power.Get()));
    }

    // Query local Bluetooth adapter capabilities asynchronously (2M PHY, Coded PHY, LESC, ExtAdv)
    std::shared_ptr<SharedState> state = m_state;
    QPointer<WinRtBleLinkManager> self(this);
    std::thread([state, self]() {
        ScopedLinkRoMta workerRo;
        if (!workerRo.initialized)
            return;

        HStringReference adapterClass(RuntimeClass_Windows_Devices_Bluetooth_BluetoothAdapter);
        ComPtr<IBluetoothAdapterStatics> adapterStatics;
        if (FAILED(RoGetActivationFactory(adapterClass.Get(), IID_PPV_ARGS(&adapterStatics))) || !adapterStatics)
            return;

        ComPtr<IAsyncOperation<BluetoothAdapter *>> op;
        if (FAILED(adapterStatics->GetDefaultAsync(&op)) || !op)
            return;

        ComPtr<IBluetoothAdapter> adapter;
        if (!awaitLinkAsyncOp(op.Get(), adapter.GetAddressOf(), 4000) || !adapter)
            return;

        boolean lesc = FALSE, extAdv = FALSE, phy2m = FALSE, codedPhy = FALSE;
        ComPtr<IBluetoothAdapter2> adapter2;
        if (SUCCEEDED(adapter.As(&adapter2)) && adapter2)
            adapter2->get_AreLowEnergySecureConnectionsSupported(&lesc);

        ComPtr<IBluetoothAdapter3> adapter3;
        if (SUCCEEDED(adapter.As(&adapter3)) && adapter3)
            adapter3->get_IsExtendedAdvertisingSupported(&extAdv);

        ComPtr<IBluetoothAdapter4> adapter4;
        if (SUCCEEDED(adapter.As(&adapter4)) && adapter4) {
            adapter4->get_IsLowEnergyUncoded2MPhySupported(&phy2m);
            adapter4->get_IsLowEnergyCodedPhySupported(&codedPhy);
        }

        QStringList parts;
        parts << (phy2m ? QStringLiteral("2M ✓") : QStringLiteral("2M ✗"));
        parts << (codedPhy ? QStringLiteral("Coded ✓") : QStringLiteral("Coded ✗"));
        parts << (lesc ? QStringLiteral("LESC ✓") : QStringLiteral("LESC ✗"));
        if (extAdv)
            parts << QStringLiteral("ExtAdv ✓");

        QVariantMap caps;
        caps.insert(QStringLiteral("ready"), true);
        caps.insert(QStringLiteral("supports2mPhy"), phy2m != FALSE);
        caps.insert(QStringLiteral("supportsCodedPhy"), codedPhy != FALSE);
        caps.insert(QStringLiteral("supportsLesc"), lesc != FALSE);
        caps.insert(QStringLiteral("supportsExtAdv"), extAdv != FALSE);
        caps.insert(QStringLiteral("summary"), parts.join(QStringLiteral(" · ")));

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->adapterCaps = caps;
        }
        if (self) {
            QMetaObject::invokeMethod(self, [self, caps]() {
                if (self)
                    emit self->adapterCapabilitiesUpdated(caps);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

WinRtBleLinkManager::~WinRtBleLinkManager()
{
    detach();
}

bool WinRtBleLinkManager::isSupported() const
{
    return m_state && m_state->supported;
}

QVariantMap WinRtBleLinkManager::presetProfiles() const
{
    return m_state ? m_state->presetProfiles : QVariantMap();
}

QVariantMap WinRtBleLinkManager::adapterCapabilities() const
{
    if (!m_state)
        return {};
    std::lock_guard<std::mutex> lock(m_state->mutex);
    return m_state->adapterCaps;
}

void WinRtBleLinkManager::detach()
{
    if (!m_state)
        return;

    m_state->generation.fetch_add(1);

    ComPtr<IBluetoothLEPreferredConnectionParametersRequest> oldReq;
    ComPtr<IBluetoothLEDevice6> oldDev6;
    ComPtr<IBluetoothLEDevice> oldDev;
    EventRegistrationToken pTok{ 0 };
    EventRegistrationToken phyTok{ 0 };
    bool hasPTok = false;
    bool hasPhyTok = false;

    {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        m_state->attachedAddress.clear();
        oldReq.Swap(m_state->activeRequest);
        oldDev6.Swap(m_state->device6);
        oldDev.Swap(m_state->device);
        pTok = m_state->paramsToken;
        phyTok = m_state->phyToken;
        hasPTok = m_state->hasParamsToken;
        hasPhyTok = m_state->hasPhyToken;
        m_state->hasParamsToken = false;
        m_state->hasPhyToken = false;
    }

    if (oldDev6) {
        if (hasPTok)
            oldDev6->remove_ConnectionParametersChanged(pTok);
        if (hasPhyTok)
            oldDev6->remove_ConnectionPhyChanged(phyTok);
    }
    if (oldReq)
        closeWinRtObject(oldReq.Get());
    if (oldDev)
        closeWinRtObject(oldDev.Get());
}

void WinRtBleLinkManager::attach(const QString &address, const QString &addressType)
{
    if (!isSupported())
        return;

    detach();

    quint64 mac = 0;
    if (!WinRtBlePairingManager::parseBleMac(address, &mac))
        return;

    const QString normAddr = address.trimmed().toUpper();
    const quint64 gen = m_state->generation.fetch_add(1) + 1;
    std::shared_ptr<SharedState> state = m_state;
    QPointer<WinRtBleLinkManager> self(this);

    std::thread([state, self, normAddr, addressType, mac, gen]() {
        ScopedLinkRoMta ro;
        if (!ro.initialized || state->generation.load() != gen)
            return;

        ComPtr<IBluetoothLEDevice> dev = openBleDeviceForLink(mac, addressType);
        if (!dev || state->generation.load() != gen) {
            if (dev)
                closeWinRtObject(dev.Get());
            return;
        }

        ComPtr<IBluetoothLEDevice6> dev6;
        if (FAILED(dev.As(&dev6)) || !dev6) {
            closeWinRtObject(dev.Get());
            return;
        }

        auto paramsHandler = Callback<Implements<RuntimeClassFlags<ClassicCom>,
                                                 ITypedEventHandler<BluetoothLEDevice *, IInspectable *>,
                                                 FtmBase>>(
            [state, self, normAddr, gen](IBluetoothLEDevice *sender, IInspectable *) -> HRESULT {
                if (state->generation.load() != gen || !sender)
                    return S_OK;
                ComPtr<IBluetoothLEDevice6> d6;
                if (FAILED(sender->QueryInterface(IID_PPV_ARGS(&d6))) || !d6)
                    return S_OK;
                quint16 rawInt = 0, lat = 0, rawTo = 0;
                if (readConnectionParams(d6.Get(), &rawInt, &lat, &rawTo) && self) {
                    const double ms = WinRtBleLinkManager::rawIntervalToMs(rawInt);
                    const int toMs = WinRtBleLinkManager::rawTimeoutToMs(rawTo);
                    QMetaObject::invokeMethod(self, [self, normAddr, rawInt, ms, lat, toMs]() {
                        if (self)
                            emit self->linkParametersUpdated(normAddr, rawInt, ms, lat, toMs, true);
                    }, Qt::QueuedConnection);
                }
                return S_OK;
            });

        auto phyHandler = Callback<Implements<RuntimeClassFlags<ClassicCom>,
                                              ITypedEventHandler<BluetoothLEDevice *, IInspectable *>,
                                              FtmBase>>(
            [state, self, normAddr, gen](IBluetoothLEDevice *sender, IInspectable *) -> HRESULT {
                if (state->generation.load() != gen || !sender)
                    return S_OK;
                ComPtr<IBluetoothLEDevice6> d6;
                if (FAILED(sender->QueryInterface(IID_PPV_ARGS(&d6))) || !d6)
                    return S_OK;
                QString txPhy, rxPhy;
                if (readConnectionPhy(d6.Get(), &txPhy, &rxPhy) && self) {
                    QMetaObject::invokeMethod(self, [self, normAddr, txPhy, rxPhy]() {
                        if (self)
                            emit self->phyUpdated(normAddr, txPhy, rxPhy, true);
                    }, Qt::QueuedConnection);
                }
                return S_OK;
            });

        EventRegistrationToken pTok{ 0 }, phyTok{ 0 };
        const bool hasPTok = SUCCEEDED(dev6->add_ConnectionParametersChanged(paramsHandler.Get(), &pTok));
        const bool hasPhyTok = SUCCEEDED(dev6->add_ConnectionPhyChanged(phyHandler.Get(), &phyTok));

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->generation.load() != gen) {
                if (hasPTok)   dev6->remove_ConnectionParametersChanged(pTok);
                if (hasPhyTok) dev6->remove_ConnectionPhyChanged(phyTok);
                closeWinRtObject(dev.Get());
                return;
            }
            state->attachedAddress = normAddr;
            state->device = dev;
            state->device6 = dev6;
            state->paramsToken = pTok;
            state->phyToken = phyTok;
            state->hasParamsToken = hasPTok;
            state->hasPhyToken = hasPhyTok;
        }

        quint16 rawInt = 0, lat = 0, rawTo = 0;
        if (readConnectionParams(dev6.Get(), &rawInt, &lat, &rawTo) && self) {
            const double ms = WinRtBleLinkManager::rawIntervalToMs(rawInt);
            const int toMs = WinRtBleLinkManager::rawTimeoutToMs(rawTo);
            QMetaObject::invokeMethod(self, [self, normAddr, rawInt, ms, lat, toMs]() {
                if (self)
                    emit self->linkParametersUpdated(normAddr, rawInt, ms, lat, toMs, false);
            }, Qt::QueuedConnection);
        }

        QString txPhy, rxPhy;
        if (readConnectionPhy(dev6.Get(), &txPhy, &rxPhy) && self) {
            QMetaObject::invokeMethod(self, [self, normAddr, txPhy, rxPhy]() {
                if (self)
                    emit self->phyUpdated(normAddr, txPhy, rxPhy, false);
            }, Qt::QueuedConnection);
        }

        ComPtr<IBluetoothLEDevice5> dev5;
        if (SUCCEEDED(dev.As(&dev5)) && dev5 && self) {
            boolean wasLesc = FALSE;
            if (SUCCEEDED(dev5->get_WasSecureConnectionUsedForPairing(&wasLesc))) {
                const bool lesc = (wasLesc != FALSE);
                QMetaObject::invokeMethod(self, [self, normAddr, lesc]() {
                    if (self)
                        emit self->securityInfoUpdated(normAddr, lesc);
                }, Qt::QueuedConnection);
            }
        }
    }).detach();
}

void WinRtBleLinkManager::refresh()
{
    if (!isSupported() || !m_state)
        return;

    const quint64 gen = m_state->generation.load();
    std::shared_ptr<SharedState> state = m_state;
    QPointer<WinRtBleLinkManager> self(this);

    std::thread([state, self, gen]() {
        ScopedLinkRoMta ro;
        ComPtr<IBluetoothLEDevice> dev;
        ComPtr<IBluetoothLEDevice6> dev6;
        QString addr;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->generation.load() != gen || !state->device6)
                return;
            dev = state->device;
            dev6 = state->device6;
            addr = state->attachedAddress;
        }

        quint16 rawInt = 0, lat = 0, rawTo = 0;
        if (readConnectionParams(dev6.Get(), &rawInt, &lat, &rawTo) && self) {
            const double ms = WinRtBleLinkManager::rawIntervalToMs(rawInt);
            const int toMs = WinRtBleLinkManager::rawTimeoutToMs(rawTo);
            QMetaObject::invokeMethod(self, [self, addr, rawInt, ms, lat, toMs]() {
                if (self)
                    emit self->linkParametersUpdated(addr, rawInt, ms, lat, toMs, false);
            }, Qt::QueuedConnection);
        }

        QString txPhy, rxPhy;
        if (readConnectionPhy(dev6.Get(), &txPhy, &rxPhy) && self) {
            QMetaObject::invokeMethod(self, [self, addr, txPhy, rxPhy]() {
                if (self)
                    emit self->phyUpdated(addr, txPhy, rxPhy, false);
            }, Qt::QueuedConnection);
        }

        ComPtr<IBluetoothLEDevice5> dev5;
        if (dev && SUCCEEDED(dev.As(&dev5)) && dev5 && self) {
            boolean wasLesc = FALSE;
            if (SUCCEEDED(dev5->get_WasSecureConnectionUsedForPairing(&wasLesc))) {
                const bool lesc = (wasLesc != FALSE);
                QMetaObject::invokeMethod(self, [self, addr, lesc]() {
                    if (self)
                        emit self->securityInfoUpdated(addr, lesc);
                }, Qt::QueuedConnection);
            }
        }
    }).detach();
}

void WinRtBleLinkManager::refreshGattCache()
{
    if (!isSupported() || !m_state) {
        emit gattCacheRefreshed(QString(), false, 0,
                                QStringLiteral("Uncached GATT refresh requires Windows MSVC WinRT build"));
        return;
    }

    const quint64 gen = m_state->generation.load();
    std::shared_ptr<SharedState> state = m_state;
    QPointer<WinRtBleLinkManager> self(this);

    std::thread([state, self, gen]() {
        ScopedLinkRoMta ro;
        ComPtr<IBluetoothLEDevice> dev;
        QString addr;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->generation.load() != gen || !state->device) {
                if (self) {
                    QMetaObject::invokeMethod(self, [self]() {
                        if (self)
                            emit self->gattCacheRefreshed(QString(), false, 0,
                                                          QStringLiteral("Connect to a BLE peripheral before refreshing GATT cache"));
                    }, Qt::QueuedConnection);
                }
                return;
            }
            dev = state->device;
            addr = state->attachedAddress;
        }

        ComPtr<IBluetoothLEDevice3> dev3;
        if (FAILED(dev.As(&dev3)) || !dev3) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr]() {
                    if (self)
                        emit self->gattCacheRefreshed(addr, false, 0,
                                                      QStringLiteral("IBluetoothLEDevice3 is unavailable on this OS"));
                }, Qt::QueuedConnection);
            }
            return;
        }

        ComPtr<IAsyncOperation<GattDeviceServicesResult *>> op;
        HRESULT hr = dev3->GetGattServicesWithCacheModeAsync(BluetoothCacheMode_Uncached, &op);
        if (FAILED(hr) || !op) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr, hr]() {
                    if (self)
                        emit self->gattCacheRefreshed(addr, false, 0,
                                                      QStringLiteral("Uncached GATT query failed (0x%1)")
                                                          .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
                }, Qt::QueuedConnection);
            }
            return;
        }

        ComPtr<IGattDeviceServicesResult> res;
        if (!awaitLinkAsyncOp(op.Get(), res.GetAddressOf(), 12000, &hr) || !res) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr, hr]() {
                    if (self)
                        emit self->gattCacheRefreshed(addr, false, 0,
                                                      QStringLiteral("Uncached GATT query timed out or failed (0x%1)")
                                                          .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
                }, Qt::QueuedConnection);
            }
            return;
        }

        GattCommunicationStatus status = GattCommunicationStatus_Unreachable;
        res->get_Status(&status);
        int svcCount = 0;

        ComPtr<IVectorView<GattDeviceService *>> services;
        if (SUCCEEDED(res->get_Services(&services)) && services) {
            unsigned int n = 0;
            services->get_Size(&n);
            svcCount = static_cast<int>(n);
            // Explicitly close every temporary WinRT service handle so we never hold extra ACL refs
            for (unsigned int i = 0; i < n; ++i) {
                ComPtr<IGattDeviceService> svc;
                if (SUCCEEDED(services->GetAt(i, &svc)) && svc)
                    closeWinRtObject(svc.Get());
            }
        }

        const bool ok = (status == GattCommunicationStatus_Success);
        const QString msg = ok
            ? QStringLiteral("GATT cache refreshed uncached (%1 services); re-discovering table...").arg(svcCount)
            : QStringLiteral("GATT uncached refresh failed (status=%1)").arg(static_cast<int>(status));

        if (self) {
            QMetaObject::invokeMethod(self, [self, addr, ok, svcCount, msg]() {
                if (self)
                    emit self->gattCacheRefreshed(addr, ok, svcCount, msg);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void WinRtBleLinkManager::requestPreset(const QString &preset)
{
    const QString normPreset = normalizePresetName(preset);
    if (!isSupported() || !m_state) {
        emit presetRequestCompleted(QString(), false, normPreset,
                                    QStringLiteral("Unsupported"),
                                    QStringLiteral("WinRT BLE connection parameter API requires Windows 11 / 10 (v21H2+)"));
        return;
    }

    const quint64 gen = m_state->generation.load();
    std::shared_ptr<SharedState> state = m_state;
    QPointer<WinRtBleLinkManager> self(this);

    std::thread([state, self, normPreset, gen]() {
        ScopedLinkRoMta ro;
        ComPtr<IBluetoothLEDevice6> dev6;
        ComPtr<IBluetoothLEPreferredConnectionParametersRequest> oldReq;
        QString addr;

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->generation.load() != gen || !state->device6) {
                if (self) {
                    QMetaObject::invokeMethod(self, [self, normPreset]() {
                        if (self) {
                            emit self->presetRequestCompleted(
                                QString(), false, normPreset,
                                QStringLiteral("DeviceNotAvailable"),
                                QStringLiteral("BLE link handle is not attached yet; connect first"));
                        }
                    }, Qt::QueuedConnection);
                }
                return;
            }
            dev6 = state->device6;
            addr = state->attachedAddress;
            oldReq.Swap(state->activeRequest);
        }

        // Release any previous preference request first so Windows drops the old vote cleanly
        if (oldReq) {
            closeWinRtObject(oldReq.Get());
            oldReq.Reset();
        }

        if (normPreset == QStringLiteral("Default")) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr]() {
                    if (self) {
                        emit self->presetRequestCompleted(
                            addr, true, QStringLiteral("Default"),
                            QStringLiteral("Released"),
                            QStringLiteral("Released preferred interval request (OS default)"));
                    }
                }, Qt::QueuedConnection);
            }
            quint16 rawInt = 0, lat = 0, rawTo = 0;
            if (readConnectionParams(dev6.Get(), &rawInt, &lat, &rawTo) && self) {
                const double ms = WinRtBleLinkManager::rawIntervalToMs(rawInt);
                const int toMs = WinRtBleLinkManager::rawTimeoutToMs(rawTo);
                QMetaObject::invokeMethod(self, [self, addr, rawInt, ms, lat, toMs]() {
                    if (self)
                        emit self->linkParametersUpdated(addr, rawInt, ms, lat, toMs, false);
                }, Qt::QueuedConnection);
            }
            return;
        }

        HStringReference prefClass(RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEPreferredConnectionParameters);
        ComPtr<IBluetoothLEPreferredConnectionParametersStatics> statics;
        if (FAILED(RoGetActivationFactory(prefClass.Get(), IID_PPV_ARGS(&statics))) || !statics) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr, normPreset]() {
                    if (self) {
                        emit self->presetRequestCompleted(
                            addr, false, normPreset, QStringLiteral("Unsupported"),
                            QStringLiteral("Unable to activate BluetoothLEPreferredConnectionParameters"));
                    }
                }, Qt::QueuedConnection);
            }
            return;
        }

        ComPtr<IBluetoothLEPreferredConnectionParameters> prefParams;
        HRESULT hr = E_FAIL;
        if (normPreset == QStringLiteral("Throughput"))
            hr = statics->get_ThroughputOptimized(&prefParams);
        else if (normPreset == QStringLiteral("Balanced"))
            hr = statics->get_Balanced(&prefParams);
        else
            hr = statics->get_PowerOptimized(&prefParams);

        if (FAILED(hr) || !prefParams) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr, normPreset]() {
                    if (self) {
                        emit self->presetRequestCompleted(
                            addr, false, normPreset, QStringLiteral("Failed"),
                            QStringLiteral("Failed to obtain Windows connection parameter preset"));
                    }
                }, Qt::QueuedConnection);
            }
            return;
        }

        ComPtr<IBluetoothLEPreferredConnectionParametersRequest> req;
        hr = dev6->RequestPreferredConnectionParameters(prefParams.Get(), &req);
        if (FAILED(hr) || !req) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, addr, normPreset, hr]() {
                    if (self) {
                        emit self->presetRequestCompleted(
                            addr, false, normPreset, QStringLiteral("Failed"),
                            QStringLiteral("RequestPreferredConnectionParameters failed (0x%1)")
                                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
                    }
                }, Qt::QueuedConnection);
            }
            return;
        }

        BluetoothLEPreferredConnectionParametersRequestStatus reqStatus =
            BluetoothLEPreferredConnectionParametersRequestStatus_Unspecified;
        req->get_Status(&reqStatus);
        const QString statusText = requestStatusToText(reqStatus);
        const bool ok = (reqStatus == BluetoothLEPreferredConnectionParametersRequestStatus_Success);

        if (ok) {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->generation.load() == gen) {
                state->activeRequest = req;
            } else {
                closeWinRtObject(req.Get());
                return;
            }
        } else {
            closeWinRtObject(req.Get());
        }

        QString msg;
        if (ok) {
            msg = QStringLiteral("Requested %1 preset (accepted by Windows stack)").arg(normPreset);
        } else if (reqStatus == BluetoothLEPreferredConnectionParametersRequestStatus_AccessDenied) {
            msg = QStringLiteral("Preset %1 denied by OS/adapter (AccessDenied)").arg(normPreset);
        } else if (reqStatus == BluetoothLEPreferredConnectionParametersRequestStatus_DeviceNotAvailable) {
            msg = QStringLiteral("Preset %1 failed: device not connected/available").arg(normPreset);
        } else {
            msg = QStringLiteral("Preset %1 returned %2 (adapter or peripheral may ignore preference)")
                      .arg(normPreset, statusText);
        }

        if (self) {
            QMetaObject::invokeMethod(self, [self, addr, ok, normPreset, statusText, msg]() {
                if (self)
                    emit self->presetRequestCompleted(addr, ok, normPreset, statusText, msg);
            }, Qt::QueuedConnection);
        }

        // Snapshot current negotiated parameters immediately (ConnectionParametersChanged will also fire on LL update)
        quint16 rawInt = 0, lat = 0, rawTo = 0;
        if (readConnectionParams(dev6.Get(), &rawInt, &lat, &rawTo) && self) {
            const double ms = WinRtBleLinkManager::rawIntervalToMs(rawInt);
            const int toMs = WinRtBleLinkManager::rawTimeoutToMs(rawTo);
            QMetaObject::invokeMethod(self, [self, addr, rawInt, ms, lat, toMs]() {
                if (self)
                    emit self->linkParametersUpdated(addr, rawInt, ms, lat, toMs, false);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

#else

struct WinRtBleLinkManager::SharedState {
};

WinRtBleLinkManager::WinRtBleLinkManager(QObject *parent)
    : QObject(parent)
    , m_state(std::make_shared<SharedState>())
{
}

WinRtBleLinkManager::~WinRtBleLinkManager() = default;
bool WinRtBleLinkManager::isSupported() const { return false; }
QVariantMap WinRtBleLinkManager::presetProfiles() const { return {}; }
QVariantMap WinRtBleLinkManager::adapterCapabilities() const { return {}; }
void WinRtBleLinkManager::attach(const QString &, const QString &) {}
void WinRtBleLinkManager::detach() {}
void WinRtBleLinkManager::refresh() {}
void WinRtBleLinkManager::refreshGattCache()
{
    emit gattCacheRefreshed(QString(), false, 0,
                            QStringLiteral("Uncached GATT refresh requires Windows MSVC build"));
}

void WinRtBleLinkManager::requestPreset(const QString &preset)
{
    emit presetRequestCompleted(QString(), false, normalizePresetName(preset),
                                QStringLiteral("Unsupported"),
                                QStringLiteral("WinRT BLE connection parameters require Windows MSVC build"));
}

#endif
