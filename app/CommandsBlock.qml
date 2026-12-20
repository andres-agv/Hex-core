import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Los comandos que ejecutó la respuesta (`run_command`), uno debajo de otro en
// el orden en que corrieron: cada uno, una línea con su icono, el comando y
// cómo acabó; pulsarla despliega el comando entero y lo que escribió. Se
// pueden seleccionar y copiar. Quedan con la respuesta al reabrirla.
Column {
    id: block
    objectName: "commands"
    // Cada uno: `command`, `output`, `exit`, `failed`, y si acaso `admin`,
    // `folder` (dónde corrió) y `ended` (refused, error, stopped, timeout, o
    // background: se dejó en marcha).
    property var commands: []
    width: parent.width
    spacing: 2
    bottomPadding: 6

    function status(c) {
        if (c.ended === "refused")
            return qsTr("permission not given")
        if (c.ended === "stopped")
            return qsTr("stopped")
        if (c.ended === "timeout")
            return qsTr("took too long")
        if (c.ended === "error")
            return qsTr("could not start")
        return c.failed ? qsTr("failed (code %1)").arg(c.exit) : ""
    }

    Repeater {
        model: block.commands
        Column {
            id: one
            objectName: "command"
            required property var modelData
            property bool open: false
            readonly property string firstLine: String(modelData.command || "").split("\n")[0]
            width: block.width
            spacing: 4

            // La línea: se pulsa para desplegar.
            Item {
                width: parent.width
                height: 26
                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -6
                    radius: 6
                    color: Theme.surfaceHover
                    visible: hover.hovered
                }
                RowLayout {
                    anchors.fill: parent
                    spacing: 7
                    HxIcon {
                        name: "terminal"
                        size: 14
                        tone: one.modelData.failed ? Theme.danger : Theme.textSoft
                    }
                    Label {
                        objectName: "commandLine"
                        Layout.fillWidth: true
                        text: one.firstLine
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        font.family: "Cascadia Mono, Consolas, monospace"
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textSoft
                    }
                    Label {
                        visible: one.modelData.admin === true
                        text: qsTr("admin")
                        font.pixelSize: Theme.fontSmall - 1
                        color: Theme.textMuted
                    }
                    Label {
                        objectName: "commandBackground"
                        visible: one.modelData.ended === "background"
                        text: qsTr("in the background")
                        font.pixelSize: Theme.fontSmall - 1
                        color: Theme.textMuted
                    }
                    Label {
                        objectName: "commandStatus"
                        visible: text !== ""
                        text: block.status(one.modelData)
                        font.pixelSize: Theme.fontSmall
                        color: Theme.danger
                    }
                    HxIcon {
                        name: "chevron-down"
                        size: 13
                        tone: Theme.textMuted
                        rotation: one.open ? 0 : -90
                    }
                }
                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: one.open = !one.open
                }
            }
            // Desplegado: el comando entero y su salida.
            Rectangle {
                objectName: "commandOutput"
                visible: one.open
                width: parent.width
                height: Math.min(detail.implicitHeight, 320) + 16
                radius: 8
                color: Theme.codeBackground
                border.width: 1
                border.color: Theme.hairline
                Flickable {
                    anchors { fill: parent; margins: 8 }
                    clip: true
                    contentHeight: detail.implicitHeight
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    TextEdit {
                        id: detail
                        width: parent.width
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        textFormat: TextEdit.PlainText
                        text: (one.modelData.folder ? one.modelData.folder + "\n" : "") +
                              "> " + (one.modelData.command || "") +
                              (one.modelData.output ? "\n\n" + one.modelData.output : "\n\n" + qsTr("(it wrote nothing)"))
                        font.family: "Cascadia Mono, Consolas, monospace"
                        font.pixelSize: Theme.fontSmall
                        color: Theme.text
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                    }
                }
            }
        }
    }
}
