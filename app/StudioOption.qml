import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Una opción del formulario del Estudio: su nombre y, a la derecha, sus valores
// en una píldora hundida, de los que se elige uno. `choices` son `{ value, text }`
// y, si se quiere, `icon` (de `HxIcon`), `ratio` (dibuja esa forma) y `hint`.
RowLayout {
    id: option
    property string title: ""
    property var choices: []
    property var value
    signal chosen(var value)
    spacing: 12

    Label {
        visible: option.title !== ""
        Layout.preferredWidth: 72
        text: option.title
        font.pixelSize: Theme.fontSettings
        color: Theme.textSoft
        elide: Text.ElideRight
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 34
        radius: height / 2
        color: Theme.light ? Theme.control : Theme.card
        border.width: 1
        border.color: Theme.panelEdge
        Row {
            id: cells
            anchors.fill: parent
            anchors.margins: 3
            Repeater {
                model: option.choices
                AbstractButton {
                    id: cell
                    required property var modelData
                    objectName: option.objectName + "Choice"
                    width: cells.width / option.choices.length
                    height: cells.height
                    text: modelData.text
                    checked: modelData.value === option.value
                    Accessible.name: text
                    ToolTip.text: modelData.hint || ""
                    ToolTip.visible: hovered && ToolTip.text !== ""
                    ToolTip.delay: 600
                    onClicked: option.chosen(modelData.value)
                    background: Rectangle {
                        radius: height / 2
                        color: cell.checked ? (Theme.light ? Theme.card : Theme.controlHover) : "transparent"
                    }
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            HxIcon {
                                visible: cell.modelData.icon !== undefined
                                anchors.verticalCenter: parent.verticalCenter
                                name: cell.modelData.icon || ""
                                size: 14
                                tone: cell.checked ? Theme.accent : Theme.textMuted
                            }
                            // La forma, dibujada: 12 px de lado mayor.
                            Rectangle {
                                readonly property real ratio: cell.modelData.ratio || 1
                                visible: cell.modelData.ratio !== undefined
                                anchors.verticalCenter: parent.verticalCenter
                                width: ratio >= 1 ? 13 : 13 * ratio
                                height: ratio >= 1 ? 13 / ratio : 13
                                radius: 2
                                color: "transparent"
                                border.width: 1.5
                                border.color: label.color
                            }
                            Label {
                                id: label
                                anchors.verticalCenter: parent.verticalCenter
                                text: cell.text
                                font.pixelSize: Theme.fontSettings
                                color: cell.checked || cell.hovered ? Theme.text : Theme.textMuted
                            }
                        }
                    }
                }
            }
        }
    }
}
