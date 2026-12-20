#pragma once

#include <QColor>
#include <QObject>
#include <QWindow>

namespace hexui {

// La barra de título de Windows con los colores del tema: fondo, texto y borde,
// y el modo oscuro para los botones. Sin ella, Windows la pinta con su color de
// acento y destaca sobre la ventana. En otros sistemas no hace nada.
class TitleBar : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE void paint(QWindow* window, const QColor& caption, const QColor& text, bool dark) const;
    // Quita la franja del título y deja la ventana entera para Hex (que pone
    // su barra y sus botones), con lo demás de Windows intacto: el borde, la
    // sombra, encajarla en los lados, minimizar y maximizar. Se le dice a
    // Windows que no reserve sitio para el título (WM_NCCALCSIZE) y que el
    // borde de arriba se agarra para cambiar el tamaño (WM_NCHITTEST). No se usa
    // `Qt.ExpandedClientAreaHint`: con él la ventana se pintaba con retraso y
    // perdía clics (las rayas del índice, filas de la lista).
    Q_INVOKABLE void hideCaption(QWindow* window) const;
};

}
