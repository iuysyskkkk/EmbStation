#include "WinRtBlePairingManager.h"

#include <QMetaObject>
#include <QPointer>
#include <QRegularExpression>
#include <QVariantMap>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#if defined(Q_OS_WIN) && defined(_MSC_VER)

#include <qt_windows.h>
#include <roapi.h>
#include <wrl.h>
#include <wrl/event.h>
#include <windows.devices.bluetooth.h>
#include <windows.devices.enumeration.h>
#include <windows.foundation.collections.h>

using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;
using namespace ABI::Windows::Devices::Bluetooth;
using namespace ABI::Windows::Devices::Enumeration;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Foundation::Collections;

#endif

struct WinRtBlePairingManager::SharedState {
    std::mutex promptMutex;
    std::condition_variable promptCv;
    std::atomic<int> nextRequestId{ 1 };
    bool shuttingDown = false;
    bool promptActive = false;
    int activeRequestId = 0;
    bool promptAnswered = false;
    bool promptAccepted = false;
    QString promptPin;
};

bool WinRtBlePairingManager::parseBleMac(const QString &address, quint64 *outAddr)
{
    QString cleaned = address.trimmed().toUpper();
    cleaned.remove(QLatin1Char(':'));
    cleaned.remove(QLatin1Char('-'));
    cleaned.remove(QLatin1Char(' '));
    if (cleaned.size() != 12)
        return false;
    bool ok = false;
    const quint64 value = cleaned.toULongLong(&ok, 16);
    if (!ok)
        return false;
    if (outAddr)
        *outAddr = value;
    return true;
}

QString WinRtBlePairingManager::extractMacFromWinRtDeviceId(const QString &deviceId)
{
    // Windows BLE DeviceInformation Id format:
    // "BluetoothLE#BluetoothLE<adapterMac>-<remoteMac>"
    static const QRegularExpression kMacRe(
        QStringLiteral("([0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5})"));
    QRegularExpressionMatchIterator it = kMacRe.globalMatch(deviceId);
    QString lastMac;
    while (it.hasNext())
        lastMac = it.next().captured(1).toUpper();
    return lastMac;
}

QString WinRtBlePairingManager::normalizeProtectionLevelName(const QString &level)
{
    const QString norm = level.trimmed().toLower();
    if (norm == QStringLiteral("none"))
        return QStringLiteral("None");
    if (norm == QStringLiteral("encryption") || norm == QStringLiteral("justworks") || norm == QStringLiteral("just works"))
        return QStringLiteral("Encryption");
    if (norm == QStringLiteral("encryptionandauthentication")
        || norm == QStringLiteral("mitm")
        || norm == QStringLiteral("encryption + mitm")
        || norm == QStringLiteral("authenticated")) {
        return QStringLiteral("EncryptionAndAuthentication");
    }
    return QStringLiteral("Default");
}

WinRtBlePairingManager::WinRtBlePairingManager(QObject *parent)
    : QObject(parent)
    , m_state(std::make_shared<SharedState>())
{
}

WinRtBlePairingManager::~WinRtBlePairingManager()
{
    {
        std::lock_guard<std::mutex> lock(m_state->promptMutex);
        m_state->shuttingDown = true;
        m_state->promptAnswered = true;
        m_state->promptAccepted = false;
    }
    m_state->promptCv.notify_all();
}

void WinRtBlePairingManager::respondToPairingPrompt(int requestId, bool accept, const QString &pin)
{
    {
        std::lock_guard<std::mutex> lock(m_state->promptMutex);
        if (!m_state->promptActive || (requestId > 0 && requestId != m_state->activeRequestId))
            return;
        m_state->promptAccepted = accept;
        m_state->promptPin = pin.trimmed();
        m_state->promptAnswered = true;
    }
    m_state->promptCv.notify_all();
}

void WinRtBlePairingManager::cancelPendingPrompt()
{
    {
        std::lock_guard<std::mutex> lock(m_state->promptMutex);
        if (!m_state->promptActive)
            return;
        m_state->promptAccepted = false;
        m_state->promptPin.clear();
        m_state->promptAnswered = true;
    }
    m_state->promptCv.notify_all();
}

#if defined(Q_OS_WIN) && defined(_MSC_VER)

namespace {

struct ScopedWinEvent {
    HANDLE handle = nullptr;
    ScopedWinEvent() : handle(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~ScopedWinEvent() { if (handle) CloseHandle(handle); }
    ScopedWinEvent(const ScopedWinEvent &) = delete;
    ScopedWinEvent &operator=(const ScopedWinEvent &) = delete;
};

struct ScopedRoMta {
    bool initialized = false;
    ScopedRoMta() {
        const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
        initialized = (hr == S_OK || hr == S_FALSE);
    }
    ~ScopedRoMta() {
        if (initialized)
            RoUninitialize();
    }
};

struct SharedPairingWaitState {
    HANDLE event = nullptr;
    std::atomic<AsyncStatus> status{ AsyncStatus::Started };

    SharedPairingWaitState()
        : event(CreateEventW(nullptr, TRUE, FALSE, nullptr))
    {}
    ~SharedPairingWaitState()
    {
        if (event) {
            CloseHandle(event);
            event = nullptr;
        }
    }
};

template <typename TResult, typename TOut>
bool awaitAsyncOp(IAsyncOperation<TResult> *op,
                  TOut *outResult,
                  DWORD timeoutMs,
                  HRESULT *outHr = nullptr)
{
    if (!op)
        return false;
    auto state = std::make_shared<SharedPairingWaitState>();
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

QString protectionLevelToText(DevicePairingProtectionLevel level)
{
    switch (level) {
    case DevicePairingProtectionLevel_None:
        return QStringLiteral("None");
    case DevicePairingProtectionLevel_Encryption:
        return QStringLiteral("Encryption");
    case DevicePairingProtectionLevel_EncryptionAndAuthentication:
        return QStringLiteral("Encryption + MITM");
    case DevicePairingProtectionLevel_Default:
    default:
        return QStringLiteral("Default");
    }
}

DevicePairingProtectionLevel textToProtectionLevel(const QString &level)
{
    const QString norm = WinRtBlePairingManager::normalizeProtectionLevelName(level);
    if (norm == QStringLiteral("None"))
        return DevicePairingProtectionLevel_None;
    if (norm == QStringLiteral("Encryption"))
        return DevicePairingProtectionLevel_Encryption;
    if (norm == QStringLiteral("EncryptionAndAuthentication"))
        return DevicePairingProtectionLevel_EncryptionAndAuthentication;
    return DevicePairingProtectionLevel_Default;
}

QString pairingResultStatusToText(DevicePairingResultStatus status)
{
    switch (status) {
    case DevicePairingResultStatus_Paired:                      return QStringLiteral("Paired");
    case DevicePairingResultStatus_NotReadyToPair:              return QStringLiteral("NotReadyToPair");
    case DevicePairingResultStatus_NotPaired:                   return QStringLiteral("NotPaired");
    case DevicePairingResultStatus_AlreadyPaired:               return QStringLiteral("AlreadyPaired");
    case DevicePairingResultStatus_ConnectionRejected:          return QStringLiteral("ConnectionRejected");
    case DevicePairingResultStatus_TooManyConnections:          return QStringLiteral("TooManyConnections");
    case DevicePairingResultStatus_HardwareFailure:             return QStringLiteral("HardwareFailure");
    case DevicePairingResultStatus_AuthenticationTimeout:       return QStringLiteral("AuthenticationTimeout");
    case DevicePairingResultStatus_AuthenticationNotAllowed:    return QStringLiteral("AuthenticationNotAllowed");
    case DevicePairingResultStatus_AuthenticationFailure:       return QStringLiteral("AuthenticationFailure");
    case DevicePairingResultStatus_NoSupportedProfiles:         return QStringLiteral("NoSupportedProfiles");
    case DevicePairingResultStatus_ProtectionLevelCouldNotBeMet:return QStringLiteral("ProtectionLevelCouldNotBeMet");
    case DevicePairingResultStatus_AccessDenied:                return QStringLiteral("AccessDenied");
    case DevicePairingResultStatus_InvalidCeremonyData:         return QStringLiteral("InvalidCeremonyData");
    case DevicePairingResultStatus_PairingCanceled:             return QStringLiteral("PairingCanceled");
    case DevicePairingResultStatus_OperationAlreadyInProgress:  return QStringLiteral("OperationAlreadyInProgress");
    case DevicePairingResultStatus_RequiredHandlerNotRegistered:return QStringLiteral("RequiredHandlerNotRegistered");
    case DevicePairingResultStatus_RejectedByHandler:           return QStringLiteral("RejectedByHandler");
    case DevicePairingResultStatus_RemoteDeviceHasAssociation:  return QStringLiteral("RemoteDeviceHasAssociation");
    case DevicePairingResultStatus_Failed:
    default:                                                    return QStringLiteral("Failed");
    }
}

QString unpairingResultStatusToText(DeviceUnpairingResultStatus status)
{
    switch (status) {
    case DeviceUnpairingResultStatus_Unpaired:                   return QStringLiteral("Unpaired");
    case DeviceUnpairingResultStatus_AlreadyUnpaired:            return QStringLiteral("AlreadyUnpaired");
    case DeviceUnpairingResultStatus_OperationAlreadyInProgress: return QStringLiteral("OperationAlreadyInProgress");
    case DeviceUnpairingResultStatus_AccessDenied:               return QStringLiteral("AccessDenied");
    case DeviceUnpairingResultStatus_Failed:
    default:                                                     return QStringLiteral("Failed");
    }
}

QString pairingKindToText(DevicePairingKinds kind)
{
    switch (kind) {
    case DevicePairingKinds_ConfirmOnly:               return QStringLiteral("ConfirmOnly");
    case DevicePairingKinds_DisplayPin:                return QStringLiteral("DisplayPin");
    case DevicePairingKinds_ProvidePin:                return QStringLiteral("ProvidePin");
    case DevicePairingKinds_ConfirmPinMatch:           return QStringLiteral("ConfirmPinMatch");
    case DevicePairingKinds_ProvidePasswordCredential: return QStringLiteral("ProvidePasswordCredential");
    default:                                           return QStringLiteral("Unknown");
    }
}

ComPtr<IBluetoothLEDevice> openBleDeviceWinRt(quint64 mac, const QString &addressType, QString *errorOut)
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
                HRESULT hr = S_OK;
                awaitAsyncOp(op.Get(), device.GetAddressOf(), 12000, &hr);
            }
        }
    }

    if (!device) {
        ComPtr<IBluetoothLEDeviceStatics> statics;
        HRESULT hr = RoGetActivationFactory(bleClass.Get(), IID_PPV_ARGS(&statics));
        if (FAILED(hr) || !statics) {
            if (errorOut)
                *errorOut = QStringLiteral("WinRT RoGetActivationFactory(BluetoothLEDevice) failed: 0x%1")
                                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return nullptr;
        }
        ComPtr<IAsyncOperation<BluetoothLEDevice *>> op;
        hr = statics->FromBluetoothAddressAsync(mac, &op);
        if (FAILED(hr) || !op) {
            if (errorOut)
                *errorOut = QStringLiteral("WinRT FromBluetoothAddressAsync failed: 0x%1")
                                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return nullptr;
        }
        if (!awaitAsyncOp(op.Get(), device.GetAddressOf(), 12000, &hr) || !device) {
            if (errorOut)
                *errorOut = QStringLiteral("Could not open BLE device handle (0x%1). Ensure device is advertising or connected.")
                                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return nullptr;
        }
    }

    return device;
}

ComPtr<IDeviceInformationPairing> getDevicePairing(IBluetoothLEDevice *device, QString *errorOut)
{
    if (!device)
        return nullptr;
    ComPtr<IBluetoothLEDevice2> dev2;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dev2))) || !dev2) {
        if (errorOut) *errorOut = QStringLiteral("WinRT IBluetoothLEDevice2 unavailable");
        return nullptr;
    }
    ComPtr<IDeviceInformation> devInfo;
    if (FAILED(dev2->get_DeviceInformation(&devInfo)) || !devInfo) {
        if (errorOut) *errorOut = QStringLiteral("WinRT DeviceInformation unavailable");
        return nullptr;
    }
    ComPtr<IDeviceInformation2> devInfo2;
    if (FAILED(devInfo.As(&devInfo2)) || !devInfo2) {
        if (errorOut) *errorOut = QStringLiteral("WinRT IDeviceInformation2 unavailable");
        return nullptr;
    }
    ComPtr<IDeviceInformationPairing> pairing;
    if (FAILED(devInfo2->get_Pairing(&pairing)) || !pairing) {
        if (errorOut) *errorOut = QStringLiteral("WinRT DeviceInformation.Pairing unavailable");
        return nullptr;
    }
    return pairing;
}

void readPairingSnapshot(IDeviceInformationPairing *pairing,
                         bool *outPaired,
                         bool *outCanPair,
                         QString *outProtection)
{
    boolean paired = FALSE;
    boolean canPair = FALSE;
    DevicePairingProtectionLevel level = DevicePairingProtectionLevel_None;
    if (pairing) {
        pairing->get_IsPaired(&paired);
        pairing->get_CanPair(&canPair);
        ComPtr<IDeviceInformationPairing2> pairing2;
        if (SUCCEEDED(pairing->QueryInterface(IID_PPV_ARGS(&pairing2))) && pairing2)
            pairing2->get_ProtectionLevel(&level);
    }
    if (outPaired) *outPaired = (paired != FALSE);
    if (outCanPair) *outCanPair = (canPair != FALSE);
    if (outProtection) *outProtection = paired ? protectionLevelToText(level) : QStringLiteral("None");
}

} // namespace

bool WinRtBlePairingManager::isSupported() const
{
    return true;
}

void WinRtBlePairingManager::refreshBondedAddressesAsync()
{
    QPointer<WinRtBlePairingManager> guard(this);
    std::thread([guard]() {
        ScopedRoMta mta;
        QStringList bondedMacs;
        QVariantList bondedList;

        HStringReference bleClass(RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEDevice);
        ComPtr<IBluetoothLEDeviceStatics2> bleStatics2;
        if (SUCCEEDED(RoGetActivationFactory(bleClass.Get(), IID_PPV_ARGS(&bleStatics2))) && bleStatics2) {
            HString aqsSelector;
            if (SUCCEEDED(bleStatics2->GetDeviceSelectorFromPairingState(TRUE, aqsSelector.GetAddressOf()))
                && aqsSelector.IsValid()) {
                HStringReference devInfoClass(RuntimeClass_Windows_Devices_Enumeration_DeviceInformation);
                ComPtr<IDeviceInformationStatics> devStatics;
                if (SUCCEEDED(RoGetActivationFactory(devInfoClass.Get(), IID_PPV_ARGS(&devStatics))) && devStatics) {
                    ComPtr<IAsyncOperation<DeviceInformationCollection *>> op;
                    if (SUCCEEDED(devStatics->FindAllAsyncAqsFilter(aqsSelector.Get(), &op)) && op) {
                        ComPtr<IVectorView<DeviceInformation *>> collection;
                        if (awaitAsyncOp(op.Get(), collection.GetAddressOf(), 8000) && collection) {
                            unsigned int count = 0;
                            collection->get_Size(&count);
                            for (unsigned int i = 0; i < count; ++i) {
                                ComPtr<IDeviceInformation> info;
                                if (SUCCEEDED(collection->GetAt(i, &info)) && info) {
                                    HString idStr;
                                    QString deviceId;
                                    if (SUCCEEDED(info->get_Id(idStr.GetAddressOf())) && idStr.IsValid()) {
                                        unsigned int len = 0;
                                        const wchar_t *raw = idStr.GetRawBuffer(&len);
                                        deviceId = QString::fromWCharArray(raw, static_cast<int>(len));
                                    }
                                    const QString mac = extractMacFromWinRtDeviceId(deviceId);
                                    if (mac.isEmpty() || bondedMacs.contains(mac))
                                        continue;

                                    QString devName;
                                    HString nameStr;
                                    if (SUCCEEDED(info->get_Name(nameStr.GetAddressOf())) && nameStr.IsValid()) {
                                        unsigned int len = 0;
                                        const wchar_t *raw = nameStr.GetRawBuffer(&len);
                                        devName = QString::fromWCharArray(raw, static_cast<int>(len)).trimmed();
                                    }
                                    if (devName.isEmpty())
                                        devName = QStringLiteral("N/A");

                                    QString prot = QStringLiteral("Default");
                                    ComPtr<IDeviceInformation2> info2;
                                    if (SUCCEEDED(info.As(&info2)) && info2) {
                                        ComPtr<IDeviceInformationPairing> pairing;
                                        if (SUCCEEDED(info2->get_Pairing(&pairing)) && pairing) {
                                            bool pairedFlag = false;
                                            bool canPairFlag = false;
                                            readPairingSnapshot(pairing.Get(), &pairedFlag, &canPairFlag, &prot);
                                        }
                                    }

                                    bondedMacs.push_back(mac);
                                    QVariantMap entry;
                                    entry.insert(QStringLiteral("name"), devName);
                                    entry.insert(QStringLiteral("address"), mac);
                                    entry.insert(QStringLiteral("deviceId"), deviceId);
                                    entry.insert(QStringLiteral("protectionLevel"), prot);
                                    entry.insert(QStringLiteral("bonded"), true);
                                    bondedList.push_back(entry);
                                }
                            }
                        }
                    }
                }
            }
        }

        std::sort(bondedList.begin(), bondedList.end(), [](const QVariant &a, const QVariant &b) {
            const QVariantMap ma = a.toMap();
            const QVariantMap mb = b.toMap();
            const QString na = ma.value(QStringLiteral("name")).toString();
            const QString nb = mb.value(QStringLiteral("name")).toString();
            const bool aUnnamed = (na.isEmpty() || na == QStringLiteral("N/A"));
            const bool bUnnamed = (nb.isEmpty() || nb == QStringLiteral("N/A"));
            if (aUnnamed != bUnnamed)
                return !aUnnamed;
            const int cmp = na.compare(nb, Qt::CaseInsensitive);
            if (cmp != 0)
                return cmp < 0;
            return ma.value(QStringLiteral("address")).toString() < mb.value(QStringLiteral("address")).toString();
        });

        if (guard) {
            QMetaObject::invokeMethod(guard, [guard, bondedMacs, bondedList]() {
                if (guard) {
                    emit guard->bondedAddressesUpdated(bondedMacs);
                    emit guard->bondedDevicesUpdated(bondedList);
                }
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void WinRtBlePairingManager::queryPairingStatus(const QString &address, const QString &addressType)
{
    quint64 mac = 0;
    if (!parseBleMac(address, &mac))
        return;

    const QString normAddr = address.trimmed().toUpper();
    QPointer<WinRtBlePairingManager> guard(this);
    std::thread([guard, mac, normAddr, addressType]() {
        ScopedRoMta mta;
        QString err;
        ComPtr<IBluetoothLEDevice> device = openBleDeviceWinRt(mac, addressType, &err);
        if (!device)
            return;
        ComPtr<IDeviceInformationPairing> pairing = getDevicePairing(device.Get(), &err);
        if (!pairing)
            return;

        bool paired = false;
        bool canPair = false;
        QString prot;
        readPairingSnapshot(pairing.Get(), &paired, &canPair, &prot);

        if (guard) {
            QMetaObject::invokeMethod(guard, [guard, normAddr, paired, canPair, prot]() {
                if (guard)
                    emit guard->pairingStatusChanged(normAddr, paired, canPair, prot);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void WinRtBlePairingManager::pairDevice(const QString &address,
                                        const QString &addressType,
                                        const QString &protectionLevel,
                                        bool autoAcceptJustWorks)
{
    quint64 mac = 0;
    const QString normAddr = address.trimmed().toUpper();
    if (!parseBleMac(normAddr, &mac)) {
        emit pairingCompleted(normAddr, false, QStringLiteral("InvalidAddress"), QStringLiteral("None"),
                              QStringLiteral("Invalid BLE MAC address: %1").arg(address));
        return;
    }

    const DevicePairingProtectionLevel minLevel = textToProtectionLevel(protectionLevel);
    const QString levelLabel = protectionLevelToText(minLevel);
    emit pairingBusyChanged(normAddr, true, QStringLiteral("Bonding"));
    emit pairingLog(QStringLiteral("Bond"), QStringLiteral("RUNNING"),
                    QStringLiteral("Requesting SMP bond for %1 (level=%2)").arg(normAddr, levelLabel));

    QPointer<WinRtBlePairingManager> guard(this);
    auto shared = m_state;

    std::thread([guard, shared, mac, normAddr, addressType, minLevel, autoAcceptJustWorks]() {
        ScopedRoMta mta;

        auto postLog = [guard](const QString &op, const QString &st, const QString &msg) {
            if (!guard) return;
            QMetaObject::invokeMethod(guard, [guard, op, st, msg]() {
                if (guard) emit guard->pairingLog(op, st, msg);
            }, Qt::QueuedConnection);
        };

        auto finishError = [guard, normAddr](const QString &status, const QString &msg) {
            if (!guard) return;
            QMetaObject::invokeMethod(guard, [guard, normAddr, status, msg]() {
                if (!guard) return;
                emit guard->pairingBusyChanged(normAddr, false, QString());
                emit guard->pairingCompleted(normAddr, false, status, QStringLiteral("None"), msg);
            }, Qt::QueuedConnection);
        };

        QString err;
        ComPtr<IBluetoothLEDevice> device = openBleDeviceWinRt(mac, addressType, &err);
        if (!device) {
            finishError(QStringLiteral("DeviceUnavailable"), err);
            return;
        }
        ComPtr<IDeviceInformationPairing> pairing = getDevicePairing(device.Get(), &err);
        if (!pairing) {
            finishError(QStringLiteral("PairingUnavailable"), err);
            return;
        }

        bool alreadyPaired = false;
        bool canPair = false;
        QString existingProt;
        readPairingSnapshot(pairing.Get(), &alreadyPaired, &canPair, &existingProt);
        if (alreadyPaired) {
            if (guard) {
                QMetaObject::invokeMethod(guard, [guard, normAddr, canPair, existingProt]() {
                    if (!guard) return;
                    emit guard->pairingStatusChanged(normAddr, true, canPair, existingProt);
                    emit guard->pairingBusyChanged(normAddr, false, QString());
                    emit guard->pairingCompleted(normAddr, true, QStringLiteral("AlreadyPaired"), existingProt,
                                                 QStringLiteral("Device is already bonded (%1)").arg(existingProt));
                }, Qt::QueuedConnection);
            }
            return;
        }

        ComPtr<IDeviceInformationPairing2> pairing2;
        if (FAILED(pairing.As(&pairing2)) || !pairing2) {
            finishError(QStringLiteral("CustomPairingUnsupported"),
                        QStringLiteral("WinRT IDeviceInformationPairing2 is unavailable on this OS"));
            return;
        }

        ComPtr<IDeviceInformationCustomPairing> custom;
        if (FAILED(pairing2->get_Custom(&custom)) || !custom) {
            finishError(QStringLiteral("CustomPairingUnavailable"),
                        QStringLiteral("WinRT CustomPairing object unavailable"));
            return;
        }

        auto handler = Callback<Implements<RuntimeClassFlags<ClassicCom>,
                                           ITypedEventHandler<DeviceInformationCustomPairing *, DevicePairingRequestedEventArgs *>,
                                           FtmBase>>(
            [guard, shared, normAddr, autoAcceptJustWorks, postLog](
                IDeviceInformationCustomPairing *,
                IDevicePairingRequestedEventArgs *args) -> HRESULT {
                if (!args)
                    return S_OK;

                DevicePairingKinds kind = DevicePairingKinds_None;
                args->get_PairingKind(&kind);
                const QString kindText = pairingKindToText(kind);

                QString pinStr;
                HString rawPin;
                if (SUCCEEDED(args->get_Pin(rawPin.GetAddressOf())) && rawPin.IsValid()) {
                    unsigned int len = 0;
                    const wchar_t *buf = rawPin.GetRawBuffer(&len);
                    pinStr = QString::fromWCharArray(buf, static_cast<int>(len));
                }

                // Just Works (ConfirmOnly) with auto-accept enabled -> zero-click nRF Connect experience
                if (kind == DevicePairingKinds_ConfirmOnly && autoAcceptJustWorks) {
                    postLog(QStringLiteral("SMP"), QStringLiteral("INFO"),
                            QStringLiteral("PairingRequested: Just Works (ConfirmOnly) — accepted"));
                    args->Accept();
                    return S_OK;
                }

                // DisplayPin -> display PIN to user in dialog and accept immediately so peripheral receives keyboard entry
                if (kind == DevicePairingKinds_DisplayPin) {
                    postLog(QStringLiteral("SMP"), QStringLiteral("INFO"),
                            QStringLiteral("PairingRequested: DisplayPin (%1) — enter on peripheral").arg(pinStr));
                    const int reqId = shared->nextRequestId.fetch_add(1);
                    if (guard) {
                        QMetaObject::invokeMethod(guard, [guard, reqId, normAddr, kindText, pinStr]() {
                            if (guard)
                                emit guard->pairingPromptRequested(reqId, normAddr, kindText, pinStr);
                        }, Qt::QueuedConnection);
                    }
                    args->Accept();
                    return S_OK;
                }

                // Interactive ceremony (ProvidePin, ConfirmPinMatch, or manual ConfirmOnly):
                // hold WinRT deferral while prompting user in Qt GUI thread.
                ComPtr<IDeferral> deferral;
                args->GetDeferral(&deferral);

                const int reqId = shared->nextRequestId.fetch_add(1);
                {
                    std::lock_guard<std::mutex> lock(shared->promptMutex);
                    shared->promptActive = true;
                    shared->activeRequestId = reqId;
                    shared->promptAnswered = false;
                    shared->promptAccepted = false;
                    shared->promptPin.clear();
                }

                postLog(QStringLiteral("SMP"), QStringLiteral("RUNNING"),
                        pinStr.isEmpty()
                            ? QStringLiteral("PairingRequested: %1 — waiting for user input").arg(kindText)
                            : QStringLiteral("PairingRequested: %1 (PIN %2) — waiting for user confirmation").arg(kindText, pinStr));

                if (guard) {
                    QMetaObject::invokeMethod(guard, [guard, reqId, normAddr, kindText, pinStr]() {
                        if (guard)
                            emit guard->pairingPromptRequested(reqId, normAddr, kindText, pinStr);
                    }, Qt::QueuedConnection);
                }

                bool accepted = false;
                QString userPin;
                {
                    std::unique_lock<std::mutex> lock(shared->promptMutex);
                    shared->promptCv.wait_for(lock, std::chrono::seconds(60), [&shared]() {
                        return shared->promptAnswered || shared->shuttingDown;
                    });
                    accepted = shared->promptAnswered && shared->promptAccepted && !shared->shuttingDown;
                    userPin = shared->promptPin;
                    shared->promptActive = false;
                    shared->activeRequestId = 0;
                }

                if (accepted) {
                    if (kind == DevicePairingKinds_ProvidePin) {
                        const std::wstring wPin = userPin.toStdWString();
                        HStringReference hPin(wPin.c_str(), static_cast<UINT32>(wPin.size()));
                        args->AcceptWithPin(hPin.Get());
                        postLog(QStringLiteral("SMP"), QStringLiteral("INFO"),
                                QStringLiteral("Submitted passkey to Windows BLE stack"));
                    } else {
                        args->Accept();
                        postLog(QStringLiteral("SMP"), QStringLiteral("INFO"),
                                QStringLiteral("User confirmed pairing (%1)").arg(kindText));
                    }
                } else {
                    postLog(QStringLiteral("SMP"), QStringLiteral("ERROR"),
                            QStringLiteral("Pairing prompt cancelled or timed out"));
                }

                if (deferral)
                    deferral->Complete();
                return S_OK;
            });

        EventRegistrationToken token{};
        HRESULT hr = custom->add_PairingRequested(handler.Get(), &token);
        if (FAILED(hr)) {
            finishError(QStringLiteral("HandlerError"),
                        QStringLiteral("Failed to register WinRT PairingRequested handler (0x%1)")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
            return;
        }

        const auto supportedKinds = static_cast<DevicePairingKinds>(
            DevicePairingKinds_ConfirmOnly
            | DevicePairingKinds_DisplayPin
            | DevicePairingKinds_ProvidePin
            | DevicePairingKinds_ConfirmPinMatch);

        ComPtr<IAsyncOperation<DevicePairingResult *>> pairOp;
        hr = custom->PairWithProtectionLevelAsync(supportedKinds, minLevel, &pairOp);
        if (FAILED(hr) || !pairOp) {
            custom->remove_PairingRequested(token);
            finishError(QStringLiteral("StartFailed"),
                        QStringLiteral("PairWithProtectionLevelAsync failed to start (0x%1)")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
            return;
        }

        ComPtr<IDevicePairingResult> pairRes;
        const bool awaited = awaitAsyncOp(pairOp.Get(), pairRes.GetAddressOf(), 70000, &hr);
        custom->remove_PairingRequested(token);

        if (!awaited || !pairRes) {
            finishError(QStringLiteral("Timeout"),
                        QStringLiteral("Pairing operation timed out or failed (0x%1)")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
            return;
        }

        DevicePairingResultStatus resStatus = DevicePairingResultStatus_Failed;
        DevicePairingProtectionLevel usedLevel = DevicePairingProtectionLevel_None;
        pairRes->get_Status(&resStatus);
        pairRes->get_ProtectionLevelUsed(&usedLevel);

        const QString statusText = pairingResultStatusToText(resStatus);
        const bool ok = (resStatus == DevicePairingResultStatus_Paired
                         || resStatus == DevicePairingResultStatus_AlreadyPaired);

        bool finalPaired = ok;
        bool finalCanPair = !ok;
        QString finalProt = ok ? protectionLevelToText(usedLevel) : QStringLiteral("None");
        readPairingSnapshot(pairing.Get(), &finalPaired, &finalCanPair, &finalProt);
        if (ok && finalProt == QStringLiteral("None") && usedLevel != DevicePairingProtectionLevel_None)
            finalProt = protectionLevelToText(usedLevel);

        const QString detailMsg = ok
            ? QStringLiteral("Bonded %1 (%2 · %3)").arg(normAddr, statusText, finalProt)
            : QStringLiteral("Bond failed for %1: %2").arg(normAddr, statusText);

        if (guard) {
            QMetaObject::invokeMethod(guard, [guard, normAddr, finalPaired, finalCanPair, finalProt, ok, statusText, detailMsg]() {
                if (!guard) return;
                emit guard->pairingStatusChanged(normAddr, finalPaired, finalCanPair, finalProt);
                emit guard->pairingBusyChanged(normAddr, false, QString());
                emit guard->pairingCompleted(normAddr, ok, statusText, finalProt, detailMsg);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void WinRtBlePairingManager::unpairDevice(const QString &address, const QString &addressType)
{
    quint64 mac = 0;
    const QString normAddr = address.trimmed().toUpper();
    if (!parseBleMac(normAddr, &mac)) {
        emit unpairingCompleted(normAddr, false, QStringLiteral("InvalidAddress"),
                                QStringLiteral("Invalid BLE MAC address: %1").arg(address));
        return;
    }

    emit pairingBusyChanged(normAddr, true, QStringLiteral("Unbonding"));
    emit pairingLog(QStringLiteral("Unbond"), QStringLiteral("RUNNING"),
                    QStringLiteral("Removing Windows BLE bond for %1...").arg(normAddr));

    QPointer<WinRtBlePairingManager> guard(this);
    std::thread([guard, mac, normAddr, addressType]() {
        ScopedRoMta mta;

        auto finishError = [guard, normAddr](const QString &status, const QString &msg) {
            if (!guard) return;
            QMetaObject::invokeMethod(guard, [guard, normAddr, status, msg]() {
                if (!guard) return;
                emit guard->pairingBusyChanged(normAddr, false, QString());
                emit guard->unpairingCompleted(normAddr, false, status, msg);
            }, Qt::QueuedConnection);
        };

        QString err;
        ComPtr<IBluetoothLEDevice> device = openBleDeviceWinRt(mac, addressType, &err);
        if (!device) {
            finishError(QStringLiteral("DeviceUnavailable"), err);
            return;
        }
        ComPtr<IDeviceInformationPairing> pairing = getDevicePairing(device.Get(), &err);
        if (!pairing) {
            finishError(QStringLiteral("PairingUnavailable"), err);
            return;
        }
        ComPtr<IDeviceInformationPairing2> pairing2;
        if (FAILED(pairing.As(&pairing2)) || !pairing2) {
            finishError(QStringLiteral("UnpairUnsupported"),
                        QStringLiteral("WinRT IDeviceInformationPairing2::UnpairAsync unavailable"));
            return;
        }

        ComPtr<IAsyncOperation<DeviceUnpairingResult *>> op;
        HRESULT hr = pairing2->UnpairAsync(&op);
        if (FAILED(hr) || !op) {
            finishError(QStringLiteral("StartFailed"),
                        QStringLiteral("UnpairAsync failed to start (0x%1)")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
            return;
        }

        ComPtr<IDeviceUnpairingResult> res;
        if (!awaitAsyncOp(op.Get(), res.GetAddressOf(), 15000, &hr) || !res) {
            finishError(QStringLiteral("Timeout"),
                        QStringLiteral("Unpair operation timed out or failed (0x%1)")
                            .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0')));
            return;
        }

        DeviceUnpairingResultStatus status = DeviceUnpairingResultStatus_Failed;
        res->get_Status(&status);
        const QString statusText = unpairingResultStatusToText(status);
        const bool ok = (status == DeviceUnpairingResultStatus_Unpaired
                         || status == DeviceUnpairingResultStatus_AlreadyUnpaired);

        bool finalPaired = !ok;
        bool finalCanPair = true;
        QString finalProt = QStringLiteral("None");
        readPairingSnapshot(pairing.Get(), &finalPaired, &finalCanPair, &finalProt);

        const QString msg = ok
            ? QStringLiteral("Bond deleted for %1 (%2)").arg(normAddr, statusText)
            : QStringLiteral("Delete bond failed for %1: %2").arg(normAddr, statusText);

        if (guard) {
            QMetaObject::invokeMethod(guard, [guard, normAddr, finalPaired, finalCanPair, finalProt, ok, statusText, msg]() {
                if (!guard) return;
                emit guard->pairingStatusChanged(normAddr, finalPaired, finalCanPair, finalProt);
                emit guard->pairingBusyChanged(normAddr, false, QString());
                emit guard->unpairingCompleted(normAddr, ok, statusText, msg);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

#else

bool WinRtBlePairingManager::isSupported() const { return false; }

void WinRtBlePairingManager::refreshBondedAddressesAsync() {}

void WinRtBlePairingManager::queryPairingStatus(const QString &, const QString &) {}

void WinRtBlePairingManager::pairDevice(const QString &address, const QString &, const QString &, bool)
{
    emit pairingCompleted(address, false, QStringLiteral("Unsupported"), QStringLiteral("None"),
                          QStringLiteral("BLE pairing is only supported on Windows MSVC (WinRT) builds."));
}

void WinRtBlePairingManager::unpairDevice(const QString &address, const QString &)
{
    emit unpairingCompleted(address, false, QStringLiteral("Unsupported"),
                            QStringLiteral("BLE unpairing is only supported on Windows MSVC (WinRT) builds."));
}

#endif
