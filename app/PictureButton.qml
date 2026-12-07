import QtQuick
import QtQuick.Controls

// Un botón redondo con un icono blanco, sobre una imagen.
Rectangle {
    id: action
    property string icon: ""
    property string hint: ""
    property bool active: false
    signal clicked()
    width: 30
    height: 30
    radius: 15
    color: area.containsMouse || active ? Qt.rgba(1, 1, 1, 0.2) : "transparent"
    Accessible.role: Accessible.Button
    Accessible.name: hint
    HxIcon {
        anchors.centerIn: parent
        name: action.icon
        size: 16
        tone: "white"
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: action.clicked()
    }
    ToolTip.visible: area.containsMouse && hint !== ""
    ToolTip.text: hint
    ToolTip.delay: 400
}
