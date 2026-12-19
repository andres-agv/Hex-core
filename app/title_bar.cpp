#include "title_bar.hpp"

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace hexui {

void TitleBar::paint(QWindow* window, const QColor& caption, const QColor& text, bool dark) const {
#ifdef Q_OS_WIN
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;
    const auto colorRef = [](const QColor& c) { return COLORREF(RGB(c.red(), c.green(), c.blue())); };
    // Los números de los atributos: así compila también con un SDK anterior a Windows 11.
    constexpr DWORD useDarkMode = 20, borderColor = 34, captionColor = 35, textColor = 36;
    const BOOL darkMode = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, useDarkMode, &darkMode, sizeof(darkMode));
    // En Windows 10 estos tres no existen y se ignoran: queda la barra del sistema.
    const COLORREF captionRef = colorRef(caption);
    const COLORREF textRef = colorRef(text);
    DwmSetWindowAttribute(hwnd, captionColor, &captionRef, sizeof(captionRef));
    DwmSetWindowAttribute(hwnd, borderColor, &captionRef, sizeof(captionRef));
    DwmSetWindowAttribute(hwnd, textColor, &textRef, sizeof(textRef));
#else
    Q_UNUSED(window);
    Q_UNUSED(caption);
    Q_UNUSED(text);
    Q_UNUSED(dark);
#endif
}

void TitleBar::keepControls(QWindow* window) const {
#ifdef Q_OS_WIN
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
#else
    Q_UNUSED(window);
#endif
}

}
