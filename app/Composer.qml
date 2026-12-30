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
    // Ver lo que está generando el Estudio.
    signal studioRequested()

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

    // Enter mientras el modelo carga (se empezó a cargar al escribir): el
    // mensaje sale en cuanto esté listo.
    property bool sendWhenReady: false
    Connections {
        target: composerBox.chat
        function onStateChanged() {
            if (composerBox.chat.state === ChatSession.Ready && composerBox.sendWhenReady) {
                composerBox.sendWhenReady = false
                composerBox.submit()
            } else if (composerBox.chat.state !== ChatSession.Loading) {
                composerBox.sendWhenReady = false
            }
        }
    }

    function submit() {
        if (chat.state === ChatSession.Loading && input.text.trim() !== "") {
            sendWhenReady = true
            return
        }
        if (chat.state !== ChatSession.Ready || chat.aside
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
            .concat([qsTr("Documents") + " (*.pdf *.docx *.xlsx *.txt *.md *.csv *.json *.log *.zip)", qsTr("All files") + " (*)"])
        onAccepted: {
            composerBox.chat.wake()
            composerBox.attachRequested(selectedFiles)
        }
    }

    objectName: "composerBox"
    implicitHeight: composer.implicitHeight + 22

    radius: 18
    color: Theme.card
    border.width: 1
    // Esperando permiso: la pregunta va arriba, en la propia caja, que crece.
    // Hay algo escrito sin mandar.
    readonly property bool drafting: input.text.trim() !== "" || attachedImages.length > 0 || attachedDocuments.length > 0
    readonly property bool asking: chat.permission.tool !== undefined
    border.color: input.activeFocus ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45) : Theme.surfaceHover

    ColumnLayout {
        id: composer
        anchors.fill: parent
        anchors.margins: 10
        anchors.topMargin: 12
        spacing: 6

        PermissionCard {
            visible: composerBox.asking
            Layout.fillWidth: true
            asked: composerBox.chat.permission
            onAnswered: allowed => composerBox.chat.answerPermission(allowed)
        }
        Rectangle {
            visible: composerBox.asking
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            implicitHeight: 1
            color: Theme.hairline
        }

        // El Estudio está generando: aquí no se escribe hasta que acabe.
        RowLayout {
            objectName: "asideNotice"
            visible: composerBox.chat.aside
            Layout.fillWidth: true
            Layout.leftMargin: 6
            spacing: 8
            HxIcon {
                name: "clapperboard"
                size: 15
                tone: Theme.accent
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("The Studio is generating: you can write again when it finishes.")
                font.pixelSize: Theme.fontSmall + 1
                color: Theme.textSoft
                wrapMode: Text.Wrap
            }
            HxButton {
                objectName: "asideOpenStudio"
                kind: "quiet"
                font.pixelSize: Theme.fontSmall
                padding: 4
                text: qsTr("See it")
                onClicked: composerBox.studioRequested()
            }
        }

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
                    // El contexto entra en la cuenta: con otro modelo puede caber.
                    partial: composerBox.chat.contextLength >= 0
                             && composerBox.chat.readInParts(modelData)
                    removable: true
                    onRemoved: composerBox.documentRemoved(index)
                }
            }
        }

        // Lo que se escribe, arriba; debajo, el clip a la izquierda y, a la
        // derecha, el pensamiento y Enviar (o Parar).
        ScrollView {
            Layout.fillWidth: true
            Layout.maximumHeight: 200
            TextArea {
                id: input
                objectName: "input"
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
                leftPadding: 6
                rightPadding: 6
                topPadding: 4
                bottomPadding: 4
                // También mientras carga: se carga al empezar a escribir y se sigue escribiendo.
                enabled: !composerBox.chat.aside
                         && (composerBox.chat.state === ChatSession.Ready || composerBox.chat.state === ChatSession.Generating
                             || composerBox.chat.state === ChatSession.Loading)
                Keys.onReturnPressed: event => {
                    if (event.modifiers & Qt.ShiftModifier) event.accepted = false
                    else composerBox.submit()
                }
                Keys.onEnterPressed: composerBox.submit()
                // Un texto largo pegado de golpe no va como mensaje (puede no
                // caber en el contexto, y entonces el turno falla): se guarda y
                // se adjunta como documento, y aquí se queda lo que había. Se
                // reconoce por el salto de tamaño, venga el pegado de donde venga.
                property string before: ""
                onTextChanged: {
                    // En reposo, el modelo empieza a cargar con la primera letra.
                    if (text !== "")
                        composerBox.chat.wake()
                    if (text.length - before.length >= composerBox.chat.pasteLimit()) {
                        let head = 0
                        while (head < before.length && text[head] === before[head])
                            ++head
                        const pasted = text.substring(head, head + text.length - before.length)
                        const path = composerBox.chat.keepPastedText(pasted, qsTr("Pasted text"))
                        if (path !== "") {
                            const kept = before
                            text = kept
                            cursorPosition = Math.min(head, kept.length)
                            composerBox.attachRequested([Helpers.localFile(path)])
                            return
                        }
                    }
                    before = text
                }
            }
        }

        RowLayout {
            id: composerTools
            objectName: "composerTools"
            Layout.fillWidth: true
            spacing: 8

            // El clip: adjuntar archivos.
            AbstractButton {
                id: attachButton
                objectName: "attach"
                implicitWidth: 34
                implicitHeight: 34
                enabled: composerBox.chat.state === ChatSession.Ready && !composerBox.chat.aside
                // Documentos siempre; imágenes, solo con un modelo que ve.
                readonly property string hint: composerBox.chat.vision ? qsTr("Attach images, PDF, Word, Excel or text")
                                                           : qsTr("Attach PDF, Word, Excel or text")
                Accessible.name: hint
                ToolTip.text: hint
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: imageDialog.open()
                background: Rectangle {
                    radius: height / 2
                    color: attachButton.hovered && attachButton.enabled ? Theme.surfaceHover : "transparent"
                }
                contentItem: Item {
                    HxIcon {
                        anchors.centerIn: parent
                        name: "paperclip"
                        size: 18
                        tone: !attachButton.enabled ? Theme.textDim
                            : attachButton.hovered ? Theme.text : Theme.textSoft
                    }
                }
            }

            Item { Layout.fillWidth: true }

            // Modo agente: cómo pide permiso. Un escudo; con «Aceptar lo
            // seguro», el escudo con su marca y la palabra, del acento.
            AbstractButton {
                id: permissionsButton
                objectName: "permissionsMode"
                visible: composerBox.chat.mode === "agent"
                readonly property bool on: composerBox.settings.acceptSafe
                readonly property string hint: on ? qsTr("Permissions: accept the safe ones")
                                                  : qsTr("Permissions: always ask")
                implicitHeight: 34
                implicitWidth: on ? permissionsContent.implicitWidth + 20 : 34
                Accessible.name: hint
                ToolTip.text: hint
                ToolTip.visible: hovered && !permissionsMenu.visible
                ToolTip.delay: 600
                onClicked: permissionsMenu.visible ? permissionsMenu.close() : permissionsMenu.open()
                background: Rectangle {
                    radius: height / 2
                    color: permissionsButton.hovered || permissionsMenu.visible ? Theme.surfaceHover : "transparent"
                }
                contentItem: Item {
                    Row {
                        id: permissionsContent
                        anchors.centerIn: parent
                        spacing: 7
                        HxIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: permissionsButton.on ? "shield-check" : "shield"
                            size: 16
                            tone: permissionsButton.on ? Theme.accent : Theme.textMuted
                        }
                        Label {
                            objectName: "permissionsModeLabel"
                            visible: permissionsButton.on
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Automatic")
                            font.pixelSize: Theme.fontSmall + 1
                            color: Theme.accent
                        }
                    }
                }
                PopupCard {
                    id: permissionsMenu
                    objectName: "permissionsMenu"
                    x: permissionsButton.width - implicitWidth
                    y: -implicitHeight - 8
                    ColumnLayout {
                        spacing: 2
                        Label {
                            Layout.leftMargin: 10
                            Layout.topMargin: 4
                            Layout.bottomMargin: 2
                            text: qsTr("Permissions of the agent")
                            font.pixelSize: Theme.fontSmall
                            color: Theme.textDim
                        }
                        ChoiceRow {
                            objectName: "permissionsAsk"
                            Layout.fillWidth: true
                            text: qsTr("Always ask")
                            detail: qsTr("Every change waits for your yes.")
                            chosen: !composerBox.settings.acceptSafe
                            onClicked: { composerBox.settings.acceptSafe = false; permissionsMenu.close() }
                        }
                        ChoiceRow {
                            objectName: "permissionsSafe"
                            Layout.fillWidth: true
                            text: qsTr("Accept the safe ones")
                            detail: qsTr("Commands not marked in red and new files run on their own. Deleting, moving, closing programs, red commands and administrator ones still ask.")
                            chosen: composerBox.settings.acceptSafe
                            onClicked: { composerBox.settings.acceptSafe = true; permissionsMenu.close() }
                        }
                    }
                }
            }

            AbstractButton {
                id: thinkingButton
                objectName: "thinking"
                // Solo con un modelo que piensa: lo anuncia el motor.
                visible: composerBox.chat.canThink
                // Una píldora con el cerebro y el nivel elegido; apagado,
                // el cerebro solo en un círculo.
                readonly property bool on: composerBox.settings.thinking > 0
                readonly property string hint: qsTr("Thinking: %1").arg(composerBox.thinkingLevels[composerBox.settings.thinking])
                text: on ? composerBox.capitalized(composerBox.thinkingLevels[composerBox.settings.thinking]) : ""
                implicitHeight: 34
                implicitWidth: on ? pillContent.implicitWidth + 20 : 34
                Accessible.name: hint
                ToolTip.text: hint + ". " + qsTr("How much the model reasons before it answers")
                ToolTip.visible: hovered && !thinkingMenu.visible
                ToolTip.delay: 600
                onClicked: thinkingMenu.visible ? thinkingMenu.close()
                                                : thinkingMenu.open()
                background: Rectangle {
                    radius: height / 2
                    color: thinkingButton.hovered || thinkingMenu.visible ? Theme.surfaceHover : "transparent"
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
                            font.pixelSize: Theme.fontSmall + 1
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

            // Enviar: un círculo con la flecha, claro cuando hay algo que
            // enviar. Mientras responde, Parar en su sitio, con un cuadrado;
            // también mientras el mensaje espera a que el motor despierte.
            RoundAction {
                objectName: "send"
                visible: !stopButton.visible
                text: qsTr("Send")
                glyph: "arrow-up"
                enabled: composerBox.chat.state === ChatSession.Ready && !composerBox.chat.aside
                         && (input.text.trim() !== "" || composerBox.attachedImages.length > 0
                             || composerBox.attachedDocuments.length > 0)
                onClicked: composerBox.submit()
            }
            RoundAction {
                id: stopButton
                objectName: "stop"
                visible: composerBox.chat.state === ChatSession.Generating || composerBox.chat.waiting
                text: qsTr("Stop")
                stop: true
                onClicked: composerBox.chat.stop()
            }
        }
    }
}
