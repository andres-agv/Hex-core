import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Una fila de una tarjeta de los ajustes: nombre y explicación a la izquierda,
// los controles a la derecha, y debajo lo que no cabe al lado (`below`). Entre
// filas, una raya.
Item {
    id: row
    property string title: ""
    property string description: ""
    // Para las pruebas: el nombre de la línea de la explicación.
    property string descriptionName: ""
    property color descriptionColor: Theme.textMuted
    default property alias controls: rowControls.data
    // Lo que va pegado al título, a su derecha (los iconos de un modelo).
    property alias titleExtras: rowTitleExtras.data
    property alias below: rowBelow.data
    // Solo lo de debajo (mientras se edita): vaciar el nombre y la explicación
    // no basta, que su sitio se quedaba.
    property bool belowOnly: false
    width: parent ? parent.width : 0
    implicitHeight: rowColumn.implicitHeight + 32
    Rectangle {
        visible: !row.Positioner.isFirstItem
        x: 20
        width: parent.width - 40
        height: 1
        color: Theme.hairline
    }
    ColumnLayout {
        id: rowColumn
        x: 20
        y: 16
        width: parent.width - 40
        spacing: 0
        RowLayout {
            visible: !row.belowOnly
            Layout.fillWidth: true
            spacing: 20
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    visible: row.title !== ""
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        Layout.maximumWidth: parent.width - rowTitleExtras.width - 8
                        text: row.title
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSize + 1
                        color: Theme.text
                    }
                    Row {
                        id: rowTitleExtras
                        spacing: 6
                    }
                    Item { Layout.fillWidth: true }
                }
                Label {
                    objectName: row.descriptionName
                    visible: row.description !== ""
                    Layout.fillWidth: true
                    text: row.description
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSettings
                    color: row.descriptionColor
                }
            }
            RowLayout {
                id: rowControls
                spacing: 8
            }
        }
        ColumnLayout {
            id: rowBelow
            Layout.fillWidth: true
            Layout.topMargin: implicitHeight > 0 && !row.belowOnly ? 10 : 0
            spacing: 6
        }
    }
}
