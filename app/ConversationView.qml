import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import HexCore.Backend

// La conversación: la cabecera con el modelo, los mensajes y la caja de
// escritura, en una columna de lectura centrada. Sin mensajes, la pantalla de
// inicio: Héctor, el saludo y la caja en el centro. Los adjuntos del mensaje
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
    // Los nombres de los modelos de texto (el cargado) y de imagen (el elegido).
    property string loadedModelName: ""
    property string imageModelName: ""
    // Los modelos de texto de la carpeta (`{ path, label }`), para la píldora.
    property var textModels: []
    // Pidieron la configuración del motor.
    signal engineSettingsRequested()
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
    readonly property int column: Math.max(200, Math.min(width - 48, Theme.readingWidth))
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

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- Motor y modelo ----
        ConversationHeader {
            chat: conversation.chat
            settings: conversation.settings
            loadedModelName: conversation.loadedModelName
            imageModelName: conversation.imageModelName
            textModels: conversation.textModels
            onEngineSettingsRequested: conversation.engineSettingsRequested()
            Layout.fillWidth: true
            // Con la barra plegada, en la esquina están sus dos botones.
            Layout.leftMargin: conversation.sidebarOpen ? 14 : 92
        }
        Label {
            objectName: "storageError"
            visible: conversation.storageError !== ""
            text: qsTr("Conversations are not being saved: %1").arg(conversation.storageError)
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

        // ---- Inicio: Héctor, el saludo y la caja, en el centro ----
        Item {
            visible: conversation.home
            Layout.fillHeight: true
        }
        HomeIntro {
            objectName: "homeIntro"
            visible: conversation.home
            greeting: conversation.greeting()
            ready: conversation.chat.state === ChatSession.Ready && !conversation.chat.asleep
            loading: conversation.chat.state === ChatSession.Loading
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 36
        }

        ListView {
            id: list
            objectName: "messages"
            visible: !conversation.home
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 36
            topMargin: 24
            footer: Item { height: 40 }
            model: conversation.chat.messages
            onCountChanged: positionViewAtEnd()
            onContentHeightChanged: if (conversation.chat.state === ChatSession.Generating) positionViewAtEnd()
            ScrollBar.vertical: ScrollBar {}

            delegate: MessageItem {
                width: ListView.view.width
                column: conversation.column
                generating: conversation.chat.state === ChatSession.Generating && index === list.count - 1
                fileActions: conversation.fileActions
                onImageOpened: picture => imageViewer.show(picture)
            }
        }

        // Con el contexto casi lleno, un aviso encima de la caja: es cuando
        // importa, y el rosco de arriba queda lejos mientras se escribe.
        Label {
            objectName: "contextLow"
            visible: conversation.chat.contextLength > 0 && conversation.chat.contextUsed / conversation.chat.contextLength > 0.85
            text: qsTr("Little context left: the oldest turns will stop being sent to the model to make room.")
            font.pixelSize: Theme.fontSmall
            color: Theme.textMuted
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            bottomPadding: 8
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: conversation.column
        }

        // ---- Escritura ----
        Composer {
            chat: conversation.chat
            settings: conversation.settings
            attachedImages: conversation.attachedImages
            attachedDocuments: conversation.attachedDocuments
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: conversation.column
            Layout.bottomMargin: 16
            onAttachRequested: urls => conversation.attachRequested(urls)
            onImageRemoved: index => conversation.imageRemoved(index)
            onDocumentRemoved: index => conversation.documentRemoved(index)
            onSent: conversation.sent()
        }
        // Más hueco debajo que encima: el inicio queda algo por encima del centro.
        Item {
            visible: conversation.home
            Layout.fillHeight: true
            Layout.minimumHeight: 120
        }
    }

    // La imagen en grande, sobre toda la ventana.
    ImageViewer {
        id: imageViewer
        fileActions: conversation.fileActions
    }
}
