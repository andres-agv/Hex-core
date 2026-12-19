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
    // Una ventana sin los botones del sistema (los dibuja Hex) sigue pudiendo
    // minimizarse desde la barra de tareas y maximizarse con el teclado o al
    // arrastrarla arriba: Windows lo permite solo si el estilo lo dice.
    Q_INVOKABLE void keepControls(QWindow* window) const;
};

}
