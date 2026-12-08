import QtQuick
import QtQuick.Controls

// El razonamiento del modelo, plegado en una píldora: se abre al pulsarla.
// Mientras razona, el cerebro late y dice «Pensando…».
Column {
    id: thought
    objectName: "thinkingBlock"
    property bool open: false
    // Aún no ha empezado a contestar: está razonando.
    property bool busy: false
    // El razonamiento.
    property string text: ""
    spacing: 8
    bottomPadding: 6

    AbstractButton {
        id: toggle
        objectName: "thinkingToggle"
        text: thought.busy ? qsTr("Thinking…") : qsTr("Thought process")
        implicitHeight: 30
        implicitWidth: toggleRow.implicitWidth + 22
        Accessible.name: text
        onClicked: thought.open = !thought.open
        background: Rectangle {
            radius: height / 2
            color: toggle.hovered ? Theme.surfaceHover : Theme.surface
            border.width: 1
            border.color: Theme.hairline
        }
        contentItem: Item {
            Row {
                id: toggleRow
                anchors.centerIn: parent
                spacing: 7
                BrainIcon {
                    id: brain
                    anchors.verticalCenter: parent.verticalCenter
                    tone: Theme.accent
                    SequentialAnimation on opacity {
                        running: thought.busy
                        loops: Animation.Infinite
                        alwaysRunToEnd: true
                        NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutSine }
                    }
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: toggle.text
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.textSoft
                }
                HxIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-down"
                    size: 13
                    tone: Theme.textDim
                    rotation: thought.open ? 180 : 0
                }
            }
        }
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
