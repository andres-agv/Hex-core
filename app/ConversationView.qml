import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import HexCore.Backend

// La conversación: la cabecera con el modelo, los mensajes y la caja de
// escritura, en una columna de lectura centrada. Sin mensajes, la pantalla de
// inicio: el logo, el saludo y la caja en el centro. Los adjuntos del mensaje
// siguiente son de la ventana: llegan como propiedades y se piden cambiar con
// señales.
Item {
    id: conversation
    required property ChatSession chat
    required property AppSettings settings
    // Quien guarda y abre los archivos de los mensajes.
    required property FileActions fileActions
    // Por qué no se guardan las conversaciones, si no se pudo abrir el fichero.
    property string storageError: ""
    // Lo que se baja mientras falta el motor o el modelo.
    property string pendingSetup: ""
    // Los nombres de los modelos de texto (el cargado) y de imagen (el elegido).
    property string loadedModelName: ""
    property string imageModelName: ""
    // Los modelos de texto de la carpeta (`{ path, label }`), para la píldora.
    property var textModels: []
    property var imageModels: []
    // Pidieron la configuración del motor.
    signal engineSettingsRequested()
    signal modelsWanted()
    // La barra lateral está abierta (si no, sus botones van en la esquina).
    property bool sidebarOpen: true
    // Las imágenes y los documentos que acompañarán al mensaje siguiente (URL).
    property var attachedImages: []
    property var attachedDocuments: []
    signal attachRequested(var urls)
    signal imageRemoved(int index)
    signal documentRemoved(int index)
    // Se envió el mensaje: hay que vaciar los adjuntos.
    signal sent()

    // La columna de lectura: el mismo ancho para mensajes, avisos y escritura.
    // Deja 40 px a cada lado: a la derecha va el índice (`ChatIndex`), que no
    // debe pisar el texto en una ventana estrecha.
    readonly property int column: Math.max(200, Math.min(width - 80, Theme.readingWidth))
    // Conversación vacía: la pantalla de inicio.
    readonly property bool home: list.count === 0

    // El saludo según la hora y, si se sabe, con el nombre de la persona.
    function greeting() {
        const hour = new Date().getHours()
        const part = hour >= 6 && hour < 13 ? qsTr("Good morning")
                   : hour >= 13 && hour < 20 ? qsTr("Good afternoon") : qsTr("Good evening")
        const name = conversation.settings.userName.trim()
        return name === "" ? part : qsTr("%1, %2").arg(part).arg(name)
    }

    // Soltar ficheros sobre la conversación los adjunta (también en el inicio).
    DropArea {
        anchors.fill: parent
        onDropped: drop => {
            if (drop.hasUrls && drop.urls.length > 0) {
                conversation.attachRequested(drop.urls)
                drop.accept()
            }
        }
    }

    // Del inicio (0) a la conversación (1). La caja baja del centro a su sitio
    // con este valor, no de golpe; la altura de la caja al escribir va sin
    // animar.
    property real progress: home ? 0 : 1
    Behavior on progress {
        NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
    }

    ColumnLayout {
        id: heading
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 0

        // ---- Motor y modelo ----
        ConversationHeader {
            chat: conversation.chat
            settings: conversation.settings
            pendingSetup: conversation.pendingSetup
            loadedModelName: conversation.loadedModelName
            imageModelName: conversation.imageModelName
            textModels: conversation.textModels
            imageModels: conversation.imageModels
            onEngineSettingsRequested: conversation.engineSettingsRequested()
            onModelsWanted: conversation.modelsWanted()
            Layout.fillWidth: true
            // Con la barra plegada, en la esquina están sus dos botones.
            Layout.leftMargin: conversation.sidebarOpen ? 14 : 92
        }
        Label {
            objectName: "storageError"
            // No se pudo abrir el fichero, o ha dejado de poderse escribir en él.
            readonly property string why: conversation.storageError !== "" ? conversation.storageError
                                                                           : conversation.chat.saveError
            visible: why !== ""
            text: qsTr("Conversations are not being saved: %1").arg(why)
            font.pixelSize: Theme.fontSmall
            color: Theme.danger
            wrapMode: Text.Wrap
            topPadding: 10
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: conversation.column
        }
        Label {
            objectName: "trimmed"
            visible: conversation.chat.trimmedMessages > 0
            text: qsTr("Older messages no longer sent to the model, to fit its context: %1").arg(conversation.chat.trimmedMessages)
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
            wrapMode: Text.Wrap
            topPadding: 10
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: conversation.column
        }
    }

    ListView {
        id: list
        objectName: "messages"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: heading.bottom
        anchors.bottom: contextLow.top
        opacity: conversation.progress
        visible: opacity > 0
        clip: true
        // Se para siempre en un píxel entero (ver la altura de MessageItem).
        pixelAligned: true
        spacing: 36
        topMargin: 24
        footer: Item { height: 40 }
        model: conversation.chat.messages
        // Mientras responde, la lista sigue el final; si la persona sube a leer,
        // la deja donde está hasta que vuelva abajo o mande otro mensaje.
        property bool following: true
        property bool pinning: false
        // Lejos del final: se ofrece la flecha para volver (`toEndButton`).
        readonly property bool awayFromEnd: contentY + height < originY + contentHeight - 80
        function toEnd() {
            pinning = true;
            positionViewAtEnd();
            pinning = false;
        }
        onCountChanged: {
            following = true;
            toEnd();
        }
        onContentHeightChanged: if (following && conversation.chat.state === ChatSession.Generating) toEnd()
        // Volver al final se nota al momento; dejarlo, cuando todo se ha
        // recolocado: la respuesta que encoge un poco (se va el «Leyendo…»)
        // mueve la vista sin que la persona haya subido.
        function atEnd() { return contentY + height >= originY + contentHeight - 4 }
        function recheck() { if (!pinning) following = atEnd() }
        onContentYChanged: {
            if (pinning)
                return
            if (atEnd())
                following = true
            else
                Qt.callLater(recheck)
        }
        ScrollBar.vertical: ScrollBar {}

        delegate: MessageItem {
            width: ListView.view.width
            column: conversation.column
            generating: conversation.chat.state === ChatSession.Generating && index === list.count - 1
            fileActions: conversation.fileActions
            onImageOpened: picture => imageViewer.show(picture)
        }
    }

    // El índice: una raya por mensaje de la persona, pegado al borde derecho
    // (dejando sitio a la barra de desplazamiento), a pantalla completa y en
    // ventana: las rayas son finas y no tapan.
    ChatIndex {
        id: chatIndex
        objectName: "chatIndex"
        view: list
        messages: conversation.chat.messages
        x: conversation.width - width - 10
        y: list.y + Math.max(0, (list.height - height) / 2 - 20)
        opacity: conversation.progress === 1 ? 1 : 0
        enabled: opacity > 0
    }

    // Subido a leer lo de antes: una flecha, sobre la caja, para volver al final.
    AbstractButton {
        id: toEndButton
        objectName: "toEnd"
        readonly property bool wanted: conversation.progress === 1 && list.count > 0 && list.awayFromEnd
        // En el margen, a la derecha del texto; si el margen es estrecho, en el
        // borde: en medio tapaba lo que se lee.
        x: Math.min((parent.width + conversation.column) / 2 + 12, parent.width - width - 12)
        anchors.bottom: contextLow.top
        anchors.bottomMargin: 10
        width: 34
        height: 34
        opacity: wanted ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
        text: qsTr("Go to the latest message")
        Accessible.name: text
        ToolTip.text: text
        ToolTip.visible: hovered
        ToolTip.delay: 600
        background: Rectangle {
            radius: width / 2
            color: toEndButton.hovered || toEndButton.pressed ? Theme.controlHover : Theme.card
            border.width: 1
            border.color: Theme.hairline
        }
        contentItem: Item {
            HxIcon {
                anchors.centerIn: parent
                name: "arrow-down"
                size: 16
                tone: Theme.textSoft
            }
        }
        onClicked: {
            list.following = true;
            list.toEnd();
        }
    }

    // ---- Inicio: el logo, el saludo y la pregunta, encima de la caja ----
    // Se va hacia arriba y se desvanece mientras la caja baja.
    HomeIntro {
        id: intro
        objectName: "homeIntro"
        anchors.horizontalCenter: parent.horizontalCenter
        y: composerBox.y - height - 36 - conversation.progress * 40
        opacity: 1 - Math.min(1, conversation.progress * 1.6)
        visible: opacity > 0
        greeting: conversation.greeting()
        ready: conversation.chat.state === ChatSession.Ready && !conversation.chat.asleep
        loading: conversation.chat.state === ChatSession.Loading
        agent: conversation.chat.mode === "agent"
    }

    // Con el contexto casi lleno, un aviso encima de la caja: es cuando
    // importa, y el rosco de arriba queda lejos mientras se escribe.
    Label {
        id: contextLow
        objectName: "contextLow"
        visible: conversation.chat.contextLength > 0 && conversation.chat.contextUsed / conversation.chat.contextLength > 0.85
        height: visible ? implicitHeight : 0
        text: qsTr("Little context left: the oldest turns will stop being sent to the model to make room.")
        font.pixelSize: Theme.fontSmall
        color: Theme.textMuted
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        bottomPadding: 8
        width: conversation.column
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: composerBox.top
    }

    // ---- Escritura ----
    // En el inicio, el bloque (logo, saludo y caja) va centrado en el hueco
    // bajo la cabecera, un poco por encima del centro; en la conversación,
    // abajo del todo.
    Composer {
        id: composerBox
        readonly property real homeY: {
            const block = intro.implicitHeight + 36 + height
            const free = conversation.height - heading.height
            return heading.height + Math.max(0, (free - block) * 0.45) + intro.implicitHeight + 36
        }
        readonly property real bottomY: conversation.height - height - 16
        chat: conversation.chat
        settings: conversation.settings
        attachedImages: conversation.attachedImages
        attachedDocuments: conversation.attachedDocuments
        x: (conversation.width - width) / 2
        width: conversation.column
        height: implicitHeight
        y: homeY + (bottomY - homeY) * conversation.progress
        onAttachRequested: urls => conversation.attachRequested(urls)
        onImageRemoved: index => conversation.imageRemoved(index)
        onDocumentRemoved: index => conversation.documentRemoved(index)
        onSent: conversation.sent()
    }

    // La imagen en grande, sobre toda la ventana.
    ImageViewer {
        id: imageViewer
        fileActions: conversation.fileActions
    }
}
