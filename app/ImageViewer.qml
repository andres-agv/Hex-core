import QtQuick
import QtQuick.Controls

// El visor: la imagen en grande sobre el chat, con guardar, abrir fuera y
// cerrar. Escape o un clic fuera de la imagen lo cierran.
Popup {
    id: imageViewer
    objectName: "imageViewer"
    property var image: null
    // Quien guarda las imágenes.
    required property FileActions fileActions
    function show(picture) {
        image = picture
        open()
    }
    parent: Overlay.overlay
    x: 0
    y: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Item {}
    background: Rectangle { color: Qt.rgba(0, 0, 0, 0.9) }
    contentItem: Item {
        MouseArea {
            anchors.fill: parent
            onClicked: imageViewer.close()
        }
        // Con fondo transparente, cuadros detrás de la imagen.
        Canvas {
            objectName: "viewerChecker"
            x: viewerImage.x + (viewerImage.width - viewerImage.paintedWidth) / 2
            y: viewerImage.y + (viewerImage.height - viewerImage.paintedHeight) / 2
            width: viewerImage.paintedWidth
            height: viewerImage.paintedHeight
            visible: imageViewer.image !== null && imageViewer.image.transparent === true
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                const side = 16
                for (let y = 0; y < height; y += side)
                    for (let x = 0; x < width; x += side) {
                        ctx.fillStyle = ((x + y) / side) % 2 === 0 ? "#4a4a4a" : "#3a3a3a"
                        ctx.fillRect(x, y, side, side)
                    }
            }
        }
        Image {
            id: viewerImage
            objectName: "viewerImage"
            anchors.fill: parent
            anchors.margins: 56
            source: imageViewer.image ? imageViewer.image.url : ""
            asynchronous: true
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            // Un clic sobre la imagen no la cierra.
            MouseArea {
                anchors.centerIn: parent
                width: viewerImage.paintedWidth
                height: viewerImage.paintedHeight
            }
        }
        Row {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 12
            spacing: 4
            PictureButton {
                objectName: "viewerSave"
                icon: "download"
                hint: qsTr("Save the image where you choose")
                onClicked: imageViewer.fileActions.askToSaveImage(imageViewer.image)
            }
            PictureButton {
                objectName: "viewerOpen"
                icon: "external-link"
                hint: qsTr("Open with the system viewer")
                onClicked: Qt.openUrlExternally(imageViewer.image.url)
            }
            PictureButton {
                objectName: "viewerClose"
                icon: "x"
                hint: qsTr("Close")
                onClicked: imageViewer.close()
            }
        }
    }
}
