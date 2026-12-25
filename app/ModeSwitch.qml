import QtQuick
import QtQuick.Controls

// Un interruptor de varias posiciones, cada una con su icono: la elegida va
// sobre una pastilla. `choices` son `{ value, icon, hint, name, blocked }`; al
// pulsar otra se avisa con `chosen` y quien lo usa decide.
Rectangle {
    id: control
    property var choices: []
    property string value: ""
    signal chosen(string value)

    implicitHeight: 28
    implicitWidth: row.implicitWidth + 4
    radius: height / 2
    color: Theme.surface

    Row {
        id: row
        anchors.centerIn: parent
        Repeater {
            model: control.choices
            AbstractButton {
                id: side
                required property var modelData
                readonly property bool current: modelData.value === control.value
                objectName: modelData.name
                implicitWidth: 34
                implicitHeight: 24
                checked: current
                enabled: !modelData.blocked
                opacity: enabled ? 1 : 0.4
                Accessible.name: modelData.hint
                ToolTip.text: modelData.hint
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: if (!current) control.chosen(modelData.value)
                background: Rectangle {
                    radius: height / 2
                    color: side.current ? Theme.controlHover : "transparent"
                }
                contentItem: Item {
                    HxIcon {
                        anchors.centerIn: parent
                        name: side.modelData.icon
                        size: 15
                        tone: side.current ? Theme.accent : side.hovered ? Theme.text : Theme.textMuted
                    }
                }
            }
        }
    }
}
