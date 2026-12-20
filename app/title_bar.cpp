#include "title_bar.hpp"

#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <QGuiApplication>
#include <QSet>
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

namespace hexui {

#ifdef Q_OS_WIN
namespace {

// Lo ancho del borde de la ventana, del que se tira para cambiar el tamaño.
int frameThickness(HWND hwnd) {
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

// Los mensajes de Windows de las ventanas sin franja de título, antes que Qt.
class CaptionFilter : public QAbstractNativeEventFilter {
public:
    QSet<HWND> windows;

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override {
        if (type != "windows_generic_MSG")
            return false;
        const MSG* msg = static_cast<const MSG*>(message);
        if (!windows.contains(msg->hwnd))
            return false;
        if (msg->message == WM_NCCALCSIZE && msg->wParam) {
            // Windows pone los bordes de los lados y de abajo; arriba no deja
            // nada. Maximizada, la ventana sobresale de la pantalla lo que mide
            // el borde: se deja ese trozo para que no se corte lo de arriba.
            auto* sizes = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
            const LONG top = sizes->rgrc[0].top;
            DefWindowProcW(msg->hwnd, msg->message, msg->wParam, msg->lParam);
            sizes->rgrc[0].top = top + (IsZoomed(msg->hwnd) ? frameThickness(msg->hwnd) : 0);
            *result = 0;
            return true;
        }
        if (msg->message == WM_NCHITTEST) {
            // Los lados y abajo los resuelve Windows; arriba, una franja del
            // ancho del borde cambia el tamaño (no maximizada).
            const LRESULT hit = DefWindowProcW(msg->hwnd, msg->message, msg->wParam, msg->lParam);
            if (hit != HTCLIENT || IsZoomed(msg->hwnd))
                return false;
            POINT point{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
            ScreenToClient(msg->hwnd, &point);
            if (point.y >= frameThickness(msg->hwnd))
                return false;
            RECT client;
            GetClientRect(msg->hwnd, &client);
            const int corner = frameThickness(msg->hwnd) * 2;
            *result = point.x < corner ? HTTOPLEFT : point.x >= client.right - corner ? HTTOPRIGHT : HTTOP;
            return true;
        }
        return false;
    }
};

}
#endif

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

void TitleBar::hideCaption(QWindow* window) const {
#ifdef Q_OS_WIN
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;
    static CaptionFilter* filter = [] {
        auto* made = new CaptionFilter;
        QGuiApplication::instance()->installNativeEventFilter(made);
        return made;
    }();
    filter->windows.insert(hwnd);
    // Que Windows vuelva a medir el marco ya sin la franja.
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
#else
    Q_UNUSED(window);
#endif
}

}
