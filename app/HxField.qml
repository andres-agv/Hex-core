import QtQuick
import QtQuick.Controls

// Un campo de texto de una línea.
TextField {
    id: control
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
        color: Theme.surface
        border.width: control.activeFocus ? 1 : 0
        border.color: Theme.accent
    }
}
