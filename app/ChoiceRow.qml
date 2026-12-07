import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Una opción de una `PopupCard`: el nombre, debajo lo que supone y, si es la
// elegida, la marca.
AbstractButton {
    id: row
    property string detail: ""
    property bool chosen: false
    implicitWidth: 300
    implicitHeight: rowContent.implicitHeight + 14
    Accessible.name: text
    background: Rectangle {
        radius: 8
        color: row.hovered && row.enabled ? Theme.surfaceHover : "transparent"
    }
    contentItem: Item {
        RowLayout {
            id: rowContent
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: row.text
                    font.pixelSize: Theme.fontSize
                    color: !row.enabled ? Theme.textDim : row.chosen ? Theme.accent : Theme.text
                }
                Label {
                    Layout.fillWidth: true
                    visible: row.detail !== ""
                    text: row.detail
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                    wrapMode: Text.Wrap
                }
            }
            Label {
                visible: row.chosen
                text: "✓"
                font.pixelSize: Theme.fontSize
                color: Theme.accent
            }
        }
    }
}
