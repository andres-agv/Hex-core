import QtQuick
import QtQuick.Controls
import HexCore.Backend

// Un fichero de texto en el panel lateral: Markdown pintado como en el chat,
// código con sus colores, o texto tal cual.
Item {
    id: view
    property string path: ""
    // "markdown", "code" o "text".
    property string kind: "text"
    property var loaded: ({ text: "", truncated: false, error: "" })
    function reload() {
        if (path !== "")
            loaded = FilePreview.text(path)
    }
    onPathChanged: reload()

    readonly property var pieces: kind === "markdown" ? Markdown.pieces(loaded.text, Theme.light, String(Theme.accent)) : []

    Component {
        id: textPiece
        AnswerText {
            piece: parent ? parent.piece : ({})
        }
    }
    Component {
        id: codePiece
        CodeBlock {
            piece: parent ? parent.piece : ({})
            maxWidth: parent ? parent.maxWidth : 0
            onSaveRequested: block => block.say("")
        }
    }

    Label {
        objectName: "panelTextError"
        anchors.centerIn: parent
        visible: view.loaded.error !== ""
        text: qsTr("This file could not be read: %1").arg(view.loaded.error)
        width: parent.width - 40
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        color: Theme.textMuted
    }
    Flickable {
        id: scroll
        anchors.fill: parent
        visible: view.loaded.error === ""
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // El código no se parte: si no cabe, se mueve de lado.
        contentWidth: view.kind === "code" ? Math.max(width, code.implicitWidth + 32) : width
        contentHeight: content.height
        ScrollBar.vertical: ScrollBar {}
        ScrollBar.horizontal: ScrollBar {}
        Column {
            id: content
            x: 16
            width: scroll.contentWidth - 32
            topPadding: 14
            bottomPadding: 20
            spacing: 12
            Label {
                objectName: "panelTruncated"
                visible: view.loaded.truncated
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Only the beginning is shown: the file is long.")
                font.pixelSize: Theme.fontSmall
                color: Theme.textMuted
            }
            // Markdown: los mismos trozos que una respuesta.
            Repeater {
                model: view.pieces.length
                Loader {
                    required property int index
                    readonly property var piece: view.pieces[index] || ({})
                    readonly property real maxWidth: parent.width
                    width: piece.code ? Math.min(implicitWidth, parent.width) : parent.width
                    sourceComponent: piece.code ? codePiece : textPiece
                }
            }
            // Código, con sus colores y sin partir las líneas.
            TextEdit {
                id: code
                objectName: "panelPlain"
                visible: view.kind === "code"
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.NoWrap
                textFormat: TextEdit.RichText
                text: view.kind === "code"
                    ? Markdown.highlight(view.loaded.text, FilePreview.language(view.path), Theme.light) : ""
                font.family: Qt.platform.os === "windows" ? "Consolas" : "DejaVu Sans Mono"
                font.pixelSize: 14
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
            }
            // Texto llano, tal cual.
            TextEdit {
                objectName: "panelPlain"
                visible: view.kind === "text"
                width: parent.width
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                text: view.kind === "text" ? view.loaded.text : ""
                font.family: code.font.family
                font.pixelSize: 14
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
            }
        }
    }
}
