import QtQuick
import QtQuick.Controls
import HexCore.Backend

// Un bloque de código de la respuesta: en un recuadro de un tono distinto al de la
// ventana, sin borde, con sus colores, el lenguaje y para copiarlo o guardarlo.
Rectangle {
    id: block
    objectName: "codeBlock"
    // El trozo de `Markdown.pieces`: el código, su HTML y su lenguaje.
    property var piece: ({})
    // Lo más que puede medir: el ancho de la columna.
    property real maxWidth: 0
    // Pide guardar el código; quien lo guarda llama a `say` con lo que pasó.
    signal saveRequested(var block)
    property string note: ""
    color: Theme.codeBackground
    radius: Theme.radius
    // Tan ancho como su línea más larga, sin pasar de la columna; nunca
    // tan estrecho que no quepa la cabecera.
    implicitWidth: Math.min(maxWidth,
                            Math.max(400, Math.ceil(codeMetrics.advanceWidth("0") * (piece.columns || 0)) + 34))
    implicitHeight: blockColumn.implicitHeight

    FontMetrics {
        id: codeMetrics
        font.family: Qt.platform.os === "windows" ? "Consolas" : "DejaVu Sans Mono"
        font.pixelSize: 14
    }

    Timer {
        id: noteTimer
        interval: 2500
        onTriggered: block.note = ""
    }
    function say(text) {
        note = text
        noteTimer.restart()
    }

    Column {
        id: blockColumn
        width: parent.width
        Item {
            width: parent.width
            height: 34
            Label {
                objectName: "codeLanguage"
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: block.piece.language || ""
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Label {
                    objectName: "codeNote"
                    visible: block.note !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    rightPadding: 6
                    text: block.note
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textMuted
                    elide: Text.ElideMiddle
                    width: Math.min(implicitWidth, block.width - 220)
                }
                HxButton {
                    objectName: "copyCode"
                    kind: "quiet"
                    padding: 3
                    leftPadding: 8
                    rightPadding: 8
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Copy")
                    hint: qsTr("Copy this code")
                    onClicked: {
                        Markdown.copy(block.piece.text)
                        block.say(qsTr("Copied"))
                    }
                }
                HxButton {
                    objectName: "saveCode"
                    kind: "quiet"
                    padding: 3
                    leftPadding: 8
                    rightPadding: 8
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Save…")
                    hint: qsTr("Save this code to a file")
                    onClicked: block.saveRequested(block)
                }
            }
        }
        TextEdit {
            objectName: "codeText"
            width: parent.width
            leftPadding: 14
            rightPadding: 14
            bottomPadding: 12
            text: block.piece.html || ""
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.RichText
            font: codeMetrics.font
            color: Theme.text
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentText
        }
    }
}
