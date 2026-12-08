import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import HexCore.Backend

// ---- Motor y modelo ----
// El modelo que trabaja en una píldora: el de chat y, mientras se crea una
// imagen, el de imagen. Al pulsarla, los dos para cambiarlos. Al lado, el
// estado mientras no está listo y, a la derecha, cuánto contexto se lleva
// usado. La velocidad y el estado del motor están en la tarjeta del
// pie de la barra lateral.
RowLayout {
    id: header
    required property ChatSession chat
    required property AppSettings settings
    // Los nombres de los modelos de texto (el cargado) y de imagen (el elegido).
    property string loadedModelName: ""
    property string imageModelName: ""
    // Los modelos de texto y de imagen de la carpeta, para cambiar desde la
    // píldora: `{ path, label }`.
    property var textModels: []
    property var imageModels: []
    // Con el modelo de imagen trabajando, la píldora lo enseña a él.
    readonly property bool showsImage: chat.imageWorking && imageModelName !== ""
    // Pidieron la configuración del motor (desde la lista de la píldora).
    signal engineSettingsRequested()

    // Un número de tokens corto: 812, 12,8k.
    function tokenCount(n) {
        return n < 1000 ? String(n) : (n / 1000).toLocaleString(Qt.locale(), "f", 1) + "k"
    }

    function statusText() {
        if (!header.settings.configured)
            return qsTr("No engine or model chosen. Open Settings.")
        switch (header.chat.state) {
        case ChatSession.Loading: return qsTr("Loading the model…")
        case ChatSession.Ready:
            return header.chat.asleep ? qsTr("Released to free memory; your next message loads it again.") : qsTr("Ready")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Error: %1").arg(header.chat.error)
        }
        return ""
    }

    Layout.preferredHeight: 40
    Layout.rightMargin: 18
    spacing: 10

    // El modelo que trabaja, en una píldora: pulsarla abre los modelos de
    // texto de la carpeta (cambiar recarga el motor), los de imagen (cambiar
    // no recarga nada) y, al final, la configuración del motor.
    AbstractButton {
        id: modelPill
        objectName: "modelPill"
        visible: header.showsImage || (header.chat.architecture !== "" && header.chat.state !== ChatSession.Loading)
        implicitHeight: 32
        implicitWidth: pillRow.implicitWidth + 26
        Accessible.name: modelInfo.text
        ToolTip.visible: hovered && !modelMenu.visible
        ToolTip.text: header.showsImage ? qsTr("Image model, creating the image") : qsTr("Chat model")
        ToolTip.delay: 600
        onClicked: modelMenu.visible ? modelMenu.close() : modelMenu.open()
        background: Rectangle {
            radius: height / 2
            color: modelPill.hovered || modelMenu.visible ? Theme.surface : "transparent"
            border.width: 1
            border.color: Theme.surfaceHover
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
                        enabled: header.chat.state !== ChatSession.Generating && header.settings.runtimePath !== ""
                        onClicked: {
                            modelMenu.close()
                            if (!chosen)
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
                    visible: header.imageModels.length > 0 || header.settings.imageModelPath !== ""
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
                            chosen: modelData.path === "" ? header.settings.imageModelPath === ""
                                                          : Helpers.samePath(modelData.path, header.settings.imageModelPath)
                            // Mientras pinta no se cambia.
                            enabled: !header.chat.imageWorking
                            onClicked: {
                                modelMenu.close()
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
        // Listo no hace falta decirlo: lo dice el icono.
        visible: header.chat.state !== ChatSession.Ready || header.chat.asleep || !header.settings.configured
        text: header.statusText()
        font.pixelSize: Theme.fontSmall
        color: header.chat.state === ChatSession.Failed ? Theme.danger : Theme.textDim
        elide: Text.ElideRight
        Layout.fillWidth: true
    }
    Item { Layout.fillWidth: true }

    // Cuánto contexto lleva usado la conversación (el rosco y en
    // números), cuántas veces se ha recortado para caber (solo si
    // alguna).
    Row {
        id: gauge
        objectName: "contextGauge"
        readonly property real used: header.chat.contextLength > 0
                                     ? Math.min(1, header.chat.contextUsed / header.chat.contextLength) : 0
        visible: header.chat.architecture !== "" && header.chat.state !== ChatSession.Loading
        spacing: 8
        HoverHandler { id: gaugeHover }
        ToolTip.visible: gaugeHover.hovered
        ToolTip.delay: 300
        ToolTip.text: qsTr("context %1 / %2").arg(header.chat.contextUsed).arg(header.chat.contextLength)
                      + "\n" + qsTr("Times trimmed to fit: %1").arg(header.chat.compactions)

        Shape {
            width: 18
            height: 18
            anchors.verticalCenter: parent.verticalCenter
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: Theme.surfaceHover
                strokeWidth: 2.6
                fillColor: "transparent"
                PathAngleArc { centerX: 9; centerY: 9; radiusX: 7.4; radiusY: 7.4; startAngle: 0; sweepAngle: 360 }
            }
            ShapePath {
                strokeColor: gauge.used > 0.9 ? Theme.danger : Theme.accent
                strokeWidth: 2.6
                capStyle: ShapePath.RoundCap
                fillColor: "transparent"
                PathAngleArc {
                    centerX: 9; centerY: 9; radiusX: 7.4; radiusY: 7.4
                    startAngle: -90
                    sweepAngle: 360 * gauge.used
                }
            }
        }
        Label {
            objectName: "contextNumbers"
            anchors.verticalCenter: parent.verticalCenter
            visible: header.chat.contextLength > 0
            text: header.tokenCount(header.chat.contextUsed) + " / " + header.tokenCount(header.chat.contextLength)
            font.pixelSize: Theme.fontSmall
            font.features: { "tnum": 1 }
            color: Theme.textMuted
        }
        HxIcon {
            visible: header.chat.compactions > 0
            anchors.verticalCenter: parent.verticalCenter
            name: "refresh-cw"
            size: 12
            tone: Theme.textMuted
        }
        Label {
            objectName: "compactions"
            visible: header.chat.compactions > 0
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: -4
            text: header.chat.compactions
            font.pixelSize: Theme.fontSmall
            color: Theme.textMuted
        }
    }
}
