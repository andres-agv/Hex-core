import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Un hueco para una imagen de partida: se elige pulsándolo o soltándola encima.
// Con imagen la enseña, con su nombre y una equis para quitarla.
Rectangle {
    id: slot
    property string title: ""
    // La ruta de la imagen puesta; vacía, el hueco.
    property string path: ""
    readonly property bool full: path !== ""
    signal picked(string source)
    signal cleared()

    implicitWidth: 100
    implicitHeight: 70
    radius: 10
    color: drop.containsDrag ? Theme.surface : "transparent"
    border.width: full ? 0 : 1
    border.color: drop.containsDrag ? Theme.accent : area.containsMouse ? Theme.textMuted : Theme.hairline
    clip: true

    FileDialog {
        id: dialog
        title: slot.title
        nameFilters: [qsTr("Images") + " (*.png *.jpg *.jpeg *.bmp *.gif)"]
        onAccepted: slot.picked(selectedFile.toString())
    }
    DropArea {
        id: drop
        anchors.fill: parent
        onDropped: event => {
            if (event.hasUrls && event.urls.length > 0) {
                slot.picked(event.urls[0].toString())
                event.accept()
            }
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        Accessible.role: Accessible.Button
        Accessible.name: slot.title
        onClicked: dialog.open()
    }
    Column {
        visible: !slot.full
        anchors.centerIn: parent
        width: parent.width - 12
        spacing: 5
        HxIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: "plus"
            tone: area.containsMouse ? Theme.textSoft : Theme.textDim
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: slot.title
            font.pixelSize: Theme.fontSmall
            color: area.containsMouse ? Theme.textSoft : Theme.textDim
        }
    }
    StudioThumb {
        visible: slot.full
        anchors.fill: parent
        radius: slot.radius
        path: slot.path
    }
    Rectangle {
        visible: slot.full
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 26
        bottomLeftRadius: slot.radius
        bottomRightRadius: slot.radius
        color: Qt.rgba(0, 0, 0, 0.5)
        Label {
            anchors.centerIn: parent
            width: parent.width - 12
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: slot.title
            font.pixelSize: Theme.fontSmall - 1
            color: "white"
        }
    }
    Rectangle {
        visible: slot.full
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 3
        width: 24
        height: 24
        radius: 12
        color: Qt.rgba(0, 0, 0, 0.5)
        PictureButton {
            objectName: "studioSlotClear"
            anchors.fill: parent
            icon: "x"
            hint: qsTr("Remove")
            onClicked: slot.cleared()
        }
    }
}
