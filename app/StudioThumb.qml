import QtQuick
import QtQuick.Effects
import HexCore.Backend

// Una imagen o un video en pequeño, recortado para llenar su hueco y con las
// esquinas redondeadas. De un video, su primer fotograma (`VideoThumbs`). Sin
// nada que enseñar, el fondo.
Rectangle {
    id: thumb
    property string path: ""
    property bool video: false
    property string shown: ""
    color: Theme.card
    radius: 6

    function look() {
        shown = path === "" ? "" : video ? VideoThumbs.of(path) : path
    }
    onPathChanged: look()
    onVideoChanged: look()
    Component.onCompleted: look()
    Connections {
        target: VideoThumbs
        enabled: thumb.video
        function onMade(video) {
            if (video === thumb.path)
                thumb.look()
        }
    }
    Image {
        id: picture
        anchors.fill: parent
        visible: false
        source: thumb.shown === "" ? "" : Helpers.localFile(thumb.shown)
        asynchronous: true
        autoTransform: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: 320
        layer.enabled: true
    }
    Rectangle {
        id: mask
        anchors.fill: parent
        radius: thumb.radius
        visible: false
        layer.enabled: true
    }
    MultiEffect {
        anchors.fill: parent
        visible: picture.status === Image.Ready
        source: picture
        maskEnabled: true
        maskSource: mask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
    }
}
