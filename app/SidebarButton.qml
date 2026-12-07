import QtQuick

// El dibujo del botón que pliega y despliega la barra: una ventana con su
// barra a la izquierda.
HxButton {
    id: toggle
    kind: "quiet"
    padding: 7
    leftPadding: 8
    rightPadding: 8
    contentItem: Item {
        implicitWidth: 18
        implicitHeight: 18
        Rectangle {
            anchors.centerIn: parent
            width: 18
            height: 14
            radius: 3.5
            color: "transparent"
            border.width: 1.5
            border.color: toggle.hovered ? Theme.text : Theme.textSoft
            Rectangle {
                x: 4.5
                y: 3.5
                width: 1.5
                height: 7
                radius: 1
                color: parent.border.color
            }
        }
    }
}
