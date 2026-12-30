#include "WindowAppearanceHelper.h"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QTimer>
#include <QWindow>
#include <functional>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dbt.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#endif

namespace {
WindowAppearanceHelper *g_activeHelper = nullptr;

#ifdef Q_OS_WIN
class WindowsSystemEventFilter final : public QAbstractNativeEventFilter
{
public:
    explicit WindowsSystemEventFilter(std::function<void()> onResume,
                                      std::function<void()> onDeviceChange)
        : m_onResume(std::move(onResume))
        , m_onDeviceChange(std::move(onDeviceChange))
    {
    }

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override
    {
        Q_UNUSED(result)
        if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")
            return false;
        const auto *msg = static_cast<const MSG *>(message);
        if (!msg)
            return false;

        switch (msg->message) {
        case WM_POWERBROADCAST:
            if (msg->wParam == PBT_APMRESUMEAUTOMATIC
                || msg->wParam == PBT_APMRESUMESUSPEND
                || msg->wParam == PBT_POWERSETTINGCHANGE) {
                if (m_onResume)
                    m_onResume();
            }
            break;
        case WM_DISPLAYCHANGE:
            if (m_onResume)
                m_onResume();
            break;
        case WM_WTSSESSION_CHANGE:
            if (msg->wParam == WTS_SESSION_UNLOCK || msg->wParam == WTS_CONSOLE_CONNECT) {
                if (m_onResume)
                    m_onResume();
            }
            break;
        case WM_DEVICECHANGE:
            if (msg->wParam == DBT_DEVICEARRIVAL
                || msg->wParam == DBT_DEVICEREMOVECOMPLETE
                || msg->wParam == DBT_DEVNODES_CHANGED) {
                if (m_onDeviceChange)
                    m_onDeviceChange();
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    std::function<void()> m_onResume;
    std::function<void()> m_onDeviceChange;
};
#endif
} // namespace

WindowAppearanceHelper::WindowAppearanceHelper(QObject *parent)
    : QObject(parent)
{
    g_activeHelper = this;
    installNativeEventFilter();
}

WindowAppearanceHelper::~WindowAppearanceHelper()
{
#ifdef Q_OS_WIN
    if (m_registeredWtsHwnd) {
        WTSUnRegisterSessionNotification(static_cast<HWND>(m_registeredWtsHwnd));
        m_registeredWtsHwnd = nullptr;
    }
    if (m_nativeFilter) {
        auto *filter = static_cast<WindowsSystemEventFilter *>(m_nativeFilter);
        if (auto *app = QCoreApplication::instance())
            app->removeNativeEventFilter(filter);
        delete filter;
        m_nativeFilter = nullptr;
    }
#endif
    if (g_activeHelper == this)
        g_activeHelper = nullptr;
}

WindowAppearanceHelper *WindowAppearanceHelper::activeInstance()
{
    return g_activeHelper;
}

void WindowAppearanceHelper::installNativeEventFilter()
{
#ifdef Q_OS_WIN
    if (m_nativeFilter || !QCoreApplication::instance())
        return;
    auto *filter = new WindowsSystemEventFilter(
        [this]() { scheduleDisplayResume(); },
        [this]() { scheduleDeviceTopologyChanged(); });
    m_nativeFilter = filter;
    QCoreApplication::instance()->installNativeEventFilter(filter);
#endif
}

void WindowAppearanceHelper::scheduleDisplayResume()
{
    if (m_resumePending)
        return;
    m_resumePending = true;
    QTimer::singleShot(250, this, [this]() {
        m_resumePending = false;
        emit displayOrPowerResumed();
    });
}

void WindowAppearanceHelper::scheduleDeviceTopologyChanged()
{
    if (m_deviceChangePending)
        return;
    m_deviceChangePending = true;
    QTimer::singleShot(350, this, [this]() {
        m_deviceChangePending = false;
        emit deviceTopologyChanged();
    });
}

bool WindowAppearanceHelper::isShiftPressed() const
{
    return QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ShiftModifier);
}

void WindowAppearanceHelper::applyTitleBarTheme(QObject *windowObj,
                                                bool dark,
                                                const QColor &captionColor,
                                                const QColor &textColor)
{
#ifdef Q_OS_WIN
    auto *win = qobject_cast<QWindow *>(windowObj);
    if (!win)
        return;

    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    if (!hwnd)
        return;

    // Register once for Win+L lock/unlock (WTS_SESSION_UNLOCK) notifications
    if (m_registeredWtsHwnd != hwnd) {
        if (m_registeredWtsHwnd)
            WTSUnRegisterSessionNotification(static_cast<HWND>(m_registeredWtsHwnd));
        if (WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION))
            m_registeredWtsHwnd = hwnd;
        else
            m_registeredWtsHwnd = nullptr;
    }

    // 1. Toggle Windows 10/11 Immersive Dark Mode (attr 20 on Win10 2004+/Win11, fallback 19)
    const BOOL useDark = dark ? TRUE : FALSE;
    const DWORD kImmersiveDarkMode = 20;
    const DWORD kImmersiveDarkModeLegacy = 19;
    if (FAILED(DwmSetWindowAttribute(hwnd, kImmersiveDarkMode, &useDark, sizeof(useDark)))) {
        DwmSetWindowAttribute(hwnd, kImmersiveDarkModeLegacy, &useDark, sizeof(useDark));
    }

    // 2. Match exact Windows 11 title bar background & caption text color to AppleTheme
    const DWORD kCaptionColor = 35; // DWMWA_CAPTION_COLOR (Win11 22000+)
    const DWORD kTextColor = 36;    // DWMWA_TEXT_COLOR (Win11 22000+)

    if (captionColor.isValid()) {
        const COLORREF cr = RGB(captionColor.red(), captionColor.green(), captionColor.blue());
        DwmSetWindowAttribute(hwnd, kCaptionColor, &cr, sizeof(cr));
    }
    if (textColor.isValid()) {
        const COLORREF tr = RGB(textColor.red(), textColor.green(), textColor.blue());
        DwmSetWindowAttribute(hwnd, kTextColor, &tr, sizeof(tr));
    }

    // Force non-client frame repaint immediately
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#else
    Q_UNUSED(windowObj)
    Q_UNUSED(dark)
    Q_UNUSED(captionColor)
    Q_UNUSED(textColor)
#endif
}
