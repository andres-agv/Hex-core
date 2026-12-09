import QtQuick
import QtQuick.Controls

// Un tema en pequeño: su ventana con la barra, una burbuja y el acento, y su
// nombre debajo. Lo usan Ajustes › Interfaz y la bienvenida.
AbstractButton {
    id: themeCard
    // "graphite", "black" o "light"; `accent`, el acento que se enseña en él.
    property string themeId: "graphite"
    property string accent: "mint"
    readonly property var colors: Theme.palettes[themeId]
    property bool chosen: false
    implicitWidth: 132
    implicitHeight: 80 + 8 + Theme.fontSettings + 6
    Accessible.name: text
    contentItem: Column {
        spacing: 8
        Rectangle {
            width: 132
            height: 80
            radius: 10
            color: themeCard.colors.window
            border.width: themeCard.chosen ? 2 : 1
            border.color: themeCard.chosen ? Theme.accent
                : themeCard.hovered ? Theme.textDim : Theme.hairline
            clip: true
            Rectangle {
                x: 2
                y: 2
                width: 34
                height: parent.height - 4
                radius: 8
                color: themeCard.colors.sidebar
            }
            Rectangle {
                x: 74
                y: 14
                width: 46
                height: 12
                radius: 6
                color: themeCard.colors.surface
            }
            Rectangle {
                x: 46
                y: 34
                width: 60
                height: 5
                radius: 2
                color: themeCard.colors.textSoft
            }
            Rectangle {
                x: 46
                y: 44
                width: 42
                height: 5
                radius: 2
                color: themeCard.colors.textDim
            }
            Rectangle {
                x: 46
                y: 60
                width: 74
                height: 12
                radius: 6
                color: themeCard.colors.surface
                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 8
                    radius: 4
                    color: Theme.accentIn(themeCard.themeId, themeCard.accent)
                }
            }
        }
        Label {
            width: 132
            horizontalAlignment: Text.AlignHCenter
            text: themeCard.text
            font.pixelSize: Theme.fontSettings
            color: themeCard.chosen ? Theme.accent : Theme.textMuted
        }
    }
    background: null
}
