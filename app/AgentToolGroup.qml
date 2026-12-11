import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Un tema del catálogo del agente en la barra: la entrada con su marca, que lo
// carga o no en la conversación, y debajo, solo con ella puesta, una casilla
// por cada cosa del tema que cambia algo en el equipo.
ColumnLayout {
    id: group
    required property ChatSession chat
    // La entrada del catálogo que da nombre al tema.
    required property var head
    readonly property bool on: chat.agentTools.indexOf(head.id) >= 0
    readonly property var options: chat.agentCatalog.filter(tool => tool.within === head.id)
    spacing: 0

    // Pone o quita una herramienta; al quitar la del tema se van las suyas.
    function toggle(id) {
        const had = chat.agentTools.indexOf(id) >= 0
        const tools = chat.agentTools.filter(other => other !== id)
        if (!had)
            tools.push(id)
        chat.agentTools = tools
    }

    ChoiceRow {
        objectName: "agentTool"
        Layout.fillWidth: true
        implicitWidth: 0
        text: group.head.title
        detail: group.head.summary
        chosen: group.on
        enabled: group.chat.state !== ChatSession.Generating
        onClicked: group.toggle(group.head.id)
    }
    Repeater {
        model: group.on ? group.options : []
        AbstractButton {
            id: option
            required property var modelData
            readonly property bool chosen: group.chat.agentTools.indexOf(modelData.id) >= 0
            objectName: "agentOption"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            implicitHeight: 28
            text: modelData.title
            enabled: group.chat.state !== ChatSession.Generating
            Accessible.name: text
            Accessible.role: Accessible.CheckBox
            Accessible.checked: chosen
            hoverEnabled: true
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: modelData.summary
            onClicked: group.toggle(modelData.id)
            background: Rectangle {
                radius: 8
                color: option.hovered && option.enabled ? Theme.surfaceHover : "transparent"
            }
            contentItem: RowLayout {
                spacing: 8
                Item { implicitWidth: 2 }
                Rectangle {
                    implicitWidth: 14
                    implicitHeight: 14
                    radius: 3
                    color: option.chosen ? Theme.accent : "transparent"
                    border.width: 1
                    border.color: option.chosen ? Theme.accent : Theme.textDim
                    Label {
                        anchors.centerIn: parent
                        visible: option.chosen
                        text: "✓"
                        font.pixelSize: 10
                        font.weight: Font.Bold
                        color: Theme.card
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: option.text
                    font.pixelSize: Theme.fontSmall + 1
                    color: !option.enabled ? Theme.textDim : option.chosen ? Theme.text : Theme.textSoft
                    elide: Text.ElideRight
                }
            }
        }
    }
    Label {
        objectName: "agentOptionsNote"
        visible: group.on && group.options.length > 0
        Layout.fillWidth: true
        leftPadding: 20
        topPadding: 2
        text: qsTr("It asks you before changing anything.")
        font.pixelSize: Theme.fontSmall - 1
        color: Theme.textDim
        wrapMode: Text.Wrap
    }
}
