import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Una herramienta del agente va a cambiar algo y pide permiso: se enseña qué
// tocaría, cosa por cosa con lo que ocupa, y no se hace nada hasta que la
// persona acepta. Cerrarlo de cualquier otra forma es decir que no.
HxDialog {
    id: dialog
    required property ChatSession chat
    readonly property var asked: chat.permission
    readonly property var items: asked.items || []
    // Ya se contestó con un botón: al cerrarse no hay que decir que no.
    property bool answered: false

    objectName: "permissionDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, (parent ? parent.width : 688) - 48)
    closePolicy: Popup.CloseOnEscape
    // Sin papelera: lo que se acepte no se puede recuperar.
    readonly property bool permanent: asked.permanent === true
    title: permanent ? qsTr("Delete for good?") : qsTr("Move to the recycle bin?")

    onAskedChanged: {
        if (asked.tool !== undefined && !visible) {
            answered = false
            open()
        } else if (asked.tool === undefined && visible) {
            // El turno se paró: ya no hay nada que contestar.
            answered = true
            close()
        }
    }
    onClosed: if (!answered) chat.answerPermission(false)

    ColumnLayout {
        width: dialog.availableWidth
        spacing: 10
        Label {
            Layout.fillWidth: true
            objectName: "permissionWarning"
            text: dialog.permanent
                  ? qsTr("The agent wants to delete this for good. It does not go to the recycle bin and cannot be restored.")
                  : qsTr("The agent wants to send this to the recycle bin. You can restore it from there.")
            wrapMode: Text.Wrap
            color: dialog.permanent ? Theme.danger : Theme.textSoft
        }
        ListView {
            id: list
            objectName: "permissionItems"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 280)
            clip: true
            spacing: 2
            model: dialog.items
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: list.width - 12
                spacing: 10
                HxIcon {
                    name: modelData.folder ? "hard-drive" : "save"
                    size: 14
                    tone: Theme.textDim
                }
                Label {
                    objectName: "permissionPath"
                    Layout.fillWidth: true
                    text: modelData.path
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.text
                }
                Label {
                    text: modelData.folder ? qsTr("%1 · %L2 files").arg(modelData.size).arg(modelData.files)
                                           : modelData.size
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.textSoft
                }
            }
        }
        Label {
            objectName: "permissionTotal"
            Layout.fillWidth: true
            text: qsTr("In total: %1").arg(dialog.asked.total || "")
            font.weight: Font.DemiBold
            color: Theme.text
        }
    }

    footer: DialogButtonBox {
        HxButton {
            objectName: "permissionAllow"
            text: dialog.permanent ? qsTr("Delete for good") : qsTr("Move to the recycle bin")
            DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
            onClicked: {
                dialog.answered = true
                dialog.chat.answerPermission(true)
                dialog.close()
            }
        }
        HxButton {
            objectName: "permissionDeny"
            text: dialog.permanent ? qsTr("Do not delete anything") : qsTr("Do not move anything")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            onClicked: dialog.close()
        }
    }
}
