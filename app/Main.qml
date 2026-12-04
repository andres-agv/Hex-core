import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Shapes
import HexCore.Backend

// La ventana: una barra lateral y, a su derecha, la conversación o los ajustes.
// Con los ajustes abiertos la barra lateral pasa a ser su menú de secciones.
ApplicationWindow {
    id: window

    required property ChatSession chat
    required property AppSettings settings
    // Por qué no se guardan las conversaciones, si no se pudo abrir el fichero.
    required property string storageError
    // Las imágenes que acompañarán al mensaje siguiente (URL), en su orden.
    property var attachedImages: []
    // Se enseñan los ajustes en vez de la conversación, y qué sección.
    property bool showSettings: false
    // La barra lateral se puede plegar para dejar todo el ancho a la conversación.
    property bool sidebarOpen: true
    property int settingsSection: 0

    // Las secciones de los ajustes, en el orden de SettingsView. Las que aún no
    // existen se enseñan apagadas, para que se vea adónde irán.
    readonly property var sections: [
        { name: qsTr("Engine and model"), ready: true },
        { name: qsTr("Conversation"), ready: true },
        { name: qsTr("Interface"), ready: true },
        { name: qsTr("Data"), ready: true },
        { name: qsTr("Tools"), ready: false },
        { name: qsTr("External access"), ready: false }
    ]

    width: 1040
    height: 680
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    title: "Hex-core " + Qt.application.version
    color: Theme.window

    // Lo que no se dibuja a mano (diálogos, barras de desplazamiento, cajas de
    // número) toma de aquí los colores del tema.
    palette.window: Theme.window
    palette.windowText: Theme.text
    palette.base: Theme.surface
    palette.alternateBase: Theme.surfaceHover
    palette.text: Theme.text
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.brightText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentText
    palette.placeholderText: Theme.textDim
    palette.toolTipBase: Theme.surfaceHover
    palette.toolTipText: Theme.text
    palette.light: Theme.surfaceHover
    palette.midlight: Theme.surfaceHover
    palette.mid: Theme.hairline
    palette.dark: Theme.sidebar
    palette.shadow: "#000000"

    function statusText() {
        if (!settings.configured)
            return qsTr("No engine or model chosen. Open Settings.")
        switch (chat.state) {
        case ChatSession.Loading: return qsTr("Loading the model…")
        case ChatSession.Ready: return qsTr("Ready")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Error: %1").arg(chat.error)
        }
        return ""
    }

    // Cuánto se deja pensar al modelo, de nada a mucho: el índice es el nivel.
    readonly property var thinkingLevels: [qsTr("Off"), qsTr("Low"), qsTr("Medium"), qsTr("High")]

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

    // El dibujo del botón que pliega y despliega la barra: una ventana con su
    // barra a la izquierda.
    component SidebarButton: HxButton {
        id: toggle
        kind: "quiet"
        padding: 7
        leftPadding: 8
        rightPadding: 8
        contentItem: Item {
            implicitWidth: 18
            implicitHeight: 18
            Rectangle {
                anchors.centerIn: parent
                width: 18
                height: 14
                radius: 3.5
                color: "transparent"
                border.width: 1.5
                border.color: toggle.hovered ? Theme.text : Theme.textSoft
                Rectangle {
                    x: 4.5
                    y: 3.5
                    width: 1.5
                    height: 7
                    radius: 1
                    color: parent.border.color
                }
            }
        }
    }

    FileDialog {
        id: imageDialog
        title: qsTr("Choose images")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Images") + " (*.png *.jpg *.jpeg *.bmp *.gif)"]
        onAccepted: window.attach(selectedFiles)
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
            HxButton {
                objectName: "confirmDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    chat.deleteConversation(confirmDelete.target)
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

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- Barra lateral ----
        Rectangle {
            objectName: "sidebar"
            // Con los ajustes abiertos es su menú: entonces siempre está.
            visible: window.sidebarOpen || window.showSettings
            Layout.preferredWidth: Theme.sidebarWidth
            Layout.fillHeight: true
            color: Theme.sidebar

            // Con la conversación: las conversaciones guardadas.
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 4
                visible: !window.showSettings

                RowLayout {
                    spacing: 4
                    SidebarButton {
                        objectName: "closeSidebar"
                        hint: qsTr("Hide the sidebar")
                        onClicked: window.sidebarOpen = false
                    }
                    Label {
                        text: "Hex-core"
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        color: Theme.text
                        leftPadding: 2
                        Layout.fillWidth: true
                    }
                    HxButton {
                        objectName: "newConversation"
                        kind: "quiet"
                        text: "+"
                        font.pixelSize: 18
                        hint: qsTr("New conversation")
                        enabled: chat.state === ChatSession.Ready
                        onClicked: chat.newConversation()
                    }
                }

                Label {
                    visible: chat.persistent
                    text: qsTr("Conversations")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                    leftPadding: 6
                    topPadding: 10
                    bottomPadding: 2
                }
                Label {
                    visible: chat.persistent && saved.count === 0
                    text: qsTr("No saved conversations yet.")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                    leftPadding: 6
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                ListView {
                    id: saved
                    objectName: "conversations"
                    visible: chat.persistent
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: chat.conversations
                    ScrollBar.vertical: ScrollBar {}

                    delegate: ItemDelegate {
                        id: row
                        objectName: "conversationRow"
                        required property var conversationId
                        required property string title
                        width: ListView.view.width
                        padding: 4
                        leftPadding: 10
                        highlighted: conversationId === chat.currentConversation
                        // Mientras carga o responde no se cambia de conversación.
                        enabled: chat.state !== ChatSession.Loading && chat.state !== ChatSession.Generating
                        onClicked: chat.openConversation(conversationId)

                        background: Rectangle {
                            radius: Theme.radius
                            color: row.highlighted || row.hovered ? Theme.surface : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 2
                            Label {
                                text: row.title
                                elide: Text.ElideRight
                                font.pixelSize: Theme.fontSize
                                color: !row.enabled ? Theme.textDim : row.highlighted ? Theme.text : Theme.textSoft
                                Layout.fillWidth: true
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
                                // Solo se enseña en la fila por la que pasa el ratón.
                                opacity: row.hovered || row.highlighted ? 1 : 0
                                onClicked: {
                                    confirmDelete.target = row.conversationId
                                    confirmDelete.targetTitle = row.title
                                    confirmDelete.open()
                                }
                            }
                        }
                    }
                }
                Item {
                    visible: !chat.persistent
                    Layout.fillHeight: true
                }

                HxButton {
                    objectName: "openSettings"
                    kind: "quiet"
                    align: Text.AlignLeft
                    text: qsTr("Settings")
                    Layout.fillWidth: true
                    onClicked: window.showSettings = true
                }
            }

            // Con los ajustes: su menú.
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 2
                visible: window.showSettings

                HxButton {
                    objectName: "closeSettings"
                    kind: "quiet"
                    align: Text.AlignLeft
                    text: "←  " + qsTr("Settings")
                    font.pixelSize: 15
                    hint: qsTr("Back to the conversation")
                    Layout.fillWidth: true
                    Layout.bottomMargin: 10
                    onClicked: window.showSettings = false
                }
                Repeater {
                    model: window.sections
                    HxButton {
                        required property var modelData
                        required property int index
                        objectName: "settingsSection"
                        kind: "quiet"
                        align: Text.AlignLeft
                        text: modelData.name
                        enabled: modelData.ready
                        checked: index === window.settingsSection
                        Layout.fillWidth: true
                        onClicked: window.settingsSection = index
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }

        // ---- Ajustes ----
        SettingsView {
            objectName: "settingsView"
            visible: window.showSettings
            chat: window.chat
            settings: window.settings
            section: window.settingsSection
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        // ---- Conversación ----
        ColumnLayout {
            id: conversation
            visible: !window.showSettings
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // La columna de lectura: el mismo ancho para mensajes, avisos y escritura.
            readonly property int column: Math.max(200, Math.min(width - 48, Theme.readingWidth))

            // ---- Motor y modelo ----
            // El icono de Héctor late mientras carga el modelo y se queda fijo, con
            // el nombre del modelo al lado, cuando está listo.
            RowLayout {
                Layout.fillWidth: true
                // Con la barra plegada, en la esquina está su botón.
                Layout.leftMargin: window.sidebarOpen ? 14 : 54
                Layout.rightMargin: 14
                Layout.topMargin: 10
                spacing: 10

                Rectangle {
                    id: engineIcon
                    objectName: "engineIcon"
                    readonly property bool loading: chat.state === ChatSession.Loading
                    width: 34
                    height: 34
                    radius: 17
                    color: "#000000"
                    opacity: chat.state === ChatSession.Ready || chat.state === ChatSession.Generating ? 1 : 0.4
                    Image {
                        anchors.centerIn: parent
                        width: 28
                        height: 28
                        source: "assets/hector.png"
                        sourceSize.width: 96
                        sourceSize.height: 96
                        smooth: true
                        mipmap: true
                    }
                    SequentialAnimation on opacity {
                        running: engineIcon.loading
                        loops: Animation.Infinite
                        alwaysRunToEnd: true
                        NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 0.3; duration: 900; easing.type: Easing.InOutSine }
                    }
                }
                Label {
                    objectName: "modelInfo"
                    visible: chat.architecture !== "" && chat.state !== ChatSession.Loading
                    font.pixelSize: Theme.fontSize
                    color: Theme.textSoft
                    text: (chat.vision ? qsTr("%1 · vision") : qsTr("%1 · text only")).arg(chat.architecture)
                }
                Label {
                    objectName: "status"
                    // Listo no hace falta decirlo: lo dice el icono.
                    visible: chat.state !== ChatSession.Ready || !window.settings.configured
                    text: window.statusText()
                    font.pixelSize: Theme.fontSmall
                    color: chat.state === ChatSession.Failed ? Theme.danger : Theme.textDim
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Item { Layout.fillWidth: true }
            }

            Label {
                objectName: "storageError"
                visible: window.storageError !== ""
                text: qsTr("Conversations are not being saved: %1").arg(window.storageError)
                font.pixelSize: Theme.fontSmall
                color: Theme.danger
                wrapMode: Text.Wrap
                topPadding: 10
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column
            }
            Label {
                objectName: "trimmed"
                visible: chat.trimmedMessages > 0
                text: qsTr("Older messages no longer sent to the model, to fit its context: %1").arg(chat.trimmedMessages)
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
                wrapMode: Text.Wrap
                topPadding: 10
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column
            }

            ListView {
                id: list
                objectName: "messages"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 36
                topMargin: 24
                footer: Item { height: 20 }
                model: chat.messages
                onCountChanged: positionViewAtEnd()
                onContentHeightChanged: if (chat.state === ChatSession.Generating) positionViewAtEnd()
                ScrollBar.vertical: ScrollBar {}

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

                Label {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: "Hex-core"
                    font.pixelSize: 26
                    font.weight: Font.Light
                    color: Theme.hairline
                }

                delegate: Item {
                    id: entry
                    required property string role
                    required property string text
                    required property string note
                    required property var images
                    required property string thinking
                    required property int index
                    width: ListView.view.width
                    height: body.height

                    Column {
                        id: body
                        width: conversation.column
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6

                        readonly property bool mine: entry.role === "user"

                        // Lo de la persona va a la derecha, en una burbuja; lo del
                        // modelo, suelto y a todo el ancho de la columna.
                        Flow {
                            width: parent.width
                            spacing: 6
                            visible: entry.images.length > 0
                            layoutDirection: body.mine ? Qt.RightToLeft : Qt.LeftToRight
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
                                    width: Math.min(entry.images.length > 1 ? 220 : 360, body.width, implicitWidth)
                                    height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0
                                }
                            }
                        }
                        // El razonamiento del modelo, plegado: se abre al pulsarlo.
                        Column {
                            id: thought
                            objectName: "thinkingBlock"
                            property bool open: false
                            // Aún no ha empezado a contestar: está razonando.
                            readonly property bool busy: chat.state === ChatSession.Generating
                                                         && entry.index === list.count - 1 && entry.text === ""
                            property string text: entry.thinking
                            visible: !body.mine && entry.thinking !== ""
                            width: parent.width
                            spacing: 4
                            bottomPadding: 6

                            HxButton {
                                objectName: "thinkingToggle"
                                kind: "quiet"
                                x: -8
                                padding: 4
                                leftPadding: 8
                                rightPadding: 8
                                font.pixelSize: Theme.fontSmall
                                text: (thought.open ? "▾  " : "▸  ")
                                      + (thought.busy ? qsTr("Thinking…") : qsTr("Thought process"))
                                onClicked: thought.open = !thought.open
                            }
                            Row {
                                visible: thought.open
                                width: parent.width
                                spacing: 12
                                Rectangle {
                                    width: 2
                                    height: thoughtText.height
                                    radius: 1
                                    color: Theme.hairline
                                }
                                TextEdit {
                                    id: thoughtText
                                    width: parent.width - 14
                                    text: thought.open ? entry.thinking : ""
                                    wrapMode: TextEdit.Wrap
                                    readOnly: true
                                    selectByMouse: true
                                    textFormat: TextEdit.PlainText
                                    font.pixelSize: 13
                                    color: Theme.textMuted
                                    selectionColor: Theme.accent
                                    selectedTextColor: Theme.accentText
                                }
                            }
                        }
                        Rectangle {
                            objectName: "userBubble"
                            visible: body.mine && entry.text !== ""
                            anchors.right: parent.right
                            width: Math.min(mineText.implicitWidth + 32, Math.round(body.width * 0.8))
                            height: mineText.height + 22
                            radius: 16
                            color: Theme.surface
                            TextEdit {
                                id: mineText
                                x: 16
                                y: 11
                                width: parent.width - 32
                                text: body.mine ? entry.text : ""
                                wrapMode: TextEdit.Wrap
                                readOnly: true
                                selectByMouse: true
                                textFormat: TextEdit.PlainText
                                font.pixelSize: 15
                                color: Theme.text
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.accentText
                            }
                        }
                        TextEdit {
                            objectName: "modelMessage"
                            width: parent.width
                            visible: !body.mine
                            // El modelo escribe en Markdown: negritas, listas, código.
                            text: body.mine ? "" : Markdown.toHtml(entry.text)
                            wrapMode: TextEdit.Wrap
                            readOnly: true
                            selectByMouse: true
                            textFormat: TextEdit.RichText
                            font.pixelSize: 15
                            color: Theme.text
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.accentText
                        }
                        Label {
                            visible: entry.note !== ""
                            text: window.noteText(entry.note)
                            font.pixelSize: Theme.fontSmall
                            color: Theme.textDim
                            wrapMode: Text.Wrap
                            width: parent.width
                        }
                    }
                }
            }

            // ---- Escritura ----
            Rectangle {
                id: composerBox
                // El rosco va a su derecha: en el margen si cabe; si no, la caja
                // le cede el sitio.
                readonly property int gaugeRoom: gauge.visible ? gauge.width + 14 : 0
                readonly property bool gaugeFits: (conversation.width - conversation.column) / 2 >= gaugeRoom + 10
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column - (gaugeFits ? 0 : gaugeRoom)
                Layout.rightMargin: gaugeFits ? 0 : gaugeRoom
                Layout.preferredHeight: composer.implicitHeight + 16
                Layout.bottomMargin: 14

                // Cuánto contexto lleva usado la conversación (el rosco), cuántas
                // veces se ha recortado para caber (el número) y a qué velocidad
                // salió la última respuesta.
                Row {
                    id: gauge
                    objectName: "contextGauge"
                    readonly property real used: chat.contextLength > 0
                                                 ? Math.min(1, chat.contextUsed / chat.contextLength) : 0
                    visible: chat.architecture !== ""
                    anchors.left: parent.right
                    anchors.leftMargin: 14
                    // Abajo, a la altura de la fila de botones de la caja.
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    spacing: 9

                    Item {
                        width: 34
                        height: 34
                        anchors.verticalCenter: parent.verticalCenter
                        Shape {
                            anchors.fill: parent
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                strokeColor: Theme.surfaceHover
                                strokeWidth: 3.2
                                fillColor: "transparent"
                                PathAngleArc { centerX: 17; centerY: 17; radiusX: 14.4; radiusY: 14.4; startAngle: 0; sweepAngle: 360 }
                            }
                            ShapePath {
                                strokeColor: gauge.used > 0.9 ? Theme.danger : Theme.accent
                                strokeWidth: 3.2
                                capStyle: ShapePath.RoundCap
                                fillColor: "transparent"
                                PathAngleArc {
                                    centerX: 17; centerY: 17; radiusX: 14.4; radiusY: 14.4
                                    startAngle: -90
                                    sweepAngle: 360 * gauge.used
                                }
                            }
                        }
                        Label {
                            objectName: "compactions"
                            anchors.centerIn: parent
                            text: chat.compactions
                            font.pixelSize: Theme.fontSmall
                            color: chat.compactions > 0 ? Theme.text : Theme.textDim
                        }
                        HoverHandler { id: gaugeHover }
                        ToolTip.visible: gaugeHover.hovered
                        ToolTip.delay: 300
                        ToolTip.text: qsTr("context %1 / %2").arg(chat.contextUsed).arg(chat.contextLength)
                                      + "\n" + qsTr("Times trimmed to fit: %1").arg(chat.compactions)
                    }
                    Label {
                        objectName: "speed"
                        visible: chat.tokensPerSecond > 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("%1 tok/s").arg(chat.tokensPerSecond.toFixed(1))
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textMuted
                    }
                }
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
                        visible: window.attachedImages.length > 0
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        spacing: 10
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
                                    sourceSize.height: 112
                                    height: 56
                                    width: implicitHeight > 0 ? 56 * implicitWidth / implicitHeight : 56
                                }
                                Label {
                                    objectName: "attachmentName"
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: decodeURIComponent(chosen.modelData.split("/").pop())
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
                                    onClicked: window.detach(chosen.index)
                                }
                            }
                        }
                    }

                    ScrollView {
                        Layout.fillWidth: true
                        Layout.maximumHeight: 160
                        TextArea {
                            id: input
                            objectName: "input"
                            placeholderText: qsTr("Write a message. Enter sends, Shift+Enter adds a line.")
                            placeholderTextColor: Theme.textDim
                            wrapMode: TextEdit.Wrap
                            font.pixelSize: 15
                            color: Theme.text
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.accentText
                            background: null
                            enabled: chat.state === ChatSession.Ready || chat.state === ChatSession.Generating
                            Keys.onReturnPressed: event => {
                                if (event.modifiers & Qt.ShiftModifier) event.accepted = false
                                else window.submit()
                            }
                            Keys.onEnterPressed: window.submit()
                        }
                    }

                    RowLayout {
                        spacing: 8
                        HxButton {
                            objectName: "attach"
                            // Solo con un modelo que ve.
                            visible: chat.vision
                            kind: "quiet"
                            text: qsTr("Attach images")
                            enabled: chat.state === ChatSession.Ready
                            onClicked: imageDialog.open()
                        }
                        Item { Layout.fillWidth: true }
                        HxButton {
                            id: thinkingButton
                            objectName: "thinking"
                            // Solo con un modelo que piensa: lo anuncia el motor.
                            visible: chat.canThink
                            kind: "quiet"
                            checked: settings.thinking > 0
                            text: qsTr("Thinking: %1").arg(window.thinkingLevels[settings.thinking])
                            hint: qsTr("How much the model reasons before it answers")
                            onClicked: thinkingMenu.popup(thinkingButton, 0, -thinkingMenu.height - 4)
                            Menu {
                                id: thinkingMenu
                                objectName: "thinkingMenu"
                                Repeater {
                                    model: window.thinkingLevels
                                    MenuItem {
                                        required property string modelData
                                        required property int index
                                        text: modelData
                                        checkable: true
                                        checked: settings.thinking === index
                                        onTriggered: settings.thinking = index
                                    }
                                }
                            }
                        }
                        HxButton {
                            objectName: "send"
                            visible: chat.state !== ChatSession.Generating
                            kind: "accent"
                            text: qsTr("Send")
                            enabled: chat.state === ChatSession.Ready
                                     && (input.text.trim() !== "" || window.attachedImages.length > 0)
                            onClicked: window.submit()
                        }
                        HxButton {
                            objectName: "stop"
                            visible: chat.state === ChatSession.Generating
                            text: qsTr("Stop")
                            onClicked: chat.stop()
                        }
                    }
                }
            }
        }
    }

    // Con la barra plegada, el botón que la devuelve queda en la esquina.
    SidebarButton {
        objectName: "openSidebar"
        visible: !window.sidebarOpen && !window.showSettings
        x: 10
        y: 10
        hint: qsTr("Show the sidebar")
        onClicked: window.sidebarOpen = true
    }
}
