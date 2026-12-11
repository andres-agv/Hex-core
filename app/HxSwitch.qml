import QtQuick
import QtQuick.Controls

// Un interruptor: encendido o apagado. `text` es su nombre, para la
// accesibilidad; no se pinta. Quien lo usa cambia `on` al pulsarlo.
AbstractButton {
    id: toggle
    property bool on: false
    implicitWidth: 34
    implicitHeight: 20
    Accessible.name: text
    Accessible.role: Accessible.CheckBox
    Accessible.checked: on
    opacity: enabled ? 1 : 0.45
    background: Rectangle {
        radius: height / 2
        color: toggle.on ? Theme.accent : Theme.control
        border.width: toggle.on ? 0 : 1
        border.color: Theme.hairline
        Behavior on color { ColorAnimation { duration: 120 } }
        Rectangle {
            width: 14
            height: 14
            radius: 7
            y: 3
            x: toggle.on ? parent.width - width - 3 : 3
            color: toggle.on ? Theme.card : Theme.textSoft
            Behavior on x { NumberAnimation { duration: 120 } }
        }
    }
}
