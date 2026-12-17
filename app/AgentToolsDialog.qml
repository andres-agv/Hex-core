import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Las herramientas del modo agente: el catálogo entero, por temas, cada cosa
// con su icono, lo que hace y su interruptor. Lo que cuelga de un tema va
// debajo y solo se puede encender con él. Lo elegido vale para todas las
// conversaciones de agente y se guarda.
HxDialog {
    id: dialog
    required property ChatSession chat
    readonly property bool busy: chat.state === ChatSession.Generating

    objectName: "agentToolsDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, (parent ? parent.width : 608) - 48)
    // Nunca más alto que la ventana: lo que no cabe se desplaza dentro.
    height: Math.min(implicitHeight, (parent ? parent.height : 800) - 48)
    title: qsTr("Agent tools")

    function has(id) { return chat.agentTools.indexOf(id) >= 0 }
    // Si el perfil del modelo cargado se la ofrece (agent_profile.hpp: lo que
    // cuelga de un tema vale si vale el tema).
    function offered(tool) {
        const tools = chat.agentProfile.tools
        return tools === undefined || tools.indexOf(tool.id) >= 0 || (tool.within !== "" && tools.indexOf(tool.within) >= 0)
    }
    // Enciende o apaga una; al apagar un tema se apaga lo que cuelga de él.
    function toggle(id) {
        const tools = chat.agentTools.filter(other => other !== id)
        if (!has(id))
            tools.push(id)
        chat.agentTools = tools
    }

    // Una fila: icono, nombre, lo que hace y el interruptor.
    component ToolRow: RowLayout {
        id: row
        required property var tool
        property bool sub: false
        property bool available: true
        spacing: 12
        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: row.sub ? 28 : 36
            implicitHeight: implicitWidth
            radius: 8
            color: Theme.control
            HxIcon {
                anchors.centerIn: parent
                name: row.tool.icon
                size: row.sub ? 15 : 19
                tone: dialog.has(row.tool.id) ? Theme.accent : Theme.textSoft
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                objectName: "agentToolTitle"
                text: row.tool.title
                font.pixelSize: row.sub ? Theme.fontSize - 1 : Theme.fontSize
                font.weight: row.sub ? Font.Normal : Font.DemiBold
                color: row.available ? Theme.text : Theme.textDim
            }
            Label {
                Layout.fillWidth: true
                text: row.tool.summary
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
                wrapMode: Text.Wrap
            }
            // Un tema que el modelo cargado no usa: sigue elegido, pero no se le
            // ofrece. Solo en los temas, no en lo que cuelga de ellos.
            Label {
                objectName: "agentToolNotOffered"
                Layout.fillWidth: true
                visible: !row.sub && !dialog.offered(row.tool)
                text: qsTr("Not offered to the model loaded now: its profile leaves it out.")
                font.pixelSize: Theme.fontSmall
                color: Theme.textSoft
                font.italic: true
                wrapMode: Text.Wrap
            }
        }
        HxSwitch {
            objectName: "agentToolSwitch"
            Layout.alignment: Qt.AlignTop
            text: row.tool.title
            on: dialog.has(row.tool.id)
            enabled: row.available && !dialog.busy
            onClicked: dialog.toggle(row.tool.id)
        }
    }

    ScrollView {
        id: scroller
        objectName: "agentToolsScroll"
        anchors.fill: parent
        readonly property bool scrolls: contentHeight > height + 1
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            // Hueco a la derecha para la barra cuando la hay.
            width: scroller.availableWidth - (scroller.scrolls ? 14 : 0)
            spacing: 14
            Label {
                Layout.fillWidth: true
                text: qsTr("What the agent can use. It stays like this for every agent conversation. "
                           + "Anything that changes something on this computer asks you first, every time.")
                wrapMode: Text.Wrap
                color: Theme.textSoft
            }
            Repeater {
                model: dialog.chat.agentCatalog.filter(tool => tool.within === "")
                ColumnLayout {
                    id: topic
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    ToolRow {
                        Layout.fillWidth: true
                        tool: topic.modelData
                    }
                    Repeater {
                        model: dialog.chat.agentCatalog.filter(tool => tool.within === topic.modelData.id)
                        ToolRow {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.leftMargin: 48
                            tool: modelData
                            sub: true
                            available: dialog.has(topic.modelData.id)
                        }
                    }
                }
            }
        }
    }

    footer: DialogButtonBox {
        HxButton {
            objectName: "agentToolsClose"
            text: qsTr("Close")
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            onClicked: dialog.close()
        }
    }
}
