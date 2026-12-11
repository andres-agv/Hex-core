import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// La cabecera de la pantalla de inicio: el logo de Hex en un círculo con un anillo
// tenue (sin el acento: con él desentonaba), el saludo en mayúsculas espaciadas y la pregunta. Mientras carga el
// modelo, el logo late.
Column {
    id: intro
    property string greeting: ""
    // El modelo está listo (el caballo, entero) o cargando (late).
    property bool ready: false
    property bool loading: false
    // En modo agente la pregunta es otra.
    property bool agent: false
    spacing: 0

    Item {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 112
        height: 112
        // El halo: un anillo tenue alrededor del círculo.
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.06)
        }
        Rectangle {
            id: emblem
            objectName: "homeEmblem"
            anchors.centerIn: parent
            width: 92
            height: 92
            radius: width / 2
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.surface }
                GradientStop { position: 1; color: Theme.window }
            }
            border.width: 1
            border.color: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.12)
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: "black"
                shadowOpacity: Theme.light ? 0.12 : 0.35
                shadowBlur: 1.0
                shadowHorizontalOffset: 0
                shadowVerticalOffset: 0
            }
            Item {
                id: logoBox
                anchors.centerIn: parent
                width: 50
                height: 50
                opacity: intro.ready ? 1 : 0.45
                Image {
                    id: logo
                    anchors.fill: parent
                    source: "assets/hex-logo.png"
                    sourceSize.width: 128
                    sourceSize.height: 128
                    smooth: true
                    mipmap: true
                    visible: false
                }
                MultiEffect {
                    anchors.fill: logo
                    source: logo
                    colorization: 1
                    colorizationColor: Theme.text
                }
                SequentialAnimation on opacity {
                    running: intro.loading
                    loops: Animation.Infinite
                    alwaysRunToEnd: true
                    NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 0.3; duration: 900; easing.type: Easing.InOutSine }
                }
            }
        }
    }
    Label {
        objectName: "homeGreeting"
        anchors.horizontalCenter: parent.horizontalCenter
        topPadding: 22
        text: intro.greeting.toLocaleUpperCase()
        font.pixelSize: 12
        font.weight: Font.Medium
        font.letterSpacing: 4
        color: Theme.textMuted
    }
    Label {
        objectName: "homeQuestion"
        anchors.horizontalCenter: parent.horizontalCenter
        topPadding: 10
        text: intro.agent ? qsTr("What shall I look at on this computer?") : qsTr("What shall we work on today?")
        font.pixelSize: 32
        font.weight: Font.Normal
        color: Theme.text
    }
}
