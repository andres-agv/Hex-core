import QtQuick
import QtQuick.Controls

// El botón redondo de la caja de escritura: Enviar (una flecha) o Parar (un
// cuadrado). Claro cuando se puede pulsar, apagado si no. `text` es su nombre,
// para la ayuda y la accesibilidad; no se pinta.
AbstractButton {
    id: action
    property string glyph: ""
    // Parar: un cuadrado lleno en vez de un icono.
    property bool stop: false
    implicitWidth: 36
    implicitHeight: 36
    Accessible.name: text
    ToolTip.text: text
    ToolTip.visible: hovered
    ToolTip.delay: 600
    background: Rectangle {
        radius: width / 2
        color: !action.enabled ? Theme.control
             : action.hovered || action.pressed ? Qt.darker(Theme.text, Theme.light ? 1.4 : 1.12) : Theme.text
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    contentItem: Item {
        HxIcon {
            visible: !action.stop
            anchors.centerIn: parent
            name: action.glyph
            size: 18
            tone: action.enabled ? Theme.window : Theme.textDim
        }
        Rectangle {
            visible: action.stop
            anchors.centerIn: parent
            width: 12
            height: 12
            radius: 3
            color: Theme.window
        }
    }
}
