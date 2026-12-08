import QtQuick

// Una barra de opciones (`Segment`), de las que se elige una: una píldora
// hundida, con la elegida en relieve.
Rectangle {
    default property alias segments: segmentRow.data
    implicitWidth: segmentRow.implicitWidth + 8
    implicitHeight: segmentRow.implicitHeight + 8
    radius: height / 2
    color: Theme.light ? Theme.control : Theme.window
    border.width: 1
    border.color: Theme.hairline
    Row {
        id: segmentRow
        anchors.centerIn: parent
        spacing: 2
    }
}
