import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// Las imágenes que creó el modelo, encima de su respuesta: cada una
// con lo que se usó para hacerla, plegado, y para guardarla. Con
// las esquinas redondeadas; pulsarla la abre entera con el visor.
Column {
    id: picture
    objectName: "generatedImage"
    required property var modelData
    // El ancho de la columna y quien guarda los archivos.
    property real columnWidth: 0
    required property FileActions fileActions
    // Pide abrirla en grande.
    signal opened(var picture)
    // Cabe en un cuadro de Theme.pictureBox (y en la columna), con su forma.
    readonly property real fit: modelData.width > 0 && modelData.height > 0
        ? Math.min(Theme.pictureBox / modelData.width, Theme.pictureBox / modelData.height,
                   picture.columnWidth / modelData.width) : 0
    readonly property real shownWidth: fit > 0 ? Math.round(modelData.width * fit)
                                               : Math.min(Theme.pictureBox, picture.columnWidth)
    readonly property real shownHeight: fit > 0 ? Math.round(modelData.height * fit) : shownWidth
    property bool details: false
    width: picture.columnWidth
    spacing: 4
    bottomPadding: 8
    Item {
        objectName: "generatedPicture"
        width: picture.shownWidth
        height: picture.shownHeight
        // La imagen y, abajo, un degradado oscuro para los botones;
        // las dos con las esquinas redondeadas.
        Item {
            id: pictureContent
            anchors.fill: parent
            visible: false
            layer.enabled: true
            // Con fondo transparente, cuadros detrás, como en los editores.
            Canvas {
                anchors.fill: parent
                visible: picture.modelData.transparent === true
                onPaint: {
                    const ctx = getContext("2d")
                    const side = 12
                    for (let y = 0; y < height; y += side)
                        for (let x = 0; x < width; x += side) {
                            ctx.fillStyle = ((x + y) / side) % 2 === 0 ? "#4a4a4a" : "#3a3a3a"
                            ctx.fillRect(x, y, side, side)
                        }
                }
            }
            Image {
                anchors.fill: parent
                source: picture.modelData.url
                asynchronous: true
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 1024
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Math.min(64, parent.height / 3)
                gradient: Gradient {
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.6) }
                }
            }
        }
        Rectangle {
            id: pictureMask
            anchors.fill: parent
            radius: 12
            visible: false
            layer.enabled: true
        }
        MultiEffect {
            anchors.fill: parent
            source: pictureContent
            maskEnabled: true
            maskSource: pictureMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
        // Pulsar la imagen la abre en grande.
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: picture.opened(picture.modelData)
        }
        Row {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 8
            spacing: 2
            PictureButton {
                objectName: "imageDetailsToggle"
                icon: "info"
                hint: qsTr("How the image was made")
                active: picture.details
                onClicked: picture.details = !picture.details
            }
            PictureButton {
                objectName: "saveImage"
                icon: "download"
                hint: qsTr("Save the image where you choose")
                onClicked: picture.fileActions.askToSaveImage(picture.modelData)
            }
            PictureButton {
                objectName: "enlargeImage"
                icon: "maximize-2"
                hint: qsTr("Enlarge")
                onClicked: picture.opened(picture.modelData)
            }
        }
    }
    Label {
        objectName: "downloadNote"
        readonly property string note: picture.fileActions.downloadNotes[picture.modelData.url] || ""
        visible: note !== ""
        text: note
        font.pixelSize: Theme.fontSmall
        color: Theme.textMuted
        elide: Text.ElideMiddle
        width: Math.min(implicitWidth, picture.shownWidth)
    }
    TextEdit {
        objectName: "imageDetails"
        visible: picture.details
        width: Math.min(560, picture.columnWidth)
        readOnly: true
        selectByMouse: true
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.PlainText
        font.pixelSize: Theme.fontSmall
        color: Theme.textSoft
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        text: [picture.modelData.request ? qsTr("You asked: %1").arg(picture.modelData.request) : "",
               qsTr("Prompt: %1").arg(picture.modelData.prompt),
               qsTr("Seed: %1  ·  Size: %2×%3  ·  Steps: %4").arg(picture.modelData.seed)
                   .arg(picture.modelData.width).arg(picture.modelData.height).arg(picture.modelData.steps),
               qsTr("Model: %1  ·  %2 s").arg(picture.modelData.model)
                   .arg(Number(picture.modelData.seconds).toLocaleString(Qt.locale(), "f", 1)),
               picture.modelData.edited ? qsTr("Made by changing the previous image") : ""]
              .filter(line => line !== "").join("\n")
    }
}
