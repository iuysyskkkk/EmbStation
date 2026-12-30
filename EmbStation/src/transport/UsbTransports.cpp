#include "UsbTransports.h"

#include <QLibrary>
#include <QMap>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cstring>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <setupapi.h>
#endif

namespace {
#ifdef Q_OS_WIN
struct WinHidAttributes {
    ULONG Size;
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
};

struct WinHidCaps {
    USHORT Usage;
    USHORT UsagePage;
    USHORT InputReportByteLength;
    USHORT OutputReportByteLength;
    USHORT FeatureReportByteLength;
    USHORT Reserved[17];
    USHORT NumberLinkCollectionNodes;
    USHORT NumberInputButtonCaps;
    USHORT NumberInputValueCaps;
    USHORT NumberInputDataIndices;
    USHORT NumberOutputButtonCaps;
    USHORT NumberOutputValueCaps;
    USHORT NumberOutputDataIndices;
    USHORT NumberFeatureButtonCaps;
    USHORT NumberFeatureValueCaps;
    USHORT NumberFeatureDataIndices;
};

constexpr LONG kHidpStatusSuccess = 0x00110000L;

using HidD_GetHidGuidFn         = void (WINAPI *)(GUID *);
using HidD_GetAttributesFn      = BOOLEAN (WINAPI *)(HANDLE, WinHidAttributes *);
using HidD_GetProductStringFn   = BOOLEAN (WINAPI *)(HANDLE, PVOID, ULONG);
using HidD_GetMfgStringFn       = BOOLEAN (WINAPI *)(HANDLE, PVOID, ULONG);
using HidD_GetPreparsedDataFn   = BOOLEAN (WINAPI *)(HANDLE, void **);
using HidD_FreePreparsedDataFn  = BOOLEAN (WINAPI *)(void *);
using HidP_GetCapsFn            = LONG (WINAPI *)(void *, WinHidCaps *);
using HidD_SetNumInputBuffersFn = BOOLEAN (WINAPI *)(HANDLE, ULONG);

struct HidApi {
    QLibrary lib{ QStringLiteral("hid") };
    HidD_GetHidGuidFn         getGuid = nullptr;
    HidD_GetAttributesFn      getAttributes = nullptr;
    HidD_GetProductStringFn   getProduct = nullptr;
    HidD_GetMfgStringFn       getMfg = nullptr;
    HidD_GetPreparsedDataFn   getPreparsed = nullptr;
    HidD_FreePreparsedDataFn  freePreparsed = nullptr;
    HidP_GetCapsFn            getCaps = nullptr;
    HidD_SetNumInputBuffersFn setNumBuffers = nullptr;
    bool loaded = false;

    HidApi()
    {
        if (!lib.load())
            return;
        getGuid       = reinterpret_cast<HidD_GetHidGuidFn>(lib.resolve("HidD_GetHidGuid"));
        getAttributes = reinterpret_cast<HidD_GetAttributesFn>(lib.resolve("HidD_GetAttributes"));
        getProduct    = reinterpret_cast<HidD_GetProductStringFn>(lib.resolve("HidD_GetProductString"));
        getMfg        = reinterpret_cast<HidD_GetMfgStringFn>(lib.resolve("HidD_GetManufacturerString"));
        getPreparsed  = reinterpret_cast<HidD_GetPreparsedDataFn>(lib.resolve("HidD_GetPreparsedData"));
        freePreparsed = reinterpret_cast<HidD_FreePreparsedDataFn>(lib.resolve("HidD_FreePreparsedData"));
        getCaps       = reinterpret_cast<HidP_GetCapsFn>(lib.resolve("HidP_GetCaps"));
        setNumBuffers = reinterpret_cast<HidD_SetNumInputBuffersFn>(lib.resolve("HidD_SetNumInputBuffers"));
        loaded = (getGuid && getAttributes && getPreparsed && freePreparsed && getCaps);
    }
};

HidApi &hidApi()
{
    static HidApi api;
    return api;
}

#pragma pack(push, 1)
struct WinUsbInterfaceDescriptor {
    UCHAR bLength;
    UCHAR bDescriptorType;
    UCHAR bInterfaceNumber;
    UCHAR bAlternateSetting;
    UCHAR bNumEndpoints;
    UCHAR bInterfaceClass;
    UCHAR bInterfaceSubClass;
    UCHAR bInterfaceProtocol;
    UCHAR iInterface;
};
#pragma pack(pop)

enum WinUsbdPipeType : int {
    WinUsbdPipeControl     = 0,
    WinUsbdPipeIsochronous = 1,
    WinUsbdPipeBulk        = 2,
    WinUsbdPipeInterrupt   = 3
};

struct WinUsbPipeInformation {
    int PipeType;
    UCHAR PipeId;
    USHORT MaximumPacketSize;
    UCHAR Interval;
};

constexpr ULONG kWinUsbPolicyShortPacketTerminate = 0x01;
constexpr ULONG kWinUsbPolicyAutoClearStall       = 0x02;
constexpr ULONG kWinUsbPolicyPipeTransferTimeout  = 0x03;

using WinUsb_InitializeFn             = BOOL (WINAPI *)(HANDLE, void **);
using WinUsb_FreeFn                   = BOOL (WINAPI *)(void *);
using WinUsb_GetAssociatedInterfaceFn = BOOL (WINAPI *)(void *, UCHAR, void **);
using WinUsb_QueryInterfaceSettingsFn = BOOL (WINAPI *)(void *, UCHAR, WinUsbInterfaceDescriptor *);
using WinUsb_QueryPipeFn              = BOOL (WINAPI *)(void *, UCHAR, UCHAR, WinUsbPipeInformation *);
using WinUsb_SetPipePolicyFn          = BOOL (WINAPI *)(void *, UCHAR, ULONG, ULONG, PVOID);
using WinUsb_ReadPipeFn               = BOOL (WINAPI *)(void *, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
using WinUsb_WritePipeFn              = BOOL (WINAPI *)(void *, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
using WinUsb_AbortPipeFn              = BOOL (WINAPI *)(void *, UCHAR);
using WinUsb_GetOverlappedResultFn    = BOOL (WINAPI *)(void *, LPOVERLAPPED, LPDWORD, BOOL);

struct WinUsbApi {
    QLibrary lib{ QStringLiteral("winusb") };
    WinUsb_InitializeFn             initialize = nullptr;
    WinUsb_FreeFn                   freeHandle = nullptr;
    WinUsb_GetAssociatedInterfaceFn getAssoc = nullptr;
    WinUsb_QueryInterfaceSettingsFn queryIface = nullptr;
    WinUsb_QueryPipeFn              queryPipe = nullptr;
    WinUsb_SetPipePolicyFn          setPolicy = nullptr;
    WinUsb_ReadPipeFn               readPipe = nullptr;
    WinUsb_WritePipeFn              writePipe = nullptr;
    WinUsb_AbortPipeFn              abortPipe = nullptr;
    WinUsb_GetOverlappedResultFn    getOverlapped = nullptr;
    bool loaded = false;

    WinUsbApi()
    {
        if (!lib.load())
            return;
        initialize    = reinterpret_cast<WinUsb_InitializeFn>(lib.resolve("WinUsb_Initialize"));
        freeHandle    = reinterpret_cast<WinUsb_FreeFn>(lib.resolve("WinUsb_Free"));
        getAssoc      = reinterpret_cast<WinUsb_GetAssociatedInterfaceFn>(lib.resolve("WinUsb_GetAssociatedInterface"));
        queryIface    = reinterpret_cast<WinUsb_QueryInterfaceSettingsFn>(lib.resolve("WinUsb_QueryInterfaceSettings"));
        queryPipe     = reinterpret_cast<WinUsb_QueryPipeFn>(lib.resolve("WinUsb_QueryPipe"));
        setPolicy     = reinterpret_cast<WinUsb_SetPipePolicyFn>(lib.resolve("WinUsb_SetPipePolicy"));
        readPipe      = reinterpret_cast<WinUsb_ReadPipeFn>(lib.resolve("WinUsb_ReadPipe"));
        writePipe     = reinterpret_cast<WinUsb_WritePipeFn>(lib.resolve("WinUsb_WritePipe"));
        abortPipe     = reinterpret_cast<WinUsb_AbortPipeFn>(lib.resolve("WinUsb_AbortPipe"));
        getOverlapped = reinterpret_cast<WinUsb_GetOverlappedResultFn>(lib.resolve("WinUsb_GetOverlappedResult"));
        loaded = (initialize && freeHandle && queryIface && queryPipe && readPipe && writePipe && abortPipe);
    }
};

WinUsbApi &winUsbApi()
{
    static WinUsbApi api;
    return api;
}

bool parseGuidString(const QString &text, GUID *out)
{
    if (!out)
        return false;
    QString s = text.trimmed();
    if (s.isEmpty())
        return false;
    if (!s.startsWith(QLatin1Char('{')))
        s.prepend(QLatin1Char('{'));
    if (!s.endsWith(QLatin1Char('}')))
        s.append(QLatin1Char('}'));
    const std::wstring ws = s.toStdWString();
    return SUCCEEDED(CLSIDFromString(ws.c_str(), out));
}

void parseVidPidFromText(const QString &text, quint16 *vidOut, quint16 *pidOut)
{
    static const QRegularExpression kVidRe(QStringLiteral("VID_([0-9A-Fa-f]{4})"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kPidRe(QStringLiteral("PID_([0-9A-Fa-f]{4})"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (vidOut) {
        const auto m = kVidRe.match(text);
        if (m.hasMatch())
            *vidOut = static_cast<quint16>(m.captured(1).toUInt(nullptr, 16));
    }
    if (pidOut) {
        const auto m = kPidRe.match(text);
        if (m.hasMatch())
            *pidOut = static_cast<quint16>(m.captured(1).toUInt(nullptr, 16));
    }
}

QString formatWin32Error(DWORD err)
{
    wchar_t *msgBuf = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);
    QString res;
    if (len > 0 && msgBuf) {
        res = QString::fromWCharArray(msgBuf, static_cast<int>(len)).trimmed();
        LocalFree(msgBuf);
    } else {
        res = QStringLiteral("Win32 error %1").arg(err);
    }
    return res;
}

QString readDevNodeStringProp(HDEVINFO devInfo, SP_DEVINFO_DATA *devData, DWORD prop)
{
    DWORD regType = 0;
    DWORD reqBytes = 0;
    SetupDiGetDeviceRegistryPropertyW(devInfo, devData, prop, &regType, nullptr, 0, &reqBytes);
    if (reqBytes < sizeof(wchar_t))
        return {};
    QVector<wchar_t> buf(static_cast<int>(reqBytes / sizeof(wchar_t)) + 2, 0);
    if (!SetupDiGetDeviceRegistryPropertyW(devInfo, devData, prop, &regType,
                                           reinterpret_cast<PBYTE>(buf.data()), reqBytes, nullptr)) {
        return {};
    }
    return QString::fromWCharArray(buf.constData()).trimmed();
}
#endif
} // namespace

// ════════════════════════════════════════════════════════════════════════
//  Native Windows USB HID Telemetry Source
// ════════════════════════════════════════════════════════════════════════

UsbHidTelemetrySource::UsbHidTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
}

UsbHidTelemetrySource::~UsbHidTelemetrySource()
{
    close();
}

QByteArray UsbHidTelemetrySource::buildOutputReportPacket(const QByteArray &chunk,
                                                          int outputReportLen,
                                                          quint8 reportId)
{
    const int pktLen = qMax(2, outputReportLen);
    QByteArray pkt(pktLen, '\0');
    pkt[0] = static_cast<char>(reportId);
    const int copyLen = qMin(chunk.size(), pktLen - 1);
    if (copyLen > 0)
        std::memcpy(pkt.data() + 1, chunk.constData(), static_cast<size_t>(copyLen));
    return pkt;
}

QByteArray UsbHidTelemetrySource::extractInputPayload(const QByteArray &rawReport, bool stripReportId)
{
    if (rawReport.isEmpty())
        return {};
    if (stripReportId && rawReport.size() > 1)
        return rawReport.mid(1);
    return rawReport;
}

QVector<UsbEndpointDeviceInfo> UsbHidTelemetrySource::enumerateDevices(bool includeSystemHid)
{
    QVector<UsbEndpointDeviceInfo> out;
#ifdef Q_OS_WIN
    HidApi &api = hidApi();
    if (!api.loaded)
        return out;

    GUID hidGuid{};
    api.getGuid(&hidGuid);

    HDEVINFO devInfo = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                            DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE)
        return out;

    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(devInfo, nullptr, &hidGuid, idx, &ifData); ++idx) {
        DWORD reqSize = 0;
        SetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, nullptr, 0, &reqSize, nullptr);
        if (reqSize < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
            continue;

        QByteArray detailBuf(static_cast<int>(reqSize), '\0');
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(detailBuf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

        if (!SetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, detail, reqSize, nullptr, nullptr))
            continue;

        const QString devPath = QString::fromWCharArray(detail->DevicePath);
        HANDLE h = CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            continue;

        WinHidAttributes attrs{};
        attrs.Size = sizeof(WinHidAttributes);
        const bool hasAttrs = api.getAttributes(h, &attrs) != 0;

        WinHidCaps caps{};
        void *preparsed = nullptr;
        bool hasCaps = false;
        if (api.getPreparsed(h, &preparsed) && preparsed) {
            if (api.getCaps(preparsed, &caps) == kHidpStatusSuccess)
                hasCaps = true;
            api.freePreparsed(preparsed);
        }

        const bool isStdMouseOrKbd = hasCaps && caps.UsagePage == 0x0001
                                     && (caps.Usage == 0x0002 || caps.Usage == 0x0006);
        if (isStdMouseOrKbd && !includeSystemHid) {
            CloseHandle(h);
            continue;
        }
        if (hasCaps && caps.InputReportByteLength == 0 && caps.OutputReportByteLength == 0) {
            CloseHandle(h);
            continue;
        }

        wchar_t prodBuf[256] = { 0 };
        QString prodName;
        if (api.getProduct && api.getProduct(h, prodBuf, sizeof(prodBuf)))
            prodName = QString::fromWCharArray(prodBuf).trimmed();
        if (prodName.isEmpty())
            prodName = QStringLiteral("HID Device");

        CloseHandle(h);

        UsbEndpointDeviceInfo info;
        info.path = devPath;
        info.vid = hasAttrs ? attrs.VendorID : 0;
        info.pid = hasAttrs ? attrs.ProductID : 0;
        info.usagePage = hasCaps ? caps.UsagePage : 0;
        info.usage = hasCaps ? caps.Usage : 0;
        info.inputReportLen = hasCaps ? static_cast<int>(caps.InputReportByteLength) : 65;
        info.outputReportLen = hasCaps ? static_cast<int>(caps.OutputReportByteLength) : 65;
        info.displayName = QStringLiteral("%1:%2 · %3 [UP:0x%4 IN:%5B]")
                               .arg(QString::number(info.vid, 16).rightJustified(4, QLatin1Char('0')).toUpper(),
                                    QString::number(info.pid, 16).rightJustified(4, QLatin1Char('0')).toUpper(),
                                    prodName,
                                    QString::number(info.usagePage, 16).rightJustified(4, QLatin1Char('0')).toUpper())
                               .arg(info.inputReportLen);
        out.push_back(info);
    }

    SetupDiDestroyDeviceInfoList(devInfo);

    std::stable_sort(out.begin(), out.end(), [](const UsbEndpointDeviceInfo &a, const UsbEndpointDeviceInfo &b) {
        const bool aVendor = (a.usagePage >= 0xFF00);
        const bool bVendor = (b.usagePage >= 0xFF00);
        if (aVendor != bVendor)
            return aVendor;
        return a.displayName < b.displayName;
    });
#else
    Q_UNUSED(includeSystemHid)
#endif
    return out;
}

QString UsbHidTelemetrySource::endpointSummary() const
{
    return m_displayLabel.isEmpty() ? QStringLiteral("USB HID") : m_displayLabel;
}

bool UsbHidTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();
#ifndef Q_OS_WIN
    Q_UNUSED(params)
    if (errorOut) *errorOut = QStringLiteral("Native USB HID is only supported on Windows");
    return false;
#else
    HidApi &api = hidApi();
    if (!api.loaded) {
        if (errorOut) *errorOut = QStringLiteral("Failed to load Windows hid.dll");
        return false;
    }

    m_devicePath = params.value(QStringLiteral("devicePath")).toString().trimmed();
    m_displayLabel = params.value(QStringLiteral("displayLabel")).toString().trimmed();
    m_stripReportId = params.value(QStringLiteral("stripReportId"), true).toBool();
    m_txReportId = static_cast<quint8>(qBound(0, params.value(QStringLiteral("txReportId"), 0).toInt(), 255));

    if (m_devicePath.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Please select a USB HID device");
        return false;
    }

    const std::wstring wpath = m_devicePath.toStdWString();
    HANDLE h = CreateFileW(wpath.c_str(), GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        h = CreateFileW(wpath.c_str(), GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                        OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    }
    if (h == INVALID_HANDLE_VALUE) {
        if (errorOut) *errorOut = QStringLiteral("Failed to open USB HID device: %1").arg(formatWin32Error(GetLastError()));
        return false;
    }

    if (api.setNumBuffers)
        api.setNumBuffers(h, 128);

    m_inputReportLen = 65;
    m_outputReportLen = 65;
    void *preparsed = nullptr;
    if (api.getPreparsed(h, &preparsed) && preparsed) {
        WinHidCaps caps{};
        if (api.getCaps(preparsed, &caps) == kHidpStatusSuccess) {
            if (caps.InputReportByteLength > 0)
                m_inputReportLen = static_cast<int>(caps.InputReportByteLength);
            m_outputReportLen = static_cast<int>(caps.OutputReportByteLength);
        }
        api.freePreparsed(preparsed);
    }

    HANDLE stopEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvt) {
        CloseHandle(h);
        if (errorOut) *errorOut = QStringLiteral("Failed to create stop event");
        return false;
    }

    m_handle = h;
    m_stopEvent = stopEvt;
    m_stop.store(false);
    m_connected.store(true);
    emit connectedChanged(true);

    m_worker = QThread::create([this]() { runReader(); });
    m_worker->start();
    return true;
#endif
}

void UsbHidTelemetrySource::close()
{
    m_stop.store(true);
#ifdef Q_OS_WIN
    if (m_stopEvent)
        SetEvent(static_cast<HANDLE>(m_stopEvent));
    if (m_handle)
        CancelIoEx(static_cast<HANDLE>(m_handle), nullptr);
#endif
    if (m_worker) {
        m_worker->wait(3000);
        delete m_worker;
        m_worker = nullptr;
    }
#ifdef Q_OS_WIN
    if (m_handle) {
        CloseHandle(static_cast<HANDLE>(m_handle));
        m_handle = nullptr;
    }
    if (m_stopEvent) {
        CloseHandle(static_cast<HANDLE>(m_stopEvent));
        m_stopEvent = nullptr;
    }
#endif
    if (m_connected.exchange(false))
        emit connectedChanged(false);
}

bool UsbHidTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
#ifndef Q_OS_WIN
    Q_UNUSED(data)
    if (errorOut) *errorOut = QStringLiteral("USB HID not supported on this OS");
    return false;
#else
    if (!m_connected.load() || !m_handle) {
        if (errorOut) *errorOut = QStringLiteral("USB HID device is not connected");
        return false;
    }
    if (m_outputReportLen <= 1) {
        if (errorOut) *errorOut = QStringLiteral("This HID interface does not support Output reports");
        return false;
    }

    QMutexLocker lk(&m_writeMutex);
    HANDLE h = static_cast<HANDLE>(m_handle);
    HANDLE writeEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!writeEvt) {
        if (errorOut) *errorOut = QStringLiteral("Failed to create HID write event");
        return false;
    }

    const int payloadChunk = qMax(1, m_outputReportLen - 1);
    int offset = 0;
    bool allOk = true;
    while (offset < data.size()) {
        const QByteArray pkt = buildOutputReportPacket(data.mid(offset, payloadChunk), m_outputReportLen, m_txReportId);
        ResetEvent(writeEvt);
        OVERLAPPED ov{};
        ov.hEvent = writeEvt;
        DWORD written = 0;
        const BOOL ok = WriteFile(h, pkt.constData(), static_cast<DWORD>(pkt.size()), &written, &ov);
        if (!ok) {
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                const DWORD w = WaitForSingleObject(writeEvt, 1000);
                if (w != WAIT_OBJECT_0 || !GetOverlappedResult(h, &ov, &written, FALSE)) {
                    CancelIoEx(h, &ov);
                    if (errorOut) *errorOut = QStringLiteral("USB HID write timed out or failed");
                    allOk = false;
                    break;
                }
            } else {
                if (errorOut) *errorOut = QStringLiteral("USB HID write failed: %1").arg(formatWin32Error(err));
                allOk = false;
                break;
            }
        }
        offset += payloadChunk;
    }

    CloseHandle(writeEvt);
    return allOk;
#endif
}

void UsbHidTelemetrySource::runReader()
{
#ifdef Q_OS_WIN
    HANDLE h = static_cast<HANDLE>(m_handle);
    HANDLE stopEvt = static_cast<HANDLE>(m_stopEvent);
    HANDLE readEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!readEvt)
        return;

    QByteArray buf(qMax(64, m_inputReportLen), '\0');
    QByteArray coalesced;
    coalesced.reserve(65536);
    ULONGLONG lastFlushMs = GetTickCount64();
    constexpr int kMaxCoalescedBytes = 2 * 1024 * 1024;
    HANDLE waitHandles[2] = { readEvt, stopEvt };

    auto flushCoalesced = [&]() {
        if (!coalesced.isEmpty()) {
            emit bytesReceived(coalesced);
            coalesced.clear();
            lastFlushMs = GetTickCount64();
        }
    };

    while (!m_stop.load()) {
        ResetEvent(readEvt);
        OVERLAPPED ov{};
        ov.hEvent = readEvt;
        DWORD bytesRead = 0;

        const BOOL ok = ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &bytesRead, &ov);
        if (!ok) {
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                const DWORD waitTimeout = coalesced.isEmpty() ? INFINITE : 16;
                const DWORD w = WaitForMultipleObjects(2, waitHandles, FALSE, waitTimeout);
                if (w == WAIT_TIMEOUT) {
                    flushCoalesced();
                    const DWORD w2 = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
                    if (w2 == WAIT_OBJECT_0 + 1 || m_stop.load()) {
                        CancelIoEx(h, &ov);
                        DWORD dummy = 0;
                        GetOverlappedResult(h, &ov, &dummy, TRUE);
                        break;
                    }
                    if (w2 != WAIT_OBJECT_0)
                        continue;
                } else if (w == WAIT_OBJECT_0 + 1 || m_stop.load()) {
                    CancelIoEx(h, &ov);
                    DWORD dummy = 0;
                    GetOverlappedResult(h, &ov, &dummy, TRUE);
                    break;
                } else if (w != WAIT_OBJECT_0) {
                    continue;
                }
                if (!GetOverlappedResult(h, &ov, &bytesRead, FALSE)) {
                    const DWORD ovErr = GetLastError();
                    if (!m_stop.load() && ovErr != ERROR_OPERATION_ABORTED) {
                        emit errorOccurred(QStringLiteral("USB HID disconnected: %1").arg(formatWin32Error(ovErr)));
                        break;
                    }
                    break;
                }
            } else {
                if (!m_stop.load() && err != ERROR_OPERATION_ABORTED)
                    emit errorOccurred(QStringLiteral("USB HID read error: %1").arg(formatWin32Error(err)));
                break;
            }
        }

        if (bytesRead > 0) {
            const QByteArray payload = extractInputPayload(
                QByteArray(buf.constData(), static_cast<int>(bytesRead)),
                m_stripReportId);
            if (!payload.isEmpty()) {
                if (coalesced.size() + payload.size() > kMaxCoalescedBytes)
                    coalesced.remove(0, qMin(coalesced.size(), (coalesced.size() + payload.size()) - kMaxCoalescedBytes));
                coalesced.append(payload);
                const ULONGLONG nowMs = GetTickCount64();
                if (coalesced.size() >= 16384 || (nowMs - lastFlushMs) >= 16)
                    flushCoalesced();
            }
        }
    }
    flushCoalesced();

    CloseHandle(readEvt);
    if (m_connected.exchange(false))
        emit connectedChanged(false);
#endif
}

// ════════════════════════════════════════════════════════════════════════
//  Native Windows USB Bulk (WinUSB) Telemetry Source
// ════════════════════════════════════════════════════════════════════════

WinUsbTelemetrySource::WinUsbTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
}

WinUsbTelemetrySource::~WinUsbTelemetrySource()
{
    close();
}

QVector<UsbEndpointDeviceInfo> WinUsbTelemetrySource::enumerateDevices(const QString &extraGuidText)
{
    QVector<UsbEndpointDeviceInfo> out;
#ifdef Q_OS_WIN
    if (!winUsbApi().loaded)
        return out;

    QSet<QString> guidStrings;
    QMap<QString, QString> descByVidPid;

    HDEVINFO usbSet = SetupDiGetClassDevsW(nullptr, L"USB", nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (usbSet != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA devData{};
        devData.cbSize = sizeof(SP_DEVINFO_DATA);
        for (DWORD idx = 0; SetupDiEnumDeviceInfo(usbSet, idx, &devData); ++idx) {
            const QString service = readDevNodeStringProp(usbSet, &devData, SPDRP_SERVICE);
            if (service.compare(QStringLiteral("WINUSB"), Qt::CaseInsensitive) != 0)
                continue;

            QString desc = readDevNodeStringProp(usbSet, &devData, SPDRP_FRIENDLYNAME);
            if (desc.isEmpty())
                desc = readDevNodeStringProp(usbSet, &devData, SPDRP_DEVICEDESC);
            const QString hwId = readDevNodeStringProp(usbSet, &devData, SPDRP_HARDWAREID);
            quint16 vid = 0, pid = 0;
            parseVidPidFromText(hwId, &vid, &pid);
            if (vid != 0 || pid != 0) {
                const QString key = QStringLiteral("%1:%2")
                                        .arg(vid, 4, 16, QLatin1Char('0'))
                                        .arg(pid, 4, 16, QLatin1Char('0')).toUpper();
                if (!desc.isEmpty())
                    descByVidPid.insert(key, desc);
            }

            HKEY hKey = SetupDiOpenDevRegKey(usbSet, &devData, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            if (hKey != INVALID_HANDLE_VALUE) {
                auto readGuidReg = [&](const wchar_t *valName) {
                    DWORD type = 0;
                    DWORD bytes = 0;
                    if (RegQueryValueExW(hKey, valName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS || bytes < 4)
                        return;
                    QVector<wchar_t> buf(static_cast<int>(bytes / sizeof(wchar_t)) + 2, 0);
                    if (RegQueryValueExW(hKey, valName, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &bytes) != ERROR_SUCCESS)
                        return;
                    if (type == REG_MULTI_SZ) {
                        const wchar_t *p = buf.constData();
                        while (*p) {
                            const QString g = QString::fromWCharArray(p).trimmed();
                            if (!g.isEmpty())
                                guidStrings.insert(g.toUpper());
                            p += wcslen(p) + 1;
                        }
                    } else if (type == REG_SZ) {
                        const QString g = QString::fromWCharArray(buf.constData()).trimmed();
                        if (!g.isEmpty())
                            guidStrings.insert(g.toUpper());
                    }
                };
                readGuidReg(L"DeviceInterfaceGUIDs");
                readGuidReg(L"DeviceInterfaceGUID");
                RegCloseKey(hKey);
            }
        }
        SetupDiDestroyDeviceInfoList(usbSet);
    }

    if (!extraGuidText.trimmed().isEmpty())
        guidStrings.insert(extraGuidText.trimmed().toUpper());

    QSet<QString> seenPaths;
    for (const QString &gStr : guidStrings) {
        GUID guid{};
        if (!parseGuidString(gStr, &guid))
            continue;

        HDEVINFO ifSet = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                              DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (ifSet == INVALID_HANDLE_VALUE)
            continue;

        SP_DEVICE_INTERFACE_DATA ifData{};
        ifData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);
        for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(ifSet, nullptr, &guid, idx, &ifData); ++idx) {
            DWORD reqSize = 0;
            SetupDiGetDeviceInterfaceDetailW(ifSet, &ifData, nullptr, 0, &reqSize, nullptr);
            if (reqSize < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
                continue;

            QByteArray detailBuf(static_cast<int>(reqSize), '\0');
            auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(detailBuf.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

            SP_DEVINFO_DATA devData{};
            devData.cbSize = sizeof(SP_DEVINFO_DATA);
            if (!SetupDiGetDeviceInterfaceDetailW(ifSet, &ifData, detail, reqSize, nullptr, &devData))
                continue;

            const QString devPath = QString::fromWCharArray(detail->DevicePath);
            if (seenPaths.contains(devPath.toLower()))
                continue;
            seenPaths.insert(devPath.toLower());

            quint16 vid = 0, pid = 0;
            parseVidPidFromText(devPath, &vid, &pid);
            const QString vpKey = QStringLiteral("%1:%2")
                                      .arg(QString::number(vid, 16).rightJustified(4, QLatin1Char('0')).toUpper(),
                                           QString::number(pid, 16).rightJustified(4, QLatin1Char('0')).toUpper());

            QString desc = readDevNodeStringProp(ifSet, &devData, SPDRP_FRIENDLYNAME);
            if (desc.isEmpty())
                desc = readDevNodeStringProp(ifSet, &devData, SPDRP_DEVICEDESC);
            if (desc.isEmpty())
                desc = descByVidPid.value(vpKey, QStringLiteral("WinUSB Device"));

            UsbEndpointDeviceInfo info;
            info.path = devPath;
            info.vid = vid;
            info.pid = pid;
            info.interfaceGuid = gStr;
            info.displayName = QStringLiteral("%1 · %2 (WinUSB)").arg(vpKey, desc);
            out.push_back(info);
        }
        SetupDiDestroyDeviceInfoList(ifSet);
    }
#else
    Q_UNUSED(extraGuidText)
#endif
    return out;
}

QString WinUsbTelemetrySource::endpointSummary() const
{
    if (m_displayLabel.isEmpty())
        return QStringLiteral("WinUSB Bulk");
    return QStringLiteral("%1 [IN:0x%2 OUT:0x%3]")
        .arg(m_displayLabel)
        .arg(QString::number(m_inPipeId, 16).rightJustified(2, QLatin1Char('0')).toUpper())
        .arg(QString::number(m_outPipeId, 16).rightJustified(2, QLatin1Char('0')).toUpper());
}

bool WinUsbTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    close();
#ifndef Q_OS_WIN
    Q_UNUSED(params)
    if (errorOut) *errorOut = QStringLiteral("WinUSB Bulk is only supported on Windows");
    return false;
#else
    WinUsbApi &api = winUsbApi();
    if (!api.loaded) {
        if (errorOut) *errorOut = QStringLiteral("Failed to load Windows winusb.dll");
        return false;
    }

    m_devicePath = params.value(QStringLiteral("devicePath")).toString().trimmed();
    m_displayLabel = params.value(QStringLiteral("displayLabel")).toString().trimmed();
    m_interfaceIndex = qBound(0, params.value(QStringLiteral("interfaceIndex"), 0).toInt(), 15);
    const quint8 reqInEp = static_cast<quint8>(params.value(QStringLiteral("inEndpoint"), 0).toUInt());
    const quint8 reqOutEp = static_cast<quint8>(params.value(QStringLiteral("outEndpoint"), 0).toUInt());

    if (m_devicePath.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Please select a WinUSB Bulk device (bind device to WinUSB driver via WCID or Zadig)");
        return false;
    }

    const std::wstring wpath = m_devicePath.toStdWString();
    HANDLE hDev = CreateFileW(wpath.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (hDev == INVALID_HANDLE_VALUE) {
        if (errorOut) *errorOut = QStringLiteral("Failed to open WinUSB device: %1").arg(formatWin32Error(GetLastError()));
        return false;
    }

    void *rootIface = nullptr;
    if (!api.initialize(hDev, &rootIface) || !rootIface) {
        const DWORD err = GetLastError();
        CloseHandle(hDev);
        if (errorOut) *errorOut = QStringLiteral("WinUsb_Initialize failed: %1").arg(formatWin32Error(err));
        return false;
    }

    void *activeIface = rootIface;
    if (m_interfaceIndex > 0) {
        if (!api.getAssoc || !api.getAssoc(rootIface, static_cast<UCHAR>(m_interfaceIndex - 1), &activeIface) || !activeIface) {
            const DWORD err = GetLastError();
            api.freeHandle(rootIface);
            CloseHandle(hDev);
            if (errorOut) *errorOut = QStringLiteral("WinUsb_GetAssociatedInterface(%1) failed: %2")
                                          .arg(m_interfaceIndex).arg(formatWin32Error(err));
            return false;
        }
    }

    m_inPipeId = reqInEp;
    m_outPipeId = reqOutEp;
    m_maxPacketSize = 64;

    WinUsbInterfaceDescriptor ifDesc{};
    if (api.queryIface(activeIface, 0, &ifDesc)) {
        for (UCHAR i = 0; i < ifDesc.bNumEndpoints; ++i) {
            WinUsbPipeInformation pipe{};
            if (!api.queryPipe(activeIface, 0, i, &pipe))
                continue;
            if (pipe.PipeType == WinUsbdPipeBulk || pipe.PipeType == WinUsbdPipeInterrupt) {
                const bool isIn = (pipe.PipeId & 0x80u) != 0;
                if (isIn && (m_inPipeId == 0 || m_inPipeId == pipe.PipeId)) {
                    m_inPipeId = pipe.PipeId;
                    m_maxPacketSize = qMax(16, static_cast<int>(pipe.MaximumPacketSize));
                } else if (!isIn && (m_outPipeId == 0 || m_outPipeId == pipe.PipeId)) {
                    m_outPipeId = pipe.PipeId;
                }
            }
        }
    }

    if (m_inPipeId == 0) {
        if (activeIface != rootIface)
            api.freeHandle(activeIface);
        api.freeHandle(rootIface);
        CloseHandle(hDev);
        if (errorOut) *errorOut = QStringLiteral("No Bulk/Interrupt IN endpoint found on WinUSB interface %1").arg(m_interfaceIndex);
        return false;
    }

    if (api.setPolicy) {
        UCHAR enable = 1;
        api.setPolicy(activeIface, m_inPipeId, kWinUsbPolicyAutoClearStall, sizeof(enable), &enable);
        if (m_outPipeId != 0) {
            api.setPolicy(activeIface, m_outPipeId, kWinUsbPolicyAutoClearStall, sizeof(enable), &enable);
            api.setPolicy(activeIface, m_outPipeId, kWinUsbPolicyShortPacketTerminate, sizeof(enable), &enable);
            ULONG txTimeoutMs = 1000;
            api.setPolicy(activeIface, m_outPipeId, kWinUsbPolicyPipeTransferTimeout, sizeof(txTimeoutMs), &txTimeoutMs);
        }
    }

    HANDLE stopEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvt) {
        if (activeIface != rootIface)
            api.freeHandle(activeIface);
        api.freeHandle(rootIface);
        CloseHandle(hDev);
        if (errorOut) *errorOut = QStringLiteral("Failed to create WinUSB stop event");
        return false;
    }

    m_deviceHandle = hDev;
    m_winUsbRoot = rootIface;
    m_winUsbInterface = activeIface;
    m_stopEvent = stopEvt;
    m_stop.store(false);
    m_connected.store(true);
    emit connectedChanged(true);

    m_worker = QThread::create([this]() { runReader(); });
    m_worker->start();
    return true;
#endif
}

void WinUsbTelemetrySource::close()
{
    m_stop.store(true);
#ifdef Q_OS_WIN
    if (m_stopEvent)
        SetEvent(static_cast<HANDLE>(m_stopEvent));
    if (m_winUsbInterface && m_inPipeId != 0 && winUsbApi().abortPipe)
        winUsbApi().abortPipe(m_winUsbInterface, m_inPipeId);
    if (m_deviceHandle)
        CancelIoEx(static_cast<HANDLE>(m_deviceHandle), nullptr);
#endif
    if (m_worker) {
        m_worker->wait(3000);
        delete m_worker;
        m_worker = nullptr;
    }
#ifdef Q_OS_WIN
    WinUsbApi &api = winUsbApi();
    if (m_winUsbInterface && m_winUsbInterface != m_winUsbRoot && api.freeHandle)
        api.freeHandle(m_winUsbInterface);
    m_winUsbInterface = nullptr;
    if (m_winUsbRoot && api.freeHandle)
        api.freeHandle(m_winUsbRoot);
    m_winUsbRoot = nullptr;
    if (m_deviceHandle) {
        CloseHandle(static_cast<HANDLE>(m_deviceHandle));
        m_deviceHandle = nullptr;
    }
    if (m_stopEvent) {
        CloseHandle(static_cast<HANDLE>(m_stopEvent));
        m_stopEvent = nullptr;
    }
#endif
    if (m_connected.exchange(false))
        emit connectedChanged(false);
}

bool WinUsbTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
#ifndef Q_OS_WIN
    Q_UNUSED(data)
    if (errorOut) *errorOut = QStringLiteral("WinUSB Bulk not supported on this OS");
    return false;
#else
    if (!m_connected.load() || !m_winUsbInterface) {
        if (errorOut) *errorOut = QStringLiteral("WinUSB device is not connected");
        return false;
    }
    if (m_outPipeId == 0) {
        if (errorOut) *errorOut = QStringLiteral("This WinUSB interface has no Bulk OUT endpoint");
        return false;
    }
    if (data.isEmpty())
        return true;

    QMutexLocker lk(&m_writeMutex);
    ULONG transferred = 0;
    const BOOL ok = winUsbApi().writePipe(
        m_winUsbInterface,
        m_outPipeId,
        reinterpret_cast<PUCHAR>(const_cast<char *>(data.constData())),
        static_cast<ULONG>(data.size()),
        &transferred,
        nullptr);
    if (!ok) {
        if (errorOut) *errorOut = QStringLiteral("WinUSB write failed: %1").arg(formatWin32Error(GetLastError()));
        return false;
    }
    return true;
#endif
}

void WinUsbTelemetrySource::runReader()
{
#ifdef Q_OS_WIN
    WinUsbApi &api = winUsbApi();
    HANDLE stopEvt = static_cast<HANDLE>(m_stopEvent);
    HANDLE readEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!readEvt)
        return;

    const int chunkSize = qMax(4096, m_maxPacketSize * 64);
    QByteArray buf(chunkSize, Qt::Uninitialized);
    HANDLE waitHandles[2] = { readEvt, stopEvt };
    constexpr int kMaxCoalescedBytes = 2 * 1024 * 1024;
    QByteArray coalesced;
    coalesced.reserve(65536);
    ULONGLONG lastFlushMs = GetTickCount64();

    auto flushCoalesced = [&]() {
        if (!coalesced.isEmpty()) {
            emit bytesReceived(coalesced);
            coalesced.clear();
            lastFlushMs = GetTickCount64();
        }
    };

    while (!m_stop.load()) {
        ResetEvent(readEvt);
        OVERLAPPED ov{};
        ov.hEvent = readEvt;
        ULONG transferred = 0;

        const BOOL ok = api.readPipe(
            m_winUsbInterface,
            m_inPipeId,
            reinterpret_cast<PUCHAR>(buf.data()),
            static_cast<ULONG>(buf.size()),
            &transferred,
            &ov);

        if (!ok) {
            const DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                const DWORD waitMs = coalesced.isEmpty() ? INFINITE : 16;
                const DWORD w = WaitForMultipleObjects(2, waitHandles, FALSE, waitMs);
                if (w == WAIT_TIMEOUT) {
                    flushCoalesced();
                    const DWORD w2 = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
                    if (w2 == WAIT_OBJECT_0 + 1 || m_stop.load()) {
                        api.abortPipe(m_winUsbInterface, m_inPipeId);
                        DWORD dummy = 0;
                        if (api.getOverlapped)
                            api.getOverlapped(m_winUsbInterface, &ov, &dummy, TRUE);
                        else
                            GetOverlappedResult(static_cast<HANDLE>(m_deviceHandle), &ov, &dummy, TRUE);
                        break;
                    }
                    if (w2 != WAIT_OBJECT_0)
                        continue;
                } else if (w == WAIT_OBJECT_0 + 1 || m_stop.load()) {
                    api.abortPipe(m_winUsbInterface, m_inPipeId);
                    DWORD dummy = 0;
                    if (api.getOverlapped)
                        api.getOverlapped(m_winUsbInterface, &ov, &dummy, TRUE);
                    else
                        GetOverlappedResult(static_cast<HANDLE>(m_deviceHandle), &ov, &dummy, TRUE);
                    break;
                } else if (w != WAIT_OBJECT_0) {
                    continue;
                }
                DWORD ovBytes = 0;
                const BOOL ovOk = api.getOverlapped
                                      ? api.getOverlapped(m_winUsbInterface, &ov, &ovBytes, FALSE)
                                      : GetOverlappedResult(static_cast<HANDLE>(m_deviceHandle), &ov, &ovBytes, FALSE);
                if (!ovOk) {
                    const DWORD ovErr = GetLastError();
                    if (!m_stop.load() && ovErr != ERROR_OPERATION_ABORTED && ovErr != ERROR_SEM_TIMEOUT) {
                        emit errorOccurred(QStringLiteral("WinUSB disconnected: %1").arg(formatWin32Error(ovErr)));
                        break;
                    }
                    if (ovErr == ERROR_SEM_TIMEOUT) {
                        flushCoalesced();
                        continue;
                    }
                    break;
                }
                transferred = ovBytes;
            } else if (err == ERROR_SEM_TIMEOUT) {
                flushCoalesced();
                continue;
            } else {
                if (!m_stop.load() && err != ERROR_OPERATION_ABORTED)
                    emit errorOccurred(QStringLiteral("WinUSB read error: %1").arg(formatWin32Error(err)));
                break;
            }
        }

        if (transferred > 0) {
            const int n = static_cast<int>(transferred);
            if (coalesced.size() + n > kMaxCoalescedBytes)
                coalesced.remove(0, qMin(coalesced.size(), (coalesced.size() + n) - kMaxCoalescedBytes));
            coalesced.append(buf.constData(), n);
            const ULONGLONG nowMs = GetTickCount64();
            if (coalesced.size() >= 65536 || (nowMs - lastFlushMs) >= 16)
                flushCoalesced();
        }
    }
    flushCoalesced();

    CloseHandle(readEvt);
    if (m_connected.exchange(false))
        emit connectedChanged(false);
#endif
}
