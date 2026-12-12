import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Debajo del QR, el mismo enlace en texto, para lo que no tiene cámara (un
// portátil, otro PC): se copia y se abre en su navegador, o se pega en la
// pantalla de emparejar de una app ya instalada.
ColumnLayout {
    id: link
    property string url: ""
    property bool valid: true
    spacing: 6

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: Theme.fontSettings
        color: Theme.textMuted
        text: qsTr("Without a camera (a laptop, another PC), open this link in its browser:")
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        TextField {
            objectName: "pairingLinkText"
            Layout.fillWidth: true
            readOnly: true
            selectByMouse: true
            enabled: link.valid
            text: link.url
            font.family: "Consolas, monospace"
            font.pixelSize: Theme.fontSettings - 1
            color: Theme.textSoft
            leftPadding: 10
            background: Rectangle {
                radius: Theme.radius
                color: Theme.control
            }
        }
        SettingsButton {
            id: copyButton
            objectName: "pairingLinkCopy"
            property bool copied: false
            enabled: link.valid && link.url !== ""
            text: copied ? qsTr("Copied") : qsTr("Copy")
            onClicked: {
                Markdown.copy(link.url)
                copied = true
                copiedTimer.restart()
            }
            Timer {
                id: copiedTimer
                interval: 2000
                onTriggered: copyButton.copied = false
            }
        }
    }
}
