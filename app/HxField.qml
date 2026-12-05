import QtQuick
import QtQuick.Controls

// Un campo de texto de una línea.
TextField {
    id: control
    // El fondo y el borde en reposo (dentro de una tarjeta, más hondo y con borde).
    property color fill: Theme.surface
    property color edge: "transparent"
    font.pixelSize: Theme.fontSize
    color: enabled ? Theme.text : Theme.textDim
    placeholderTextColor: Theme.textDim
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    selectByMouse: true
    padding: 7
    leftPadding: 10
    rightPadding: 10
    background: Rectangle {
        radius: Theme.radius
        color: control.fill
        border.width: control.activeFocus || control.edge.a > 0 ? 1 : 0
        border.color: control.activeFocus ? Theme.accent : control.edge
    }
}
