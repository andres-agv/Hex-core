import QtQuick
import QtQuick.Controls

// Un color de acento: un círculo de su color (con el tono del tema puesto) y su
// nombre debajo. Lo usan Ajustes › Interfaz y la bienvenida.
AbstractButton {
    id: accentChip
    property string accentId: "mint"
    property bool chosen: false
    readonly property color swatch: Theme.accentIn(Theme.name, accentId)
    implicitWidth: 64
    implicitHeight: 34 + 6 + Theme.fontSettings + 6
    Accessible.name: text
    contentItem: Column {
        spacing: 6
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 34
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: accentChip.chosen ? accentChip.swatch
                : accentChip.hovered ? Theme.hairline : "transparent"
            Rectangle {
                anchors.centerIn: parent
                width: 24
                height: width
                radius: width / 2
                color: accentChip.swatch
            }
        }
        Label {
            width: 64
            horizontalAlignment: Text.AlignHCenter
            text: accentChip.text
            font.pixelSize: Theme.fontSettings
            color: accentChip.chosen ? Theme.text : Theme.textMuted
        }
    }
    background: null
}
