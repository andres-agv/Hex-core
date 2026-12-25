import QtQuick
import QtQuick.Controls
import HexCore.Backend

// La tarjeta del motor, al pie de la barra lateral: un punto con el estado
// (del acento si está listo, latiendo mientras carga o responde, apagado en
// reposo, rojo si falló), el modelo cargado y, debajo, el estado en palabras
// y la velocidad de la última respuesta, y a la derecha el rosco del
// contexto usado (con las cifras al pasar el ratón). Pulsarla lleva a
// Configuración › Motor y modelo.
AbstractButton {
    id: card
    objectName: "engineCard"
    required property ChatSession chat
    required property AppSettings settings
    // Mientras el Estudio genera, la tarjeta es la de su modelo.
    property StudioState studio: null
    readonly property bool generating: studio !== null && studio.service.working
    property string modelName: ""
    readonly property string shownModel: generating ? studio.workingModel : modelName
    // Lo que se baja mientras falta el motor o el modelo.
    property string pendingSetup: ""

    readonly property bool working: generating || chat.state === ChatSession.Loading || chat.state === ChatSession.Generating
    readonly property color dotColor: generating ? Theme.accent : chat.state === ChatSession.Failed ? Theme.danger
        : !settings.activeConfigured || chat.asleep ? Theme.textDim : Theme.accent

    function stateText() {
        if (card.generating)
            return qsTr("Generating in the Studio…")
        if (!card.settings.activeConfigured)
            return card.pendingSetup !== "" ? card.pendingSetup : qsTr("No engine or model")
        switch (card.chat.state) {
        case ChatSession.Loading: return qsTr("Loading…")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Failed")
        case ChatSession.Ready: return card.chat.asleep ? qsTr("Resting") : qsTr("Ready")
        }
        return ""
    }

    implicitHeight: content.implicitHeight + 20
    hoverEnabled: true
    Accessible.name: qsTr("Engine and model")
    ToolTip.text: qsTr("Engine and model settings")
    ToolTip.visible: hovered && !ring.hovered
    ToolTip.delay: 800

    background: Rectangle {
        radius: Theme.radius + 4
        color: card.hovered ? Theme.surface : Theme.card
        border.width: 1
        border.color: Theme.hairline
    }
    contentItem: Item {
        Column {
            id: content
            anchors.left: parent.left
            anchors.right: ring.visible ? ring.left : parent.right
            anchors.leftMargin: 12
            anchors.rightMargin: ring.visible ? 10 : 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Row {
                spacing: 9
                width: parent.width
                // El punto, con un anillo tenue de su color.
                Rectangle {
                    id: dot
                    objectName: "engineDot"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 13
                    height: 13
                    radius: width / 2
                    color: Qt.rgba(card.dotColor.r, card.dotColor.g, card.dotColor.b, 0.18)
                    Rectangle {
                        anchors.centerIn: parent
                        width: 7
                        height: 7
                        radius: width / 2
                        color: card.dotColor
                    }
                    SequentialAnimation on opacity {
                        running: card.working
                        loops: Animation.Infinite
                        alwaysRunToEnd: true
                        NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutSine }
                    }
                }
                Label {
                    objectName: "engineModel"
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - dot.width - parent.spacing
                    text: card.shownModel !== "" ? card.shownModel : qsTr("No model loaded")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontSmall + 1
                    font.weight: Font.Medium
                    color: card.shownModel !== "" ? Theme.text : Theme.textMuted
                }
            }
            Label {
                objectName: "engineState"
                leftPadding: dot.width + 9
                width: parent.width
                elide: Text.ElideRight
                // Con el motor de otro equipo, dónde está: detrás, para que si
                // no cabe se corte el nombre del equipo y no la velocidad.
                readonly property string where: card.settings.remoteEngine && card.settings.remoteName !== ""
                    ? " · " + qsTr("on %1").arg(card.settings.remoteName) : ""
                text: (card.chat.tokensPerSecond > 0 && card.chat.state === ChatSession.Ready && !card.chat.asleep
                      ? qsTr("%1 · %2 tok/s").arg(card.stateText()).arg(card.chat.tokensPerSecond.toFixed(1))
                      : card.stateText()) + where
                font.pixelSize: Theme.fontSmall
                font.features: { "tnum": 1 }
                color: card.chat.state === ChatSession.Failed && !card.generating ? Theme.danger : Theme.textDim
            }
        }
        ContextRing {
            id: ring
            chat: card.chat
            visible: card.chat.contextLength > 0 && card.settings.activeConfigured && !card.generating
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
