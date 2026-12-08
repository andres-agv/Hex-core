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
    Layout.topMargin: 22
    spacing: 10
    RowLayout {
        visible: group.title !== ""
        Layout.fillWidth: true
        spacing: 8
        Label {
            text: group.title
            Layout.fillWidth: true
            leftPadding: 4
            font.pixelSize: Theme.fontSettings
            font.weight: Font.DemiBold
            color: Theme.textSoft
        }
        RowLayout {
            id: groupActions
            spacing: 8
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: groupRows.implicitHeight
        radius: Theme.panelRadius
        color: Theme.card
        border.width: 1
        border.color: Theme.light ? Theme.hairline : Qt.rgba(1, 1, 1, 0.07)
        Column {
            id: groupRows
            width: parent.width
        }
    }
}
