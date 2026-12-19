import QtQuick
import QtQuick.Controls

// Un documento adjunto: su tipo, su nombre y, si no cupo entero, que se recortó.
Rectangle {
    id: chip
    property string name
    property bool truncated: false
    // Aún sin enviar: no cabrá entero, y el modelo lo leerá por tramos.
    property bool partial: false
    property bool removable: false
    signal removed()
    readonly property string kind: {
        const dot = name.lastIndexOf(".")
        return dot > 0 && name.length - dot <= 6 ? name.substring(dot + 1).toUpperCase() : "TXT"
    }
    implicitWidth: chipRow.implicitWidth + (removable ? 12 : 22)
    implicitHeight: 36
    radius: Theme.radius
    color: Theme.surface
    border.color: Theme.hairline
    Row {
        id: chipRow
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: kindLabel.implicitWidth + 10
            height: 20
            radius: 4
            color: Theme.surfaceHover
            Label {
                id: kindLabel
                anchors.centerIn: parent
                text: chip.kind
                font.pixelSize: 10
                font.bold: true
                color: Theme.accent
            }
        }
        Label {
            objectName: "documentName"
            anchors.verticalCenter: parent.verticalCenter
            text: chip.name
            elide: Text.ElideMiddle
            font.pixelSize: Theme.fontSmall
            color: Theme.textSoft
            width: Math.min(implicitWidth, 240)
        }
        Label {
            objectName: "documentTruncated"
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.truncated
            text: qsTr("trimmed to fit")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
        }
        Label {
            objectName: "documentPartial"
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.partial
            text: qsTr("read in parts")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
            ToolTip.text: qsTr("It does not fit whole in the model's context: it gets the beginning and reads the rest in parts.")
            ToolTip.visible: partialHover.hovered
            ToolTip.delay: 400
            HoverHandler { id: partialHover }
        }
        HxButton {
            objectName: "removeDocument"
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.removable
            kind: "quiet"
            text: "✕"
            font.pixelSize: Theme.fontSmall
            padding: 4
            leftPadding: 6
            rightPadding: 6
            hint: qsTr("Remove document")
            onClicked: chip.removed()
        }
    }
}
