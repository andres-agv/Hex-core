import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// La barra lateral. Arriba, el modo (HexChat, HexAgent o HexStudio); en medio,
// las conversaciones (`ConversationList`) o lo hecho en el Estudio
// (`StudioList`), y al pie el motor, el aviso de versión nueva y Ajustes. Con
// los ajustes abiertos es su menú de secciones. Lo que se pulsa se pide con
// señales: la ventana decide qué se enseña.
Rectangle {
    id: sidebar
    required property ChatSession chat
    required property AppUpdater updater
    required property EngineManager engines
    required property AppSettings settings
    // El Estudio en esta ventana (qué se mira y con qué modelo).
    required property StudioState studio
    required property Watchers watchers
    // El nombre del modelo cargado, para la tarjeta del motor.
    property string loadedModelName: ""
    // Hay un motor más nuevo que el instalado.
    property bool engineUpdate: false
    // Lo que se baja mientras falta el motor o el modelo (ver Main).
    property string pendingSetup: ""
    readonly property bool anyUpdate: updater.updateAvailable || engineUpdate
    // Se enseñan los ajustes: la barra es su menú.
    property bool showSettings: false
    // Las secciones de los ajustes (`sections` de Main.qml) y la elegida.
    property var sections: []
    property int settingsSection: 0
    signal hideRequested()
    signal settingsRequested()
    signal updatesRequested()
    signal conversationRequested()
    signal sectionChosen(int page)
    // Pulsaron la tarjeta del motor: Configuración › Motor y modelo.
    signal engineRequested()
    // La salida de algo que sigue en marcha, para verla en el panel.
    signal logRequested(string path)

    objectName: "sidebar"
    // Con los ajustes abiertos es su menú: entonces siempre está.
    Layout.preferredWidth: Theme.sidebarWidth
    Layout.fillHeight: true
    // El fondo es el de la ventana, que es la que sabe de esquinas redondas.
    color: "transparent"

    // Con la conversación: las conversaciones guardadas.
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        // El botón de plegar, a la altura de la barra de arriba (`TitleStrip`).
        anchors.topMargin: (Theme.barHeight - 32) / 2
        spacing: 4
        visible: !sidebar.showSettings

        RowLayout {
            spacing: 4
            SidebarButton {
                objectName: "closeSidebar"
                hint: qsTr("Hide the sidebar")
                onClicked: sidebar.hideRequested()
            }
            // El modo: el chat de siempre o el agente, cada uno con sus
            // conversaciones. Los nombres son propios: no se traducen.
            Label {
                objectName: "modeTitle"
                Layout.fillWidth: true
                Layout.leftMargin: 4
                text: sidebar.studio.open ? "HexStudio" : sidebar.chat.mode === "agent" ? "HexAgent" : "HexChat"
                font.pixelSize: 16
                font.weight: Font.Bold
                color: Theme.text
                elide: Text.ElideRight
            }
            // Se cambia con el interruptor. A media respuesta no se pasa del
            // chat al agente ni al revés; al Estudio, que solo es mirar, sí.
            ModeSwitch {
                objectName: "modeSwitch"
                readonly property string conversing: sidebar.chat.mode === "agent" ? "agent" : "chat"
                readonly property bool answering: sidebar.chat.state === ChatSession.Generating
                value: sidebar.studio.open ? "studio" : conversing
                choices: [
                    { value: "chat", icon: "message-square", name: "modeChat", blocked: answering && conversing !== "chat",
                      hint: "HexChat · " + qsTr("Talk with the model: the web, documents and images.") },
                    { value: "agent", icon: "terminal", name: "modeAgent", blocked: answering && conversing !== "agent",
                      hint: "HexAgent · " + qsTr("The model works on this computer with the tools you give it.") },
                    { value: "studio", icon: "clapperboard", name: "modeStudio", blocked: false,
                      hint: "HexStudio · " + qsTr("Create images and videos with a form, without a conversation.") }
                ]
                onChosen: value => {
                    sidebar.studio.open = value === "studio"
                    if (value !== "studio")
                        sidebar.chat.mode = value
                }
            }
        }

        ConversationList {
            visible: !sidebar.studio.open
            chat: sidebar.chat
            watchers: sidebar.watchers
            Layout.fillWidth: true
            Layout.fillHeight: true
            onLogRequested: path => sidebar.logRequested(path)
        }
        StudioList {
            visible: sidebar.studio.open
            studio: sidebar.studio
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        // Una raya separa de la lista el pie de la barra (el motor, el aviso
        // de versión nueva, si lo hay, y Ajustes).
        Rectangle {
            objectName: "sidebarFooterLine"
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.topMargin: 4
            Layout.bottomMargin: 6
            color: Theme.hairline
        }

        EngineCard {
            chat: sidebar.chat
            settings: sidebar.settings
            studio: sidebar.studio
            modelName: sidebar.loadedModelName
            pendingSetup: sidebar.pendingSetup
            Layout.fillWidth: true
            Layout.bottomMargin: 2
            onClicked: sidebar.engineRequested()
        }

        // Hay una versión nueva de Hex: se dice aquí, sin molestar, y
        // lleva a Ajustes › Actualizaciones.
        HxButton {
            objectName: "updateNotice"
            visible: sidebar.anyUpdate
            kind: "quiet"
            align: Text.AlignLeft
            text: sidebar.updater.updateAvailable && sidebar.engineUpdate
                  ? qsTr("Hex and engine updates")
                  : sidebar.updater.updateAvailable ? qsTr("Hex %1 is available").arg(sidebar.updater.available.version || "")
                  : qsTr("Engine %1 is available").arg(sidebar.engines.available.version || "")
            leftPadding: 11 + 16 + 9
            Layout.fillWidth: true
            onClicked: sidebar.updatesRequested()
            HxIcon {
                x: 11
                anchors.verticalCenter: parent.verticalCenter
                name: "refresh-cw"
                tone: Theme.accent
            }
        }
        HxButton {
            objectName: "openSettings"
            kind: "quiet"
            quietText: Theme.text
            align: Text.AlignLeft
            text: qsTr("Settings")
            leftPadding: 11 + 16 + 9
            Layout.fillWidth: true
            onClicked: sidebar.settingsRequested()
            GearIcon {
                objectName: "settingsGear"
                x: 11
                anchors.verticalCenter: parent.verticalCenter
                tone: Theme.text
            }
        }
    }

    // Con los ajustes: su menú.
    // Arriba, volver, como una línea discreta; debajo, las secciones por
    // grupos. La elegida, como la conversación abierta: fondo suave, el icono
    // del acento y una raya del acento a la izquierda.
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 2
        visible: sidebar.showSettings

        AbstractButton {
            id: backButton
            objectName: "closeSettings"
            text: sidebar.studio.open ? qsTr("Back to the Studio") : qsTr("Back to the conversation")
            Accessible.name: text
            hoverEnabled: true
            Layout.fillWidth: true
            Layout.bottomMargin: 4
            implicitHeight: 34
            onClicked: sidebar.conversationRequested()
            background: Rectangle {
                radius: Theme.radius
                color: backButton.hovered ? Theme.surface : "transparent"
            }
            contentItem: Text {
                text: backButton.text
                leftPadding: 10 + 16 + 8
                font.pixelSize: Theme.fontSize
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                color: backButton.hovered ? Theme.text : Theme.textMuted
            }
            HxIcon {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                name: "arrow-left"
                tone: backButton.contentItem.color
            }
        }
        Repeater {
            model: sidebar.sections
            ColumnLayout {
                id: sectionEntry
                required property var modelData
                required property int index
                // El nombre del grupo, encima de su primera sección.
                readonly property bool opensGroup: index === 0
                                                   || sidebar.sections[index - 1].group !== modelData.group
                readonly property bool chosen: modelData.page === sidebar.settingsSection
                Layout.fillWidth: true
                spacing: 2
                // Como los grupos de fechas de las conversaciones.
                Label {
                    visible: sectionEntry.opensGroup
                    text: sectionEntry.modelData.group.toLocaleUpperCase()
                    font.pixelSize: Theme.fontSmall - 1
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1.4
                    color: Theme.textDim
                    leftPadding: 10
                    topPadding: sectionEntry.index === 0 ? 8 : 18
                    bottomPadding: 4
                }
                AbstractButton {
                    id: sectionButton
                    objectName: "settingsSection"
                    text: sectionEntry.modelData.name
                    enabled: sectionEntry.modelData.ready
                    checked: sectionEntry.chosen
                    hoverEnabled: true
                    Layout.fillWidth: true
                    implicitHeight: 36
                    Accessible.name: text
                    onClicked: sidebar.sectionChosen(sectionEntry.modelData.page)
                    background: Rectangle {
                        radius: Theme.radius
                        color: sectionEntry.chosen ? Theme.surface
                             : sectionButton.hovered && sectionButton.enabled ? Theme.surface : "transparent"
                        Rectangle {
                            objectName: "sectionMark"
                            visible: sectionEntry.chosen
                            x: -12
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3
                            height: parent.height - 18
                            radius: 1.5
                            color: Theme.accent
                        }
                    }
                    contentItem: RowLayout {
                        spacing: 0
                        Text {
                            text: sectionButton.text
                            leftPadding: 10 + 16 + 11
                            font.pixelSize: Theme.fontSize + 1
                            font.weight: sectionEntry.chosen ? Font.Medium : Font.Normal
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: !sectionButton.enabled ? Theme.textDim
                                 : sectionEntry.chosen || sectionButton.hovered ? Theme.text
                                 : Theme.textSoft
                        }
                        // Lo que aún no existe lo dice, en vez de solo apagarse.
                        Label {
                            visible: !sectionEntry.modelData.ready
                            text: qsTr("Soon")
                            font.pixelSize: Theme.fontSmall - 1
                            color: Theme.textDim
                            leftPadding: 7
                            rightPadding: 7
                            topPadding: 1
                            bottomPadding: 1
                            Layout.rightMargin: 8
                            background: Rectangle {
                                radius: height / 2
                                color: "transparent"
                                border.width: 1
                                border.color: Theme.hairline
                            }
                        }
                    }
                    HxIcon {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: sectionEntry.modelData.icon
                        tone: !sectionButton.enabled ? Theme.textDim
                            : sectionEntry.chosen ? Theme.accent
                            : sectionButton.hovered ? Theme.text : Theme.textSoft
                    }
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
