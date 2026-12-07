import QtQuick
import QtQuick.Controls

// El razonamiento del modelo, plegado: se abre al pulsarlo.
Column {
    id: thought
    objectName: "thinkingBlock"
    property bool open: false
    // Aún no ha empezado a contestar: está razonando.
    property bool busy: false
    // El razonamiento.
    property string text: ""
    spacing: 4
    bottomPadding: 6

    HxButton {
        objectName: "thinkingToggle"
        kind: "quiet"
        x: -8
        padding: 4
        leftPadding: 8
        rightPadding: 8
        font.pixelSize: Theme.fontSmall
        text: (thought.open ? "▾  " : "▸  ")
              + (thought.busy ? qsTr("Thinking…") : qsTr("Thought process"))
        onClicked: thought.open = !thought.open
    }
    Row {
        visible: thought.open
        width: parent.width
        spacing: 12
        Rectangle {
            width: 2
            height: thoughtText.height
            radius: 1
            color: Theme.hairline
        }
        TextEdit {
            id: thoughtText
            width: parent.width - 14
            text: thought.open ? thought.text : ""
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            font.pixelSize: 13
            color: Theme.textMuted
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentText
        }
    }
}
