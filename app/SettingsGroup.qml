import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Un grupo de los ajustes: su título (con sitio a la derecha para un botón,
// `actions`) y una tarjeta con sus filas (`SettingRow`).
ColumnLayout {
    id: group
    property string title: ""
    default property alias rows: groupRows.data
    property alias actions: groupActions.data
    Layout.fillWidth: true
    Layout.topMargin: 10
    spacing: 10
    RowLayout {
        visible: group.title !== ""
        Layout.fillWidth: true
        spacing: 8
        Label {
            text: group.title
            Layout.fillWidth: true
            leftPadding: 2
            font.pixelSize: Theme.fontSize + 2
            font.weight: Font.Medium
            color: Theme.text
        }
        RowLayout {
            id: groupActions
            spacing: 8
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: groupRows.implicitHeight
        radius: 10
        color: Theme.card
        border.width: Theme.light ? 1 : 0
        border.color: Theme.hairline
        Column {
            id: groupRows
            width: parent.width
        }
    }
}
