import QtQuick
import QtQuick.Layouts

// La barra de progreso de una descarga.
Rectangle {
    property real fraction: 0
    Layout.fillWidth: true
    height: 4
    radius: 2
    color: Theme.hairline
    Rectangle {
        width: parent.width * Math.max(0, Math.min(1, parent.fraction))
        height: parent.height
        radius: 2
        color: Theme.accent
    }
}
