import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// ---- Motor y modelo ---- (va en la barra de arriba, `TitleStrip`)
// El modelo que trabaja en una píldora: el de chat y, mientras se crea una
// imagen, el de imagen. Al pulsarla, los dos para cambiarlos. Al lado, el
// estado mientras no está listo. El contexto usado está en la tarjeta del
// motor, al pie de la barra lateral. La velocidad y el estado del motor están en la tarjeta del
// pie de la barra lateral.
RowLayout {
    id: header
    required property ChatSession chat
    required property AppSettings settings
    // Los nombres de los modelos de texto (el cargado) y de imagen (el elegido).
    property string loadedModelName: ""
    property string imageModelName: ""
    // Lo que se baja mientras falta el motor o el modelo.
    property string pendingSetup: ""
    // Los modelos de texto y de imagen de la carpeta, para cambiar desde la
    // píldora: `{ path, label }`.
    property var textModels: []
    property var imageModels: []
    // Con el modelo de imagen trabajando, la píldora lo enseña a él.
    readonly property bool showsImage: chat.imageWorking && imageModelName !== ""
    // Pidieron la configuración del motor (desde la lista de la píldora).
    signal engineSettingsRequested()
    // Se abre la lista de modelos: con el motor de otro equipo, que pregunte
    // otra vez cuáles tiene (puede haber bajado uno desde entonces).
    signal modelsWanted()

    function statusText() {
        if (header.settings.remoteEngine && !header.settings.activeConfigured)
            return !header.settings.remotePaired ? qsTr("Not paired with the other computer yet. Open Settings › Engine and model.")
                                                 : qsTr("Choose a model of %1 in Settings › Engine and model.").arg(header.settings.remoteName)
        if (!header.settings.activeConfigured)
            return header.pendingSetup !== "" ? header.pendingSetup : qsTr("No engine or model chosen. Open Settings.")
        switch (header.chat.state) {
        case ChatSession.Loading: return qsTr("Loading the model…")
        case ChatSession.Ready:
            if (header.chat.aside)
                return qsTr("The Studio is generating")
            return header.chat.asleep ? qsTr("Resting to free memory; it loads when you start writing.") : qsTr("Ready")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Error: %1").arg(header.chat.error)
        }
        return ""
    }

    Layout.preferredHeight: Theme.barHeight
    Layout.rightMargin: 18
    spacing: 10

    // El modelo que trabaja, en una píldora: pulsarla abre los modelos de
    // texto de la carpeta (cambiar recarga el motor), los de imagen (cambiar
    // no recarga nada) y, al final, la configuración del motor.
    AbstractButton {
        id: modelPill
        objectName: "modelPill"
        visible: header.showsImage || (header.chat.architecture !== "" && header.chat.state !== ChatSession.Loading)
        implicitHeight: 28
        implicitWidth: pillRow.implicitWidth + 20
        Accessible.name: modelInfo.text
        ToolTip.visible: hovered && !modelMenu.visible
        ToolTip.text: header.showsImage ? qsTr("Image model, creating the image") : qsTr("Chat model")
        ToolTip.delay: 600
        onClicked: {
            if (modelMenu.visible) {
                modelMenu.close()
            } else {
                header.modelsWanted()
                modelMenu.open()
            }
        }
        // Sin borde: en la barra de arriba es un texto con su flecha, y el
        // fondo solo sale al pasar por encima.
        background: Rectangle {
            radius: 8
            color: modelPill.hovered || modelMenu.visible ? Theme.surfaceHover : "transparent"
        }
        contentItem: Item {
            Row {
                id: pillRow
                objectName: "textModelInfo"
                anchors.centerIn: parent
                spacing: 7
                HxIcon {
                    objectName: "textModelIcon"
                    anchors.verticalCenter: parent.verticalCenter
                    name: header.showsImage ? "image" : "message-square"
                    size: 14
                    tone: header.showsImage ? Theme.accent : Theme.textSoft
                }
                Label {
                    id: modelInfo
                    objectName: "modelInfo"
                    anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.text
                    textFormat: Text.PlainText
                    text: header.showsImage ? header.imageModelName
                        : (header.chat.vision ? qsTr("%1 · vision") : qsTr("%1 · text only")).arg(header.loadedModelName)
                }
                HxIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-down"
                    size: 14
                    tone: Theme.textDim
                    rotation: modelMenu.visible ? 180 : 0
                }
            }
        }
        PopupCard {
            id: modelMenu
            objectName: "modelMenu"
            y: modelPill.height + 6
            ColumnLayout {
                spacing: 2
                Label {
                    Layout.leftMargin: 10
                    Layout.topMargin: 4
                    Layout.bottomMargin: 2
                    text: qsTr("Chat model")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                }
                Repeater {
                    model: header.textModels
                    ChoiceRow {
                        required property var modelData
                        objectName: "modelChoice"
                        Layout.fillWidth: true
                        text: modelData.label
                        chosen: Helpers.samePath(modelData.path, header.chat.modelPath)
                        // A media respuesta no se recarga.
                        enabled: header.chat.state !== ChatSession.Generating
                                 && (header.settings.remoteEngine || header.settings.runtimePath !== "")
                        onClicked: {
                            modelMenu.close()
                            if (chosen)
                                return
                            if (header.settings.remoteEngine)
                                header.settings.setRemoteModel(modelData.path)
                            else
                                header.settings.setEngine(header.settings.runtimePath, modelData.path,
                                                          header.settings.contextTokens)
                        }
                    }
                }
                // Los de imagen, si hay alguno: «Ninguno» los apaga.
                Rectangle {
                    visible: imageChoices.visible
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 4
                    Layout.bottomMargin: 4
                    color: Theme.surfaceHover
                }
                ColumnLayout {
                    id: imageChoices
                    visible: header.imageModels.length > 0 || header.settings.activeImageModel !== ""
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.leftMargin: 10
                        Layout.topMargin: 4
                        Layout.bottomMargin: 2
                        text: qsTr("Image model")
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDim
                    }
                    Repeater {
                        model: [{ path: "", label: qsTr("None") }].concat(header.imageModels)
                        ChoiceRow {
                            required property var modelData
                            objectName: "imageModelChoice"
                            Layout.fillWidth: true
                            text: modelData.label
                            chosen: modelData.path === "" ? header.settings.activeImageModel === ""
                                                          : Helpers.samePath(modelData.path, header.settings.activeImageModel)
                            // Mientras pinta no se cambia.
                            enabled: !header.chat.imageWorking
                            onClicked: {
                                modelMenu.close()
                                if (header.settings.remoteEngine)
                                    header.settings.setRemoteImageModel(modelData.path)
                                else
                                    header.settings.imageModelPath = modelData.path
                            }
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 4
                    Layout.bottomMargin: 4
                    color: Theme.surfaceHover
                }
                ChoiceRow {
                    objectName: "modelSettings"
                    Layout.fillWidth: true
                    text: qsTr("Engine and model settings…")
                    onClicked: {
                        modelMenu.close()
                        header.engineSettingsRequested()
                    }
                }
            }
        }
    }
    Label {
        objectName: "status"
        // Listo no hace falta decirlo: lo dice el icono. Mientras contesta
        // tampoco: lo dice el chat (el logo girando con «Leyendo…» y luego lo
        // que hace), y aquí arriba se repetía.
        visible: (header.chat.state !== ChatSession.Ready && header.chat.state !== ChatSession.Generating)
                 || header.chat.asleep || !header.settings.activeConfigured
        text: header.statusText()
        font.pixelSize: Theme.fontSmall
        color: header.chat.state === ChatSession.Failed ? Theme.danger : Theme.textDim
        elide: Text.ElideRight
        Layout.fillWidth: true
        // El motor que no carga (la tarjeta ocupada por otro programa): se lee entero al pasar por encima.
        ToolTip.text: text
        ToolTip.visible: header.chat.state === ChatSession.Failed && statusArea.containsMouse
        ToolTip.delay: 300
        MouseArea {
            id: statusArea
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
        }
    }
    // Volver a lanzar el motor con lo mismo, tras cerrar lo que ocupaba la tarjeta.
    HxButton {
        objectName: "retryEngine"
        visible: header.chat.state === ChatSession.Failed && header.settings.activeConfigured
        kind: "plain"
        cornerRadius: height / 2
        edge: Theme.hairline
        font.pixelSize: Theme.fontSmall
        padding: 4
        leftPadding: 12
        rightPadding: 12
        text: qsTr("Retry")
        onClicked: header.chat.restart(header.settings.activeRuntime, header.settings.activeModel,
                                       header.settings.engineArguments())
    }
    Item { Layout.fillWidth: true }
}
