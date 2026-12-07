import QtQuick

// Una barra de opciones (`Segment`), de las que se elige una.
Rectangle {
    default property alias segments: segmentRow.data
    implicitWidth: segmentRow.implicitWidth + 6
    implicitHeight: segmentRow.implicitHeight + 6
    radius: Theme.radius
    color: Theme.control
    Row {
        id: segmentRow
        anchors.centerIn: parent
        spacing: 2
    }
}
