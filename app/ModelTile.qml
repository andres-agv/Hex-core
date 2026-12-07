import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El icono de un modelo: su inicial sobre un cuadrado, o el de imagen.
Rectangle {
    property string name: ""
    property bool image: false
    Layout.preferredWidth: 40
    Layout.preferredHeight: 40
    radius: 10
    color: Theme.control
    Label {
        anchors.centerIn: parent
        visible: !parent.image
        text: parent.name.charAt(0).toUpperCase()
        font.pixelSize: Theme.fontSize + 4
        font.weight: Font.DemiBold
        color: Theme.accent
    }
    HxIcon {
        anchors.centerIn: parent
        visible: parent.image
        name: "image"
        size: 20
        tone: Theme.accent
    }
}
