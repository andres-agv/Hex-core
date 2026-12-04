import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Chat mínimo para ejercitar el núcleo. El diseño visual está por hacer.
ApplicationWindow {
    id: window

    required property ChatSession chat
    required property bool configured
    // Por qué no se guardan las conversaciones, si no se pudo abrir el fichero.
    required property string storageError
    // Las imágenes que acompañarán al mensaje siguiente (URL), en su orden.
    property var attachedImages: []

    width: 960
    height: 640
    visible: true
    title: "Hex-core " + Qt.application.version

    function statusText() {
        if (!configured)
            return qsTr("No engine or model given. Start with --runtime and --model.")
        switch (chat.state) {
        case ChatSession.Loading: return qsTr("Loading the model…")
        case ChatSession.Ready: return qsTr("Ready")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Error: %1").arg(chat.error)
        }
        return ""
    }

    function noteText(note) {
        switch (note) {
        case "": return ""
        case "cancelled": return qsTr("Stopped.")
        case "max_tokens": return qsTr("Cut off: it reached the answer length limit.")
        case "context_full": return qsTr("Cut off: the context is full.")
        }
        return qsTr("Error: %1").arg(note)
    }

    function submit() {
        if (chat.state !== ChatSession.Ready || (input.text.trim() === "" && attachedImages.length === 0))
            return
        chat.send(input.text, attachedImages)
        input.clear()
        attachedImages = []
    }

    // La lista se sustituye entera: es lo que avisa a quien la enseña.
    function attach(urls) {
        const images = []
        for (let i = 0; i < attachedImages.length; ++i)
            images.push(attachedImages[i])
        for (let i = 0; i < urls.length; ++i) {
            const url = urls[i].toString()
            if (images.indexOf(url) < 0)
                images.push(url)
        }
        attachedImages = images
    }

    function detach(index) {
        const images = []
        for (let i = 0; i < attachedImages.length; ++i)
            if (i !== index)
                images.push(attachedImages[i])
        attachedImages = images
    }

    FileDialog {
        id: imageDialog
        title: qsTr("Choose images")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Images") + " (*.png *.jpg *.jpeg *.bmp *.gif)"]
        onAccepted: window.attach(selectedFiles)
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            Label {
                objectName: "status"
                text: window.statusText()
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Label {
                objectName: "modelInfo"
                visible: chat.architecture !== ""
                text: (chat.vision ? qsTr("%1 · vision") : qsTr("%1 · text only")).arg(chat.architecture)
                      + " · " + qsTr("context %1 / %2").arg(chat.contextUsed).arg(chat.contextLength)
                      + (chat.tokensPerSecond > 0
                         ? " · " + qsTr("%1 tok/s").arg(chat.tokensPerSecond.toFixed(1)) : "")
            }
            ToolButton {
                objectName: "newConversation"
                text: qsTr("New conversation")
                enabled: chat.state === ChatSession.Ready
                onClicked: chat.newConversation()
            }
        }
    }

    Dialog {
        id: confirmDelete
        objectName: "confirmDelete"
        property var target: 0
        property string targetTitle: ""
        title: qsTr("Delete conversation")
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, window.width - 48)

        Label {
            width: confirmDelete.availableWidth
            text: qsTr("Delete “%1”? This cannot be undone.").arg(confirmDelete.targetTitle)
            wrapMode: Text.Wrap
        }

        footer: DialogButtonBox {
            Button {
                objectName: "confirmDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    chat.deleteConversation(confirmDelete.target)
                    confirmDelete.close()
                }
            }
            Button {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmDelete.close()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        // Las conversaciones guardadas. Sin almacén no se enseña.
        ColumnLayout {
            visible: chat.persistent
            Layout.preferredWidth: 240
            Layout.maximumWidth: 240
            Layout.fillHeight: true
            spacing: 6

            Label {
                text: qsTr("Conversations")
                font.bold: true
            }
            Label {
                visible: saved.count === 0
                text: qsTr("No saved conversations yet.")
                font.italic: true
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            ListView {
                id: saved
                objectName: "conversations"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: chat.conversations
                ScrollBar.vertical: ScrollBar {}

                delegate: ItemDelegate {
                    id: row
                    objectName: "conversationRow"
                    required property var conversationId
                    required property string title
                    width: ListView.view.width
                    highlighted: conversationId === chat.currentConversation
                    // Mientras carga o responde no se cambia de conversación.
                    enabled: chat.state !== ChatSession.Loading && chat.state !== ChatSession.Generating
                    onClicked: chat.openConversation(conversationId)

                    contentItem: RowLayout {
                        spacing: 4
                        Label {
                            text: row.title
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        ToolButton {
                            objectName: "deleteConversation"
                            text: "\u2715"
                            Accessible.name: qsTr("Delete")
                            ToolTip.text: qsTr("Delete")
                            ToolTip.visible: hovered
                            onClicked: {
                                confirmDelete.target = row.conversationId
                                confirmDelete.targetTitle = row.title
                                confirmDelete.open()
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Label {
                objectName: "storageError"
                visible: window.storageError !== ""
                text: qsTr("Conversations are not being saved: %1").arg(window.storageError)
                font.italic: true
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Label {
                objectName: "trimmed"
                visible: chat.trimmedMessages > 0
                text: qsTr("Older messages no longer sent to the model, to fit its context: %1").arg(chat.trimmedMessages)
                font.italic: true
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            ListView {
                id: list
                objectName: "messages"

                // Soltar ficheros de imagen sobre la conversación los adjunta.
                DropArea {
                    anchors.fill: parent
                    enabled: chat.vision
                    onDropped: drop => {
                        if (drop.hasUrls && drop.urls.length > 0) {
                            window.attach(drop.urls)
                            drop.accept()
                        }
                    }
                }
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 10
                model: chat.messages
                onCountChanged: positionViewAtEnd()
                onContentHeightChanged: if (chat.state === ChatSession.Generating) positionViewAtEnd()
                ScrollBar.vertical: ScrollBar {}

                delegate: Column {
                    id: entry
                    required property string role
                    required property string text
                    required property string note
                    required property var images
                    width: ListView.view.width - 16
                    spacing: 2

                    Label {
                        id: who
                        text: entry.role === "user" ? qsTr("You") : qsTr("Model")
                        font.bold: true
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        visible: entry.images.length > 0
                        Repeater {
                            model: entry.images
                            Image {
                                required property string modelData
                                objectName: "messageImage"
                                source: modelData
                                asynchronous: true
                                fillMode: Image.PreserveAspectFit
                                // Sin agrandar una imagen pequeña ni decodificar entera una enorme.
                                sourceSize.width: 720
                                width: Math.min(entry.images.length > 1 ? 220 : 360, entry.width, implicitWidth)
                                height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0
                            }
                        }
                    }
                    TextEdit {
                        width: parent.width
                        visible: entry.text !== "" || entry.images.length === 0
                        text: entry.text
                        wrapMode: TextEdit.Wrap
                        readOnly: true
                        selectByMouse: true
                        textFormat: TextEdit.PlainText
                        color: who.color
                    }
                    Label {
                        visible: entry.note !== ""
                        text: window.noteText(entry.note)
                        font.italic: true
                        wrapMode: Text.Wrap
                        width: parent.width
                    }
                }
            }

            // Las imágenes elegidas para el mensaje siguiente.
            Flow {
                visible: window.attachedImages.length > 0
                Layout.fillWidth: true
                spacing: 12
                Repeater {
                    model: window.attachedImages
                    Row {
                        id: chosen
                        required property string modelData
                        required property int index
                        spacing: 6
                        Image {
                            source: chosen.modelData
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            sourceSize.height: 128
                            height: 64
                            width: implicitHeight > 0 ? 64 * implicitWidth / implicitHeight : 64
                        }
                        Label {
                            objectName: "attachmentName"
                            anchors.verticalCenter: parent.verticalCenter
                            text: decodeURIComponent(chosen.modelData.split("/").pop())
                            elide: Text.ElideMiddle
                            width: Math.min(implicitWidth, 200)
                        }
                        ToolButton {
                            objectName: "removeAttachment"
                            anchors.verticalCenter: parent.verticalCenter
                            text: "✕"
                            Accessible.name: qsTr("Remove image")
                            ToolTip.text: qsTr("Remove image")
                            ToolTip.visible: hovered
                            onClicked: window.detach(chosen.index)
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Button {
                    objectName: "attach"
                    // Solo con un modelo que ve.
                    visible: chat.vision
                    text: qsTr("Attach images")
                    enabled: chat.state === ChatSession.Ready
                    onClicked: imageDialog.open()
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.maximumHeight: 140
                    TextArea {
                        id: input
                        objectName: "input"
                        placeholderText: qsTr("Write a message. Enter sends, Shift+Enter adds a line.")
                        wrapMode: TextEdit.Wrap
                        enabled: chat.state === ChatSession.Ready || chat.state === ChatSession.Generating
                        Keys.onReturnPressed: event => {
                            if (event.modifiers & Qt.ShiftModifier) event.accepted = false
                            else window.submit()
                        }
                        Keys.onEnterPressed: window.submit()
                    }
                }
                Button {
                    objectName: "send"
                    visible: chat.state !== ChatSession.Generating
                    text: qsTr("Send")
                    enabled: chat.state === ChatSession.Ready
                             && (input.text.trim() !== "" || window.attachedImages.length > 0)
                    onClicked: window.submit()
                }
                Button {
                    objectName: "stop"
                    visible: chat.state === ChatSession.Generating
                    text: qsTr("Stop")
                    onClicked: chat.stop()
                }
            }
        }
    }
}
