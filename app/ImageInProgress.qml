import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// La imagen que se está creando: un recuadro de su mismo tamaño
// con el logo de Hex girando, lo que se está haciendo y el tanto
// por ciento en una esquina. Va fuera de la lista de imágenes para
// que el progreso no lo rehaga (y no se reinicie el giro).
Rectangle {
    id: drawingBox
    objectName: "imageInProgress"
    // La imagen que se crea (de `generated`, la pendiente) y lo que se está haciendo.
    property var job: null
    property string activity: ""
    // Lo más que puede medir: el ancho de la columna.
    property real maxWidth: 0
    // Del mismo tamaño que tendrá la imagen (ver GeneratedImage).
    readonly property real fit: job && job.width > 0 && job.height > 0
        ? Math.min(Theme.pictureBox / job.width, Theme.pictureBox / job.height, maxWidth / job.width) : 0
    width: fit > 0 ? Math.round(job.width * fit) : Math.min(Theme.pictureBox, maxWidth)
    height: fit > 0 ? Math.round(job.height * fit) : width
    radius: 12
    color: Theme.surface
    border.color: Theme.hairline
    Item {
        id: drawingLogo
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -12
        width: Math.min(88, drawingBox.height / 3)
        height: width
        Image {
            id: drawingLogoImage
            anchors.fill: parent
            source: "assets/hex-logo.png"
            sourceSize.width: 256
            sourceSize.height: 256
            smooth: true
            mipmap: true
            visible: false
        }
        MultiEffect {
            anchors.fill: parent
            source: drawingLogoImage
            colorization: 1
            colorizationColor: Theme.textSoft
        }
        // Gira despacio y late mientras se crea.
        RotationAnimation on rotation {
            running: drawingBox.visible
            from: 0
            to: 360
            duration: 6000
            loops: Animation.Infinite
        }
        SequentialAnimation on opacity {
            running: drawingBox.visible
            loops: Animation.Infinite
            NumberAnimation { to: 0.4; duration: 900; easing.type: Easing.InOutSine }
            NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
        }
    }
    Label {
        objectName: "imageInProgressText"
        anchors.top: drawingLogo.bottom
        anchors.topMargin: 16
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width - 24
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        // Los pasos ya van en la esquina.
        text: drawingBox.activity.replace(/\s+\d+\s+\S+\s+\d+$/, "")
        font.pixelSize: Theme.fontSmall
        color: Theme.textDim
    }
    Label {
        objectName: "imageProgress"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        visible: text !== ""
        text: drawingBox.job && drawingBox.job.steps > 0
              ? Math.round(100 * drawingBox.job.step / drawingBox.job.steps) + " %" : ""
        font.pixelSize: Theme.fontSmall
        font.features: { "tnum": 1 }
        color: Theme.textSoft
    }
}
