import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import QtQuick.Shapes
import HexCore.Backend

// ---- Motor y modelo ----
// El icono de Héctor late mientras carga el modelo y se queda fijo, con
// el nombre del modelo al lado, cuando está listo.
// Además: el modelo de imagen, el estado y cuánto contexto se lleva usado.
RowLayout {
    id: header
    required property ChatSession chat
    required property AppSettings settings
    // Los nombres de los modelos de texto (el cargado) y de imagen (el elegido).
    property string loadedModelName: ""
    property string imageModelName: ""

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

    Rectangle {
        id: engineIcon
        objectName: "engineIcon"
        readonly property bool loading: header.chat.state === ChatSession.Loading
        width: 24
        height: 24
        // Solo el caballo, sin marco: el dibujo es blanco sobre
        // transparente y se tiñe con el color del texto del tema.
        color: "transparent"
        opacity: (header.chat.state === ChatSession.Ready && !header.chat.asleep) || header.chat.state === ChatSession.Generating ? 1 : 0.4
        Image {
            id: horse
            anchors.fill: parent
            source: "assets/hector.png"
            sourceSize.width: 96
            sourceSize.height: 96
            smooth: true
            mipmap: true
            visible: false
        }
        MultiEffect {
            anchors.fill: horse
            source: horse
            colorization: 1
            colorizationColor: Theme.textSoft
        }
        SequentialAnimation on opacity {
            running: engineIcon.loading
            loops: Animation.Infinite
            alwaysRunToEnd: true
            NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0.3; duration: 900; easing.type: Easing.InOutSine }
        }
    }
    // El modelo de texto, con una nota; al lado, el de imagen. Los dos
    // iconos del mismo tamaño.
    Row {
        objectName: "textModelInfo"
        visible: header.chat.architecture !== "" && header.chat.state !== ChatSession.Loading
        spacing: 5
        HxIcon {
            objectName: "textModelIcon"
            anchors.verticalCenter: parent.verticalCenter
            name: "file-text"
            size: 14
            tone: Theme.textSoft
        }
        Label {
            objectName: "modelInfo"
            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Theme.fontSmall + 1
            color: Theme.text
            textFormat: Text.PlainText
            text: (header.chat.vision ? qsTr("%1 · vision") : qsTr("%1 · text only")).arg(header.loadedModelName)
        }
        HoverHandler { id: textModelHover }
        ToolTip.visible: textModelHover.hovered
        ToolTip.text: qsTr("Text model")
        ToolTip.delay: 400
    }
    // El modelo de imagen elegido, discreto: un icono y su nombre.
    Row {
        objectName: "imageModelInfo"
        visible: header.settings.imageModelPath !== "" && header.chat.imageChat && header.chat.architecture !== ""
                 && header.chat.state !== ChatSession.Loading
        spacing: 5
        HxIcon {
            anchors.verticalCenter: parent.verticalCenter
            name: "image"
            size: 14
            tone: Theme.textDim
        }
        Label {
            objectName: "imageModelName"
            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Theme.fontSmall + 1
            color: Theme.textDim
            textFormat: Text.PlainText
            text: header.imageModelName
        }
        HoverHandler { id: imageModelHover }
        ToolTip.visible: imageModelHover.hovered
        ToolTip.text: qsTr("Image model")
        ToolTip.delay: 400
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
    // alguna) y a qué velocidad salió la última respuesta.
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
        Label {
            objectName: "speed"
            visible: header.chat.tokensPerSecond > 0
            anchors.verticalCenter: parent.verticalCenter
            text: "·  " + qsTr("%1 tok/s").arg(header.chat.tokensPerSecond.toFixed(1))
            font.pixelSize: Theme.fontSmall
            font.features: { "tnum": 1 }
            color: Theme.textMuted
        }
    }
}
