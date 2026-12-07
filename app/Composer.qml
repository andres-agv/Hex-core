import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import HexCore.Backend

// La caja de escritura: los adjuntos del mensaje siguiente, lo que se
// escribe, cuánto se deja pensar al modelo y Enviar (o Parar).
Rectangle {
    id: composerBox
    required property ChatSession chat
    required property AppSettings settings
    // Las imágenes y los documentos que acompañarán al mensaje siguiente (URL).
    property var attachedImages: []
    property var attachedDocuments: []
    signal attachRequested(var urls)
    signal imageRemoved(int index)
    signal documentRemoved(int index)
    // Se envió el mensaje: quien guarda los adjuntos los vacía.
    signal sent()

    // Cuánto se deja pensar al modelo, de nada a todo: el índice es el nivel.
    readonly property var thinkingLevels: [qsTr("Off"), qsTr("Light"), qsTr("Moderate"), qsTr("Extreme")]
    // Lo mismo, para elegir: cada nivel con lo que supone.
    readonly property var thinkingChoices: [
        { name: qsTr("Without thinking"), detail: qsTr("Answers straight away.") },
        { name: capitalized(thinkingLevels[1]), detail: qsTr("Reasons a little before answering.") },
        { name: capitalized(thinkingLevels[2]), detail: qsTr("Reasons calmly; takes a while longer.") },
        { name: capitalized(thinkingLevels[3]), detail: qsTr("Reasons in depth, for hard problems; takes much longer.") }
    ]

    function capitalized(text) {
        return text.charAt(0).toUpperCase() + text.slice(1)
    }

    function submit() {
        if (chat.state !== ChatSession.Ready
                || (input.text.trim() === "" && attachedImages.length === 0 && attachedDocuments.length === 0))
            return
        chat.send(input.text, attachedImages, attachedDocuments, settings.webAllowed && chat.webAvailable)
        input.clear()
        sent()
    }

    FileDialog {
        id: imageDialog
        title: qsTr("Choose files")
        fileMode: FileDialog.OpenFiles
        nameFilters: (composerBox.chat.vision ? [qsTr("Images") + " (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"] : [])
            .concat([qsTr("Documents") + " (*.pdf *.txt *.md *.csv *.json *.log)", qsTr("All files") + " (*)"])
        onAccepted: composerBox.attachRequested(selectedFiles)
    }

    objectName: "composerBox"
    Layout.preferredHeight: composer.implicitHeight + 16

    radius: 14
    color: Theme.surface
    border.width: input.activeFocus ? 1 : 0
    border.color: Theme.hairline

    ColumnLayout {
        id: composer
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // Las imágenes elegidas para el mensaje siguiente.
        Flow {
            visible: composerBox.attachedImages.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 4
            spacing: 10
            Repeater {
                model: composerBox.attachedImages
                Row {
                    id: chosen
                    required property string modelData
                    required property int index
                    spacing: 6
                    Image {
                        source: chosen.modelData
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: 112
                        height: 56
                        width: implicitHeight > 0 ? 56 * implicitWidth / implicitHeight : 56
                    }
                    Label {
                        objectName: "attachmentName"
                        anchors.verticalCenter: parent.verticalCenter
                        text: Helpers.fileName(chosen.modelData)
                        elide: Text.ElideMiddle
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textSoft
                        width: Math.min(implicitWidth, 180)
                    }
                    HxButton {
                        objectName: "removeAttachment"
                        anchors.verticalCenter: parent.verticalCenter
                        kind: "quiet"
                        text: "✕"
                        font.pixelSize: Theme.fontSmall
                        padding: 4
                        leftPadding: 6
                        rightPadding: 6
                        hint: qsTr("Remove image")
                        onClicked: composerBox.imageRemoved(chosen.index)
                    }
                }
            }
        }

        // Y los documentos.
        Flow {
            visible: composerBox.attachedDocuments.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 4
            spacing: 8
            Repeater {
                model: composerBox.attachedDocuments
                DocumentChip {
                    required property string modelData
                    required property int index
                    objectName: "attachedDocument"
                    color: Theme.window
                    name: Helpers.fileName(modelData)
                    removable: true
                    onRemoved: composerBox.documentRemoved(index)
                }
            }
        }

        // Una sola fila (el +, lo que se escribe, el pensamiento y
        // Enviar) mientras el texto quepa en ella; si no cabe, o
        // lleva saltos de línea, el texto arriba y los botones abajo.
        TextMetrics {
            id: inputMetrics
            font: input.font
            text: input.text
        }
        GridLayout {
            id: composerGrid
            readonly property real sideWidth: plusButton.implicitWidth
                                              + (thinkingButton.visible ? thinkingButton.implicitWidth + columnSpacing : 0)
                                              + sendCell.implicitWidth + 2 * columnSpacing + 24
            readonly property bool expanded: input.text.indexOf("\n") >= 0
                                             || inputMetrics.advanceWidth > width - sideWidth
            objectName: "composerGrid"
            Layout.fillWidth: true
            columns: 4
            rowSpacing: 4
            columnSpacing: 8

            // El +: adjuntar archivos.
            AbstractButton {
                id: plusButton
                objectName: "attach"
                Layout.row: composerGrid.expanded ? 1 : 0
                Layout.column: 0
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 34
                implicitHeight: 34
                enabled: composerBox.chat.state === ChatSession.Ready
                // Documentos siempre; imágenes, solo con un modelo que ve.
                readonly property string hint: composerBox.chat.vision ? qsTr("Attach images, PDF or text")
                                                           : qsTr("Attach PDF or text")
                Accessible.name: hint
                ToolTip.text: hint
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: imageDialog.open()
                background: Rectangle {
                    radius: height / 2
                    color: plusButton.hovered && plusButton.enabled ? Theme.surfaceHover : "transparent"
                }
                contentItem: Item {
                    // Una cruz dibujada, para que quede centrada con cualquier letra.
                    Rectangle {
                        anchors.centerIn: parent
                        width: 14
                        height: 1.6
                        radius: 1
                        color: plusButton.enabled ? Theme.textSoft : Theme.textDim
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 1.6
                        height: 14
                        radius: 1
                        color: plusButton.enabled ? Theme.textSoft : Theme.textDim
                    }
                }
            }

            ScrollView {
                Layout.row: 0
                Layout.column: composerGrid.expanded ? 0 : 1
                Layout.columnSpan: composerGrid.expanded ? 4 : 1
                Layout.fillWidth: true
                Layout.maximumHeight: 160
                Layout.alignment: Qt.AlignVCenter
                TextArea {
                    id: input
                    objectName: "input"
                    // Corto, para que quepa en la fila: un texto de ayuda que se
                    // parta también hace crecer la caja.
                    placeholderText: qsTr("Write a message")
                    ToolTip.text: qsTr("Enter sends, Shift+Enter adds a line.")
                    ToolTip.visible: inputHover.hovered && text === ""
                    ToolTip.delay: 1200
                    HoverHandler { id: inputHover }
                    placeholderTextColor: Theme.textDim
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: Theme.fontChat
                    color: Theme.text
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                    background: null
                    leftPadding: composerGrid.expanded ? 6 : 2
                    enabled: composerBox.chat.state === ChatSession.Ready || composerBox.chat.state === ChatSession.Generating
                    Keys.onReturnPressed: event => {
                        if (event.modifiers & Qt.ShiftModifier) event.accepted = false
                        else composerBox.submit()
                    }
                    Keys.onEnterPressed: composerBox.submit()
                }
            }

            Item {
                visible: composerGrid.expanded
                Layout.row: 1
                Layout.column: 1
                Layout.fillWidth: true
            }

            AbstractButton {
                id: thinkingButton
                objectName: "thinking"
                Layout.row: composerGrid.expanded ? 1 : 0
                Layout.column: 2
                Layout.alignment: Qt.AlignVCenter
                // Solo con un modelo que piensa: lo anuncia el motor.
                visible: composerBox.chat.canThink
                // Una píldora con el cerebro y el nivel elegido; apagado,
                // el cerebro solo en un círculo.
                readonly property bool on: composerBox.settings.thinking > 0
                readonly property string hint: qsTr("Thinking: %1").arg(composerBox.thinkingLevels[composerBox.settings.thinking])
                text: on ? composerBox.capitalized(composerBox.thinkingLevels[composerBox.settings.thinking]) : ""
                implicitHeight: 32
                implicitWidth: on ? pillContent.implicitWidth + 24 : 32
                Accessible.name: hint
                ToolTip.text: hint + ". " + qsTr("How much the model reasons before it answers")
                ToolTip.visible: hovered && !thinkingMenu.visible
                ToolTip.delay: 600
                onClicked: thinkingMenu.visible ? thinkingMenu.close()
                                                : thinkingMenu.open()
                background: Rectangle {
                    radius: height / 2
                    color: thinkingButton.hovered || thinkingMenu.visible ? Theme.surfaceHover : Theme.window
                }
                contentItem: Item {
                    Row {
                        id: pillContent
                        anchors.centerIn: parent
                        spacing: 7
                        BrainIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            tone: thinkingButton.on ? Theme.accent : Theme.textMuted
                        }
                        Label {
                            objectName: "thinkingLevel"
                            visible: thinkingButton.on
                            anchors.verticalCenter: parent.verticalCenter
                            text: thinkingButton.text
                            font.pixelSize: Theme.fontSmall
                            color: Theme.accent
                        }
                    }
                }
                PopupCard {
                    id: thinkingMenu
                    objectName: "thinkingMenu"
                    x: thinkingButton.width - implicitWidth
                    y: -implicitHeight - 8
                    ColumnLayout {
                        spacing: 2
                        Label {
                            Layout.leftMargin: 10
                            Layout.topMargin: 4
                            Layout.bottomMargin: 2
                            text: qsTr("Thinking before answering")
                            font.pixelSize: Theme.fontSmall
                            color: Theme.textDim
                        }
                        Repeater {
                            model: composerBox.thinkingChoices
                            ChoiceRow {
                                required property var modelData
                                required property int index
                                objectName: "thinkingChoice"
                                Layout.fillWidth: true
                                text: modelData.name
                                detail: modelData.detail
                                chosen: composerBox.settings.thinking === index
                                onClicked: {
                                    composerBox.settings.thinking = index
                                    thinkingMenu.close()
                                }
                            }
                        }
                    }
                }
            }

            Row {
                id: sendCell
                Layout.row: composerGrid.expanded ? 1 : 0
                Layout.column: 3
                Layout.alignment: Qt.AlignVCenter
                HxButton {
                    objectName: "send"
                    visible: composerBox.chat.state !== ChatSession.Generating
                    kind: "accent"
                    text: qsTr("Send")
                    enabled: composerBox.chat.state === ChatSession.Ready
                             && (input.text.trim() !== "" || composerBox.attachedImages.length > 0
                                 || composerBox.attachedDocuments.length > 0)
                    onClicked: composerBox.submit()
                }
                HxButton {
                    objectName: "stop"
                    visible: composerBox.chat.state === ChatSession.Generating
                    text: qsTr("Stop")
                    onClicked: composerBox.chat.stop()
                }
            }
        }
    }
}
