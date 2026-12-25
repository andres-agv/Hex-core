import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El icono de un modelo: su inicial sobre un cuadrado, o el de imagen o video.
Rectangle {
    property string name: ""
    // «text», «image» o «video», como en el catálogo.
    property string kind: "text"
    readonly property bool pictures: !Helpers.converses(kind)
    Layout.preferredWidth: 40
    Layout.preferredHeight: 40
    radius: 10
    color: Theme.control
    Label {
        anchors.centerIn: parent
        visible: !parent.pictures
        text: parent.name.charAt(0).toUpperCase()
        font.pixelSize: Theme.fontSize + 4
        font.weight: Font.DemiBold
        color: Theme.accent
    }
    HxIcon {
        anchors.centerIn: parent
        visible: parent.pictures
        name: parent.kind === "video" ? "clapperboard" : "image"
        size: 20
        tone: Theme.accent
    }
}
