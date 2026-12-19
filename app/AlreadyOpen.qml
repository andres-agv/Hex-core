import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Lo que se enseña al abrir Hex con otro ya abierto sobre la misma carpeta de
// datos: dos a la vez se pisarían los ajustes, las descargas y la memoria.
ApplicationWindow {
    font.family: Qt.application.font.family
    font.hintingPreference: Font.PreferNoHinting
    id: notice
    // La carpeta de datos que tiene el otro Hex.
    required property string folder

    width: 460
    height: 220
    minimumWidth: 360
    minimumHeight: 200
    visible: true
    title: "Hex-core"
    color: Theme.window

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 12

        Text {
            objectName: "alreadyOpenTitle"
            Layout.fillWidth: true
            text: qsTr("Hex is already open")
            color: Theme.text
            font.pixelSize: Theme.fontSize + 4
            font.bold: true
            wrapMode: Text.Wrap
        }
        Text {
            objectName: "alreadyOpenText"
            Layout.fillWidth: true
            text: qsTr("Another Hex is using this data folder: %1. Use that window, or close it before opening Hex again.").arg(notice.folder)
            color: Theme.textSoft
            font.pixelSize: Theme.fontSize
            wrapMode: Text.Wrap
        }
        Item { Layout.fillHeight: true }
        HxButton {
            objectName: "alreadyOpenClose"
            Layout.alignment: Qt.AlignRight
            kind: "accent"
            text: qsTr("Close")
            onClicked: Qt.quit()
        }
    }
}
