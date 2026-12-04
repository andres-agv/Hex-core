import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Chat mínimo para ejercitar el núcleo. El diseño visual está por hacer.
ApplicationWindow {
    id: window

    required property ChatSession chat
    required property bool configured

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
        if (chat.state !== ChatSession.Ready || input.text.trim() === "")
            return
        chat.send(input.text)
        input.clear()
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

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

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
                width: ListView.view.width - 16
                spacing: 2

                Label {
                    id: who
                    text: entry.role === "user" ? qsTr("You") : qsTr("Model")
                    font.bold: true
                }
                TextEdit {
                    width: parent.width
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

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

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
                enabled: chat.state === ChatSession.Ready && input.text.trim() !== ""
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
