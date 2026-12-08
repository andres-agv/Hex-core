import QtQuick
import QtQuick.Controls

// Un número de los ajustes: el campo redondeado de las tarjetas, con − y +
// a los lados.
SpinBox {
    id: spin
    implicitWidth: 150
    implicitHeight: 32
    font.pixelSize: Theme.fontSettings
    leftPadding: 32
    rightPadding: 32
    background: Rectangle {
        radius: Theme.radius
        color: Theme.window
        border.width: 1
        border.color: spin.activeFocus ? Theme.accent : Theme.hairline
    }
    contentItem: TextInput {
        text: spin.displayText
        font: spin.font
        color: spin.enabled ? Theme.text : Theme.textDim
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        selectByMouse: true
        horizontalAlignment: Qt.AlignHCenter
        verticalAlignment: Qt.AlignVCenter
        readOnly: !spin.editable
        validator: spin.validator
        inputMethodHints: Qt.ImhFormattedNumbersOnly
    }
    down.indicator: Rectangle {
        x: 4
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        height: 24
        radius: Theme.radius - 2
        color: spin.down.hovered || spin.down.pressed ? Theme.controlHover : "transparent"
        HxIcon {
            anchors.centerIn: parent
            name: "minus"
            size: 14
            tone: spin.value > spin.from ? Theme.textSoft : Theme.textDim
        }
    }
    up.indicator: Rectangle {
        x: spin.width - width - 4
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        height: 24
        radius: Theme.radius - 2
        color: spin.up.hovered || spin.up.pressed ? Theme.controlHover : "transparent"
        HxIcon {
            anchors.centerIn: parent
            name: "plus"
            size: 14
            tone: spin.value < spin.to ? Theme.textSoft : Theme.textDim
        }
    }
}
