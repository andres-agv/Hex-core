import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Una herramienta del agente va a cambiar algo y pide permiso: lo que tocaría
// (cosa por cosa, con lo que ocupa) y los dos botones. Va arriba, dentro de la
// caja de escritura, que crece para que quepa (`Composer`). No se hace nada
// hasta que la persona contesta; parar la respuesta es decir que no. Que no
// tiene vuelta atrás lo dice el aviso, sin colores aparte.
Rectangle {
    id: card
    // Lo que pide (`ChatSession::permission`): título, texto, cosas, total y botones.
    required property var asked
    signal answered(bool allowed)

    readonly property var items: asked.items || []
    readonly property bool permanent: asked.permanent === true
    // Un comando (`run_command`): se enseña entero, y en rojo si es delicado.
    readonly property string command: asked.command || ""
    readonly property string danger: asked.danger || ""
    // Se contesta una vez: los botones no repiten mientras la sesión lo recoge.
    property bool sent: false
    onAskedChanged: sent = false

    objectName: "permissionCard"
    implicitHeight: content.implicitHeight + 16
    color: "transparent"

    ColumnLayout {
        id: content
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 6; leftMargin: 10; topMargin: 4 }
        spacing: 6
        RowLayout {
            spacing: 8
            HxIcon {
                name: card.command !== "" ? "terminal" : card.permanent ? "trash" : "hard-drive"
                size: 15
                tone: Theme.textSoft
            }
            Label {
                objectName: "permissionTitle"
                Layout.fillWidth: true
                text: card.asked.title || ""
                font.pixelSize: Theme.fontSize + 1
                font.weight: Font.DemiBold
                color: Theme.text
                wrapMode: Text.Wrap
            }
        }
        Label {
            objectName: "permissionWarning"
            Layout.fillWidth: true
            text: card.asked.text || ""
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSize
            color: Theme.textSoft
        }
        // El comando tal cual se ejecutaría: se puede seleccionar y copiar.
        Rectangle {
            objectName: "permissionCommand"
            Layout.fillWidth: true
            Layout.topMargin: 2
            visible: card.command !== ""
            implicitHeight: Math.min(commandText.implicitHeight, 180) + 16
            radius: 8
            color: Theme.codeBackground
            border.width: 1
            border.color: card.danger !== "" ? Theme.danger : Theme.hairline
            Flickable {
                anchors { fill: parent; margins: 8 }
                clip: true
                contentHeight: commandText.implicitHeight
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                TextEdit {
                    id: commandText
                    width: parent.width
                    text: card.command
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    textFormat: TextEdit.PlainText
                    font.family: "Cascadia Mono, Consolas, monospace"
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.text
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                }
            }
        }
        Label {
            objectName: "permissionDanger"
            Layout.fillWidth: true
            visible: card.danger !== ""
            text: qsTr("Careful. %1").arg(card.danger)
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSize
            font.weight: Font.DemiBold
            color: Theme.danger
        }        ListView {
            id: list
            objectName: "permissionItems"
            Layout.fillWidth: true
            Layout.topMargin: 2
            Layout.preferredHeight: Math.min(contentHeight, 200)
            visible: card.items.length > 0
            clip: true
            spacing: 2
            interactive: contentHeight > height
            model: card.items
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: list.width - 12
                spacing: 10
                HxIcon {
                    name: modelData.folder ? "hard-drive" : "file-text"
                    size: 14
                    tone: Theme.textDim
                }
                Label {
                    objectName: "permissionPath"
                    Layout.fillWidth: true
                    text: modelData.path
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.text
                }
                Label {
                    text: modelData.folder && modelData.size !== "" ? qsTr("%1 · %L2 files").arg(modelData.size).arg(modelData.files)
                                                                    : modelData.size
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.textSoft
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Label {
                objectName: "permissionTotal"
                Layout.fillWidth: true
                visible: (card.asked.total || "") !== ""
                text: qsTr("In total: %1").arg(card.asked.total || "")
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Item { Layout.fillWidth: true; visible: !(card.asked.total) }
            HxButton {
                objectName: "permissionDeny"
                text: card.asked.decline || ""
                fill: Theme.control
                fillHover: Theme.controlHover
                enabled: !card.sent
                onClicked: { card.sent = true; card.answered(false) }
            }
            // El sí, del acento.
            HxButton {
                objectName: "permissionAllow"
                text: card.asked.accept || ""
                kind: "accent"
                enabled: !card.sent
                onClicked: { card.sent = true; card.answered(true) }
            }
        }
    }
}
