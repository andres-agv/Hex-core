import QtQuick
import QtQuick.Window

// El marco de una ventana que no tiene el del sistema (Linux): una raya
// alrededor y, sobre ella, las franjas con las que se le cambia el tamaño.
// Maximizada o a pantalla completa no hay nada que agarrar.
Item {
    id: edges
    required property Window target
    property real cornerRadius: 0
    // Lo ancho de cada franja, y de las esquinas.
    readonly property int grip: 5
    readonly property int corner: 14

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        radius: edges.cornerRadius
        border.width: 1
        border.color: Theme.hairline
    }

    component Grip: MouseArea {
        property int edge: 0
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        cursorShape: edge === (Qt.TopEdge | Qt.LeftEdge) || edge === (Qt.BottomEdge | Qt.RightEdge) ? Qt.SizeFDiagCursor
                   : edge === (Qt.TopEdge | Qt.RightEdge) || edge === (Qt.BottomEdge | Qt.LeftEdge) ? Qt.SizeBDiagCursor
                   : edge === Qt.LeftEdge || edge === Qt.RightEdge ? Qt.SizeHorCursor : Qt.SizeVerCursor
        onPressed: edges.target.startSystemResize(edge)
    }

    // Los lados…
    Grip { edge: Qt.TopEdge; height: edges.grip; anchors { top: parent.top; left: parent.left; right: parent.right } }
    Grip { edge: Qt.BottomEdge; height: edges.grip; anchors { bottom: parent.bottom; left: parent.left; right: parent.right } }
    Grip { edge: Qt.LeftEdge; width: edges.grip; anchors { left: parent.left; top: parent.top; bottom: parent.bottom } }
    Grip { edge: Qt.RightEdge; width: edges.grip; anchors { right: parent.right; top: parent.top; bottom: parent.bottom } }
    // …y, encima, las esquinas.
    Grip { edge: Qt.TopEdge | Qt.LeftEdge; width: edges.corner; height: edges.grip; anchors { top: parent.top; left: parent.left } }
    Grip { edge: Qt.TopEdge | Qt.LeftEdge; width: edges.grip; height: edges.corner; anchors { top: parent.top; left: parent.left } }
    Grip { edge: Qt.TopEdge | Qt.RightEdge; width: edges.corner; height: edges.grip; anchors { top: parent.top; right: parent.right } }
    Grip { edge: Qt.TopEdge | Qt.RightEdge; width: edges.grip; height: edges.corner; anchors { top: parent.top; right: parent.right } }
    Grip { edge: Qt.BottomEdge | Qt.LeftEdge; width: edges.corner; height: edges.grip; anchors { bottom: parent.bottom; left: parent.left } }
    Grip { edge: Qt.BottomEdge | Qt.LeftEdge; width: edges.grip; height: edges.corner; anchors { bottom: parent.bottom; left: parent.left } }
    Grip { edge: Qt.BottomEdge | Qt.RightEdge; width: edges.corner; height: edges.grip; anchors { bottom: parent.bottom; right: parent.right } }
    Grip { edge: Qt.BottomEdge | Qt.RightEdge; width: edges.grip; height: edges.corner; anchors { bottom: parent.bottom; right: parent.right } }
}
