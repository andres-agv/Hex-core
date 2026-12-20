import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Lo que el modelo cambió en los ficheros de la mesa de trabajo en esta
// respuesta: una fila por cambio (las fichas "desk" de `desk_edit` y
// `desk_create`). Se puede ver el fichero, desplegar qué quitó y qué puso, y
// deshacerlo: el fichero vuelve a como estaba antes de ese cambio (y de los
// que vinieron detrás). Lo de ahora queda también entre sus versiones.
Column {
    id: block
    objectName: "deskChanges"
    property var changes: []
    property FileActions fileActions: null
    spacing: 6

    Repeater {
        model: block.changes
        Rectangle {
            id: change
            required property var modelData
            readonly property bool edited: modelData.action === "edit"
            property bool open: false
            property bool undone: false
            objectName: "deskChange"
            width: block.width
            implicitHeight: changeColumn.implicitHeight + 16
            radius: 10
            color: "transparent"
            border.color: Theme.surfaceHover

            ColumnLayout {
                id: changeColumn
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    HxIcon {
                        name: "file-text"
                        size: 15
                        tone: Theme.textSoft
                    }
                    Label {
                        objectName: "deskChangeTitle"
                        Layout.fillWidth: true
                        text: change.edited ? qsTr("%1 changed at line %2").arg(change.modelData.name).arg(change.modelData.line)
                                            : qsTr("%1 created").arg(change.modelData.name)
                        elide: Text.ElideMiddle
                        color: Theme.textSoft
                        font.pixelSize: Theme.fontSmall + 1
                    }
                    HxButton {
                        objectName: "deskChangeDetails"
                        visible: change.edited
                        kind: "quiet"
                        text: change.open ? qsTr("Hide") : qsTr("What changed")
                        onClicked: change.open = !change.open
                    }
                    HxButton {
                        objectName: "deskChangeShow"
                        kind: "quiet"
                        text: qsTr("Show")
                        onClicked: block.fileActions.open(change.modelData.path)
                    }
                    HxButton {
                        objectName: "deskChangeUndo"
                        visible: change.edited && !change.undone
                        kind: "quiet"
                        text: qsTr("Undo")
                        hint: qsTr("Put the file back as it was before this change")
                        onClicked: change.undone = block.fileActions.chat.desk.restore(change.modelData.path,
                                                                                       change.modelData.version)
                    }
                    Label {
                        objectName: "deskChangeUndone"
                        visible: change.undone
                        text: qsTr("Undone")
                        color: Theme.textDim
                        font.pixelSize: Theme.fontSmall
                    }
                }
                // Lo que quitó, tachado, y lo que puso.
                Label {
                    objectName: "deskChangeRemoved"
                    visible: change.open && (change.modelData.removed || "") !== ""
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: change.modelData.removed || ""
                    font.strikeout: true
                    color: Theme.textDim
                    textFormat: Text.PlainText
                }
                Label {
                    objectName: "deskChangeAdded"
                    visible: change.open
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: change.modelData.added || ""
                    color: Theme.text
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
