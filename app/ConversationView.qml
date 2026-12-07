import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import HexCore.Backend

// La conversación: la cabecera con el modelo, los mensajes y la caja de
// escritura, en una columna de lectura centrada. Los adjuntos del mensaje
// siguiente son de la ventana: llegan como propiedades y se piden cambiar con
// señales.
ColumnLayout {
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

    spacing: 0

    // La columna de lectura: el mismo ancho para mensajes, avisos y escritura.
    readonly property int column: Math.max(200, Math.min(width - 48, Theme.readingWidth))

    // ---- Motor y modelo ----
    ConversationHeader {
        chat: conversation.chat
        settings: conversation.settings
        loadedModelName: conversation.loadedModelName
        imageModelName: conversation.imageModelName
        Layout.fillWidth: true
        // Con la barra plegada, en la esquina están sus dos botones.
        Layout.leftMargin: conversation.sidebarOpen ? 14 : 92
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: Theme.hairline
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

    ListView {
        id: list
        objectName: "messages"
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

        // Soltar ficheros sobre la conversación los adjunta.
        DropArea {
            anchors.fill: parent
            onDropped: drop => {
                if (drop.hasUrls && drop.urls.length > 0) {
                    conversation.attachRequested(drop.urls)
                    drop.accept()
                }
            }
        }

        // Sin mensajes: el logo de Hex, tenue, en el centro.
        Item {
            objectName: "emptyLogo"
            anchors.centerIn: parent
            visible: list.count === 0
            width: 120
            height: 120
            Image {
                id: emptyLogo
                anchors.fill: parent
                source: "assets/hex-logo.png"
                sourceSize.width: 256
                sourceSize.height: 256
                smooth: true
                mipmap: true
                visible: false
            }
            MultiEffect {
                anchors.fill: emptyLogo
                source: emptyLogo
                colorization: 1
                colorizationColor: Theme.hairline
            }
        }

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
        Layout.bottomMargin: 14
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
