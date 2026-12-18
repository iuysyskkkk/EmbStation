#include "WindowAppearanceHelper.h"

#include <QWindow>

#ifdef Q_OS_WIN
#include <dwmapi.h>
#include <qt_windows.h>
#endif

WindowAppearanceHelper::WindowAppearanceHelper(QObject *parent)
    : QObject(parent)
{
}

void WindowAppearanceHelper::applyTitleBarTheme(QObject *windowObj,
                                                bool dark,
                                                const QColor &captionColor,
                                                const QColor &textColor) const
{
#ifdef Q_OS_WIN
    auto *win = qobject_cast<QWindow *>(windowObj);
    if (!win)
        return;

    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    if (!hwnd)
        return;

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
