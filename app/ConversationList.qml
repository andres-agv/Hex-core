import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Lo de las conversaciones en la barra lateral: una nueva, las herramientas del
// agente, lo que sigue en marcha y las guardadas, con su buscador.
ColumnLayout {
    id: conversations
    required property ChatSession chat
    required property Watchers watchers
    // La salida de algo que sigue en marcha, para verla en el panel.
    signal logRequested(string path)
    spacing: 4

    HxDialog {
        id: confirmDelete
        objectName: "confirmDelete"
        // Sobre toda la ventana, no solo sobre la barra.
        parent: Overlay.overlay
        property var target: 0
        property string targetTitle: ""
        title: qsTr("Delete conversation")
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, (parent ? parent.width : 468) - 48)

        Label {
            width: confirmDelete.availableWidth
            text: qsTr("Delete “%1”? This cannot be undone.").arg(confirmDelete.targetTitle)
            wrapMode: Text.Wrap
        }

        footer: DialogButtonBox {
            HxButton {
                objectName: "confirmDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    conversations.chat.deleteConversation(confirmDelete.target)
                    confirmDelete.close()
                }
            }
            HxButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmDelete.close()
            }
        }
    }

    AgentToolsDialog {
        id: agentToolsDialog
        chat: conversations.chat
    }

    // Conversación nueva: una fila con su icono, como la de Ajustes.
    HxButton {
        id: newConversationRow
        objectName: "newConversation"
        kind: "quiet"
        align: Text.AlignLeft
        text: qsTr("New conversation")
        quietText: Theme.text
        leftPadding: 11 + 16 + 9
        Layout.fillWidth: true
        Layout.topMargin: 4
        enabled: conversations.chat.state === ChatSession.Ready
        onClicked: conversations.chat.newConversation()
        HxIcon {
            x: 11
            anchors.verticalCenter: parent.verticalCenter
            name: "plus"
            tone: newConversationRow.enabled ? Theme.text : Theme.textDim
        }
    }

    // En modo agente, las herramientas encendidas: se eligen en su
    // diálogo (el +, o cualquiera de ellas) y valen para todas las
    // conversaciones.
    ColumnLayout {
        objectName: "agentTools"
        visible: conversations.chat.mode === "agent"
        Layout.fillWidth: true
        Layout.topMargin: 8
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                Layout.fillWidth: true
                text: qsTr("Tools").toLocaleUpperCase()
                font.pixelSize: Theme.fontSmall - 1
                font.weight: Font.DemiBold
                font.letterSpacing: 1.4
                color: Theme.textDim
                leftPadding: 10
            }
            AbstractButton {
                id: chooseTools
                objectName: "agentToolsChoose"
                text: qsTr("Choose tools")
                implicitWidth: 26
                implicitHeight: 26
                Accessible.name: text
                ToolTip.text: text
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: agentToolsDialog.open()
                background: Rectangle {
                    radius: 8
                    color: chooseTools.hovered ? Theme.surfaceHover : "transparent"
                }
                contentItem: Item {
                    HxIcon {
                        anchors.centerIn: parent
                        name: "plus"
                        size: 15
                        tone: Theme.textSoft
                    }
                }
            }
        }
        Repeater {
            // Los temas encendidos, cada uno con cuántos permisos tiene.
            model: conversations.chat.agentCatalog.filter(tool => tool.within === "" && conversations.chat.agentTools.indexOf(tool.id) >= 0)
            AbstractButton {
                id: activeTool
                required property var modelData
                // De lo que cuelga del tema, cuánto hay encendido: el
                // número y no los nombres, que con un tema grande no caben.
                readonly property var options: conversations.chat.agentCatalog.filter(tool => tool.within === modelData.id)
                readonly property int active: options.filter(tool => conversations.chat.agentTools.indexOf(tool.id) >= 0).length
                readonly property string extras: options.length === 0 ? ""
                    : qsTr("%1 of %2 permissions on").arg(active).arg(options.length)
                objectName: "agentTool"
                Layout.fillWidth: true
                implicitHeight: activeRow.implicitHeight + 14
                text: modelData.title
                Accessible.name: extras === "" ? text : text + ", " + extras
                ToolTip.text: extras
                ToolTip.visible: hovered && extras !== ""
                ToolTip.delay: 600
                onClicked: agentToolsDialog.open()
                background: Rectangle {
                    radius: 8
                    color: activeTool.hovered ? Theme.surfaceHover : "transparent"
                }
                contentItem: Item {
                    RowLayout {
                        id: activeRow
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        HxIcon {
                            name: activeTool.modelData.icon
                            size: 16
                            tone: Theme.accent
                        }
                        Label {
                            text: activeTool.text
                            font.pixelSize: Theme.fontSize
                            color: Theme.text
                            elide: Text.ElideRight
                            Layout.maximumWidth: activeRow.width - 90
                        }
                        Item { Layout.fillWidth: true }
                        // Cuántos permisos del tema hay encendidos («2/3»):
                        // un número tenue al final de la fila, sin adorno.
                        Label {
                            objectName: "agentToolExtras"
                            visible: activeTool.options.length > 0
                            text: activeTool.active + "/" + activeTool.options.length
                            font.pixelSize: Theme.fontSmall
                            font.features: { "tnum": 1 }
                            color: activeTool.active > 0 ? Theme.textMuted : Theme.textDim
                            Accessible.name: activeTool.extras
                        }
                    }
                }
            }
        }
        Label {
            objectName: "agentToolsNone"
            visible: conversations.chat.agentTools.length === 0
            Layout.fillWidth: true
            leftPadding: 10
            text: qsTr("None turned on.")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
        }
    }

    RunningTasks {
        watchers: conversations.watchers
        Layout.fillWidth: true
        onLogRequested: path => conversations.logRequested(path)
    }

    HxField {
        id: search
        objectName: "conversationSearch"
        visible: conversations.chat.persistent && (saved.count > 0 || text !== "")
        placeholderText: qsTr("Search conversations")
        font.pixelSize: Theme.fontSmall
        padding: 5
        Layout.fillWidth: true
        Layout.topMargin: 10
        Layout.bottomMargin: 2
        onTextChanged: conversations.chat.conversationFilter = text
        Keys.onEscapePressed: text = ""
    }
    Label {
        visible: conversations.chat.persistent && saved.count === 0
        text: search.text !== "" ? qsTr("Nothing found.") : qsTr("No saved conversations yet.")
        font.pixelSize: Theme.fontSmall
        color: Theme.textDim
        leftPadding: 6
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    ListView {
        id: saved
        objectName: "conversations"
        visible: conversations.chat.persistent
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        model: conversations.chat.conversations
        ScrollBar.vertical: ScrollBar {}
        // Por fechas: Hoy, Ayer, los 7 días de antes…, con su nombre
        // pequeño, en mayúsculas espaciadas, encima.
        section.property: "period"
        section.delegate: Label {
            required property string section
            objectName: "conversationPeriod"
            width: ListView.view ? ListView.view.width : 0
            text: Helpers.periodName(section).toLocaleUpperCase()
            font.pixelSize: Theme.fontSmall - 1
            font.weight: Font.DemiBold
            font.letterSpacing: 1.4
            color: Theme.textDim
            leftPadding: 10
            topPadding: 14
            bottomPadding: 6
        }

        delegate: ConversationRow {
            chat: conversations.chat
            onDeleteRequested: (conversationId, title) => {
                confirmDelete.target = conversationId
                confirmDelete.targetTitle = title
                confirmDelete.open()
            }
        }
    }
    Item {
        visible: !conversations.chat.persistent
        Layout.fillHeight: true
    }
}
