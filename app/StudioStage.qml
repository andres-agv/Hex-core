import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Lo que se ve de un resultado: el video en su reproductor o la imagen, o, si
// aún no está, qué se está haciendo, por qué espera o por qué falló.
Item {
    id: stage
    required property StudioState studio
    // La petición y el resultado que se miran; null sin ninguno.
    property var request: null
    property var result: null
    readonly property bool video: request !== null && request.kind === "video"
    readonly property bool done: result !== null && result.state === "done"
    readonly property string path: done && !released ? result.path : ""
    signal enlarged()

    // Suelta el fichero (se va a borrar): Windows no borra uno abierto.
    property bool released: false
    function release() {
        released = true
        VideoThumbs.forget(result ? result.path : "")
    }
    onResultChanged: released = false

    Loader {
        id: player
        objectName: "studioPlayer"
        anchors.fill: parent
        readonly property bool wanted: stage.video && stage.path !== ""
        onWantedChanged: load()
        Component.onCompleted: load()
        function load() {
            if (wanted)
                setSource("StudioPlayer.qml", { source: Qt.binding(() => stage.path === "" ? "" : Helpers.localFile(stage.path)) })
            else
                source = ""
        }
    }
    Image {
        id: picture
        objectName: "studioPicture"
        anchors.fill: parent
        visible: !stage.video && stage.path !== ""
        source: visible ? Helpers.localFile(stage.path) : ""
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        mipmap: true
        MouseArea {
            anchors.centerIn: parent
            width: picture.paintedWidth
            height: picture.paintedHeight
            cursorShape: Qt.PointingHandCursor
            onClicked: stage.enlarged()
        }
    }

    // Lo que aún no está.
    Rectangle {
        visible: stage.result !== null && !stage.done
        anchors.centerIn: parent
        width: Math.min(parent.width, 560)
        height: Math.min(parent.height, 315)
        radius: 12
        color: Theme.card
        border.width: 1
        border.color: Theme.panelEdge
        ColumnLayout {
            anchors.centerIn: parent
            width: parent.width - 48
            spacing: 12
            Label {
                objectName: "studioStateTitle"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: !stage.result ? ""
                    : stage.result.state === "running" ? (stage.video ? qsTr("Creating the video")
                                                                : stage.request.form.scene === true ? qsTr("Creating the scene") : qsTr("Creating the image"))
                    : stage.studio.stateText(stage.result)
                font.pixelSize: Theme.fontChat
                color: Theme.text
            }
            Rectangle {
                visible: stage.result !== null && stage.result.state === "running"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 220
                Layout.preferredHeight: 4
                radius: 2
                color: Theme.control
                Rectangle {
                    objectName: "studioProgress"
                    width: parent.width * Math.max(0, stage.studio.progress)
                    height: 4
                    radius: 2
                    color: Theme.accent
                }
            }
            Label {
                objectName: "studioStateText"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: text !== ""
                text: {
                    if (!stage.result)
                        return ""
                    if (stage.result.state === "running")
                        return stage.studio.progressText
                    if (stage.result.state === "failed")
                        return stage.result.error
                    if (stage.result.state !== "pending")
                        return ""
                    return stage.studio.service.paused ? qsTr("The queue is stopped. It does not start on its own when you open Hex.")
                         : stage.studio.service.waitingForCard
                           ? qsTr("It starts as soon as the chat, or the computer that is using this engine, finishes.") : ""
                }
                font.pixelSize: Theme.fontSmall + 1
                font.features: { "tnum": 1 }
                color: stage.result !== null && stage.result.state === "failed" ? Theme.danger : Theme.textSoft
            }
            SettingsButton {
                objectName: "studioStop"
                Layout.alignment: Qt.AlignHCenter
                visible: stage.result !== null && stage.result.state === "running"
                enabled: stage.studio.service.current.phase !== "stop"
                text: qsTr("Stop")
                onClicked: stage.studio.service.stop()
            }
            SettingsButton {
                objectName: "studioResume"
                Layout.alignment: Qt.AlignHCenter
                visible: stage.result !== null && stage.result.state === "pending" && stage.studio.service.paused
                enabled: !stage.studio.chatBusy
                text: qsTr("Continue")
                onClicked: stage.studio.service.resume()
            }
            SettingsButton {
                objectName: "studioRetry"
                Layout.alignment: Qt.AlignHCenter
                visible: stage.result !== null && (stage.result.state === "failed" || stage.result.state === "stopped")
                enabled: !stage.studio.chatBusy
                text: qsTr("Try again")
                onClicked: stage.studio.service.retry(stage.result.id)
            }
        }
    }

    // Sin nada elegido.
    Column {
        objectName: "studioEmpty"
        visible: stage.result === null
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 380)
        spacing: 14
        HxIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: "clapperboard"
            size: 36
            tone: Theme.textDim
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Describe what you want to see, choose how and press Generate. It will appear here, and everything you make is kept on the left.")
            font.pixelSize: Theme.fontSize
            lineHeight: 1.25
            color: Theme.textMuted
        }
    }
}
