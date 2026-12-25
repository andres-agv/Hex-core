import QtQuick
import QtQuick.Controls
import QtMultimedia

// El reproductor de un video del Estudio: se repite solo, y sobre él la pausa,
// por dónde va y una raya para moverse. Lo crea `StudioStage` cuando hay un video
// que ver: hasta entonces no se carga Qt Multimedia.
Item {
    id: view
    property url source: ""
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    // El sistema no sabe reproducirlo.
    readonly property bool broken: player.error !== MediaPlayer.NoError

    function time(ms) {
        const tenths = Math.round(ms / 100)
        return Math.floor(tenths / 600) + ":" + String(Math.floor(tenths / 10) % 60).padStart(2, "0")
            + Qt.locale().decimalPoint + tenths % 10
    }

    MediaPlayer {
        id: player
        objectName: "studioMedia"
        source: view.source
        videoOutput: output
        loops: MediaPlayer.Infinite
        audioOutput: AudioOutput {}
        // `play` antes de que haya fichero no hace nada: al cambiarlo, otra vez.
        onSourceChanged: if (source.toString() !== "") play()
        Component.onCompleted: if (source.toString() !== "") play()
    }
    // Sin nadie mirando no gasta: se para al esconderse y sigue al volver.
    property bool resume: false
    onVisibleChanged: {
        if (!visible && playing) {
            resume = true
            player.pause()
        } else if (visible && resume) {
            resume = false
            player.play()
        }
    }
    VideoOutput {
        id: output
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: view.playing ? player.pause() : player.play()
    }
    Label {
        visible: view.broken
        anchors.centerIn: parent
        width: parent.width - 48
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("This video cannot be played here. You can save it and open it with another program.")
        color: Theme.textSoft
    }
    Rectangle {
        visible: !view.broken
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 56
        opacity: area.containsMouse || bar.hovered || !view.playing ? 1 : 0.0
        Behavior on opacity { NumberAnimation { duration: 150 } }
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.65) }
        }
        HoverHandler { id: bar }
        Row {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 16
            anchors.topMargin: 18
            spacing: 12
            PictureButton {
                id: toggle
                objectName: "studioPlay"
                anchors.verticalCenter: parent.verticalCenter
                icon: view.playing ? "pause" : "play"
                hint: view.playing ? qsTr("Pause") : qsTr("Play")
                onClicked: view.playing ? player.pause() : player.play()
            }
            Label {
                id: now
                anchors.verticalCenter: parent.verticalCenter
                text: view.time(player.position)
                font.pixelSize: Theme.fontSmall
                font.features: { "tnum": 1 }
                color: "white"
            }
            Item {
                id: track
                width: parent.width - toggle.width - now.width - total.width - 36
                height: parent.height
                readonly property real part: player.duration > 0 ? player.position / player.duration : 0
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 4
                    radius: 2
                    color: Qt.rgba(1, 1, 1, 0.25)
                    Rectangle {
                        width: parent.width * track.part
                        height: 4
                        radius: 2
                        color: "white"
                    }
                }
                Rectangle {
                    x: track.width * track.part - 5
                    anchors.verticalCenter: parent.verticalCenter
                    width: 11
                    height: 11
                    radius: 6
                    color: "white"
                }
                MouseArea {
                    anchors.fill: parent
                    function seek(x) {
                        player.position = Math.round(Math.max(0, Math.min(1, x / width)) * player.duration)
                    }
                    onPressed: mouse => seek(mouse.x)
                    onPositionChanged: mouse => seek(mouse.x)
                }
            }
            Label {
                id: total
                anchors.verticalCenter: parent.verticalCenter
                text: view.time(player.duration)
                font.pixelSize: Theme.fontSmall
                font.features: { "tnum": 1 }
                color: "white"
            }
        }
    }
}
