import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Una conversación guardada en la barra lateral: su título (que se cambia
// con doble clic o el lápiz), dónde salió lo buscado, la chincheta para
// anclarla arriba de la lista y el botón de borrar.
ItemDelegate {
    id: row
    objectName: "conversationRow"
    required property var conversationId
    required property string title
    required property string snippet
    required property bool pinned
    // Con el título a la vista para cambiarlo.
    property bool editing: false
    required property ChatSession chat
    // Pide borrarla (quien la enseña pregunta antes).
    signal deleteRequested(var conversationId, string title)
    width: ListView.view.width
    padding: 4
    leftPadding: 10
    highlighted: conversationId === row.chat.currentConversation
    // Mientras carga o responde no se cambia de conversación.
    enabled: row.chat.state !== ChatSession.Loading && row.chat.state !== ChatSession.Generating
    onClicked: if (!editing) row.chat.openConversation(conversationId)
    onDoubleClicked: editing = true

    background: Rectangle {
        radius: Theme.radius
        color: row.highlighted || row.hovered ? Theme.surface : "transparent"
    }
    contentItem: RowLayout {
        spacing: 2
        ColumnLayout {
            spacing: 1
            Layout.fillWidth: true
            Label {
                visible: !row.editing
                text: row.title
                elide: Text.ElideRight
                font.pixelSize: Theme.fontList
                // Mientras carga o responde, algo más apagadas pero legibles.
                color: !row.enabled ? Theme.textSoft : Theme.text
                Layout.fillWidth: true
            }
            // Intro (o salir del campo) lo guarda; Esc lo deja como estaba.
            HxField {
                id: renameField
                objectName: "renameField"
                visible: row.editing
                padding: 3
                leftPadding: 6
                Layout.fillWidth: true
                onVisibleChanged: if (visible) {
                    text = row.title
                    selectAll()
                    forceActiveFocus()
                }
                onEditingFinished: {
                    if (!row.editing)
                        return
                    row.editing = false
                    row.chat.renameConversation(row.conversationId, text)
                }
                Keys.onEscapePressed: row.editing = false
            }
            // En una búsqueda: dónde salió lo buscado.
            Label {
                objectName: "conversationSnippet"
                visible: row.snippet !== "" && !row.editing
                text: row.snippet
                elide: Text.ElideRight
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
                Layout.fillWidth: true
            }
        }
        // Anclarla arriba de la lista, o soltarla.
        AbstractButton {
            id: pinButton
            objectName: "pinConversation"
            visible: !row.editing
            opacity: row.hovered || row.highlighted ? 1 : 0
            hoverEnabled: true
            padding: 5
            Accessible.name: row.pinned ? qsTr("Unpin") : qsTr("Pin")
            ToolTip.text: Accessible.name
            ToolTip.visible: hovered
            ToolTip.delay: 600
            background: Rectangle {
                radius: Theme.radius
                color: pinButton.hovered ? Theme.surfaceHover : "transparent"
            }
            contentItem: HxIcon {
                name: row.pinned ? "pin-off" : "pin"
                size: 14
                tone: pinButton.hovered ? Theme.text : Theme.textSoft
            }
            onClicked: row.chat.pinConversation(row.conversationId, !row.pinned)
        }
        HxButton {
            objectName: "renameConversation"
            kind: "quiet"
            text: "✎"
            font.pixelSize: Theme.fontSmall
            padding: 4
            leftPadding: 6
            rightPadding: 6
            hint: qsTr("Rename")
            visible: !row.editing
            opacity: row.hovered || row.highlighted ? 1 : 0
            onClicked: row.editing = true
        }
        HxButton {
            objectName: "deleteConversation"
            kind: "quiet"
            text: "✕"
            font.pixelSize: Theme.fontSmall
            padding: 4
            leftPadding: 6
            rightPadding: 6
            hint: qsTr("Delete")
            visible: !row.editing
            // Solo se enseña en la fila por la que pasa el ratón.
            opacity: row.hovered || row.highlighted ? 1 : 0
            onClicked: {
                row.deleteRequested(row.conversationId, row.title)
            }
        }
    }
}
