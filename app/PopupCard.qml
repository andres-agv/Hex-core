import QtQuick
import QtQuick.Controls

// Una tarjeta flotante para elegir, encima de la caja de escritura.
Popup {
    padding: 6
    margins: 8
    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.width: 1
        border.color: Theme.surfaceHover
    }
}
