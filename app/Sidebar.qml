import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// La barra lateral. Con la conversación: conversación nueva, las guardadas
// (con su buscador), el aviso de versión nueva y Ajustes. Con los ajustes
// abiertos es su menú de secciones. Lo que se pulsa se pide con señales: la
// ventana decide qué se enseña.
Rectangle {
    id: sidebar
    required property ChatSession chat
    required property AppUpdater updater
    required property EngineManager engines
    required property AppSettings settings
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

    // El nombre de cada grupo de conversaciones (`period` del modelo).
    function periodName(period) {
        switch (Number(period)) {
        case 0: return qsTr("Today")
        case 1: return qsTr("Yesterday")
        case 2: return qsTr("Previous 7 days")
        case 3: return qsTr("Previous 30 days")
        case 5: return qsTr("Pinned")
        }
        return qsTr("Older")
    }

    HxDialog {
        id: confirmDelete
        objectName: "confirmDelete"
        // Sobre toda la ventana, no solo sobre la barra.
        parent: Overlay.overlay
        property var target: 0
        property string targetTitle: ""
        title: qsTr("Delete conversation")
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, (parent ? parent.width : 468) - 48)

        Label {
            width: confirmDelete.availableWidth
            text: qsTr("Delete “%1”? This cannot be undone.").arg(confirmDelete.targetTitle)
            wrapMode: Text.Wrap
        }

        footer: DialogButtonBox {
            HxButton {
                objectName: "confirmDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    sidebar.chat.deleteConversation(confirmDelete.target)
                    confirmDelete.close()
                }
            }
            HxButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmDelete.close()
            }
        }
    }

    // El permiso que pide una herramienta del agente antes de cambiar algo.
    PermissionDialog {
        chat: sidebar.chat
    }
    AgentToolsDialog {
        id: agentToolsDialog
        chat: sidebar.chat
    }

    objectName: "sidebar"
    // Con los ajustes abiertos es su menú: entonces siempre está.
    Layout.preferredWidth: Theme.sidebarWidth
    Layout.fillHeight: true
    color: Theme.sidebar

    // Con la conversación: las conversaciones guardadas.
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        // El botón de plegar, a la altura de la cabecera de la conversación.
        anchors.topMargin: 0
        spacing: 4
        visible: !sidebar.showSettings

        RowLayout {
            spacing: 4
            SidebarButton {
                objectName: "closeSidebar"
                hint: qsTr("Hide the sidebar")
                onClicked: sidebar.hideRequested()
            }
            // El modo, con su desplegable: el chat de siempre o el agente,
            // cada uno con sus conversaciones. Los nombres son propios: no
            // se traducen. A media respuesta no se cambia.
            AbstractButton {
                id: modeButton
                objectName: "modeButton"
                Layout.fillWidth: true
                implicitHeight: 30
                enabled: sidebar.chat.state !== ChatSession.Generating
                Accessible.name: modeTitle.text
                onClicked: modeMenu.visible ? modeMenu.close() : modeMenu.open()
                background: Rectangle {
                    radius: 8
                    color: modeButton.hovered || modeMenu.visible ? Theme.surfaceHover : "transparent"
                }
                contentItem: Row {
                    leftPadding: 2
                    spacing: 6
                    Label {
                        id: modeTitle
                        objectName: "modeTitle"
                        anchors.verticalCenter: parent.verticalCenter
                        text: sidebar.chat.mode === "agent" ? "HexAgent" : "HexChat"
                        font.pixelSize: 16
                        font.weight: Font.Bold
                        color: Theme.text
                    }
                    HxIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "chevron-down"
                        size: 14
                        tone: Theme.textDim
                        rotation: modeMenu.visible ? 180 : 0
                    }
                }
                PopupCard {
                    id: modeMenu
                    objectName: "modeMenu"
                    y: modeButton.height + 4
                    ColumnLayout {
                        spacing: 2
                        ChoiceRow {
                            objectName: "modeChat"
                            Layout.fillWidth: true
                            text: "HexChat"
                            detail: qsTr("Talk with the model: the web, documents and images.")
                            chosen: sidebar.chat.mode !== "agent"
                            onClicked: {
                                modeMenu.close()
                                sidebar.chat.mode = "chat"
                            }
                        }
                        ChoiceRow {
                            objectName: "modeAgent"
                            Layout.fillWidth: true
                            text: "HexAgent"
                            detail: qsTr("The model works on this computer with the tools you give it.")
                            chosen: sidebar.chat.mode === "agent"
                            onClicked: {
                                modeMenu.close()
                                sidebar.chat.mode = "agent"
                            }
                        }
                    }
                }
            }
        }

        // Conversación nueva: una fila con su icono, como la de Ajustes.
        HxButton {
            id: newConversationRow
            objectName: "newConversation"
            kind: "quiet"
            align: Text.AlignLeft
            text: qsTr("New conversation")
            quietText: Theme.text
            leftPadding: 11 + 16 + 9
            Layout.fillWidth: true
            Layout.topMargin: 4
            enabled: sidebar.chat.state === ChatSession.Ready
            onClicked: sidebar.chat.newConversation()
            HxIcon {
                x: 11
                anchors.verticalCenter: parent.verticalCenter
                name: "plus"
                tone: newConversationRow.enabled ? Theme.text : Theme.textDim
            }
        }

        // En modo agente, las herramientas encendidas: se eligen en su
        // diálogo (el +, o cualquiera de ellas) y valen para todas las
        // conversaciones.
        ColumnLayout {
            objectName: "agentTools"
            visible: sidebar.chat.mode === "agent"
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 2
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Tools").toLocaleUpperCase()
                    font.pixelSize: Theme.fontSmall - 1
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1.4
                    color: Theme.textDim
                    leftPadding: 10
                }
                AbstractButton {
                    id: chooseTools
                    objectName: "agentToolsChoose"
                    text: qsTr("Choose tools")
                    implicitWidth: 26
                    implicitHeight: 26
                    Accessible.name: text
                    ToolTip.text: text
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: agentToolsDialog.open()
                    background: Rectangle {
                        radius: 8
                        color: chooseTools.hovered ? Theme.surfaceHover : "transparent"
                    }
                    contentItem: Item {
                        HxIcon {
                            anchors.centerIn: parent
                            name: "plus"
                            size: 15
                            tone: Theme.textSoft
                        }
                    }
                }
            }
            Repeater {
                // Los temas encendidos, cada uno con cuántos permisos tiene.
                model: sidebar.chat.agentCatalog.filter(tool => tool.within === "" && sidebar.chat.agentTools.indexOf(tool.id) >= 0)
                AbstractButton {
                    id: activeTool
                    required property var modelData
                    // De lo que cuelga del tema, cuánto hay encendido: el
                    // número y no los nombres, que con un tema grande no caben.
                    readonly property var options: sidebar.chat.agentCatalog.filter(tool => tool.within === modelData.id)
                    readonly property int active: options.filter(tool => sidebar.chat.agentTools.indexOf(tool.id) >= 0).length
                    readonly property string extras: options.length === 0 ? ""
                        : qsTr("%1 of %2 permissions on").arg(active).arg(options.length)
                    objectName: "agentTool"
                    Layout.fillWidth: true
                    implicitHeight: activeRow.implicitHeight + 14
                    text: modelData.title
                    Accessible.name: extras === "" ? text : text + ", " + extras
                    ToolTip.text: extras
                    ToolTip.visible: hovered && extras !== ""
                    ToolTip.delay: 600
                    onClicked: agentToolsDialog.open()
                    background: Rectangle {
                        radius: 8
                        color: activeTool.hovered ? Theme.surfaceHover : "transparent"
                    }
                    contentItem: Item {
                        RowLayout {
                            id: activeRow
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10
                            HxIcon {
                                name: activeTool.modelData.icon
                                size: 16
                                tone: Theme.accent
                            }
                            Label {
                                text: activeTool.text
                                font.pixelSize: Theme.fontSize
                                color: Theme.text
                                elide: Text.ElideRight
                                Layout.maximumWidth: activeRow.width - 90
                            }
                            // Cuántos permisos del tema hay encendidos, en una
                            // píldora de solo contorno: «2/3».
                            Rectangle {
                                visible: activeTool.options.length > 0
                                implicitWidth: count.implicitWidth + 14
                                implicitHeight: count.implicitHeight + 4
                                radius: height / 2
                                color: "transparent"
                                border.width: 1
                                border.color: activeTool.active > 0 ? Theme.accent : Theme.hairline
                                Label {
                                    id: count
                                    objectName: "agentToolExtras"
                                    anchors.centerIn: parent
                                    text: activeTool.active + "/" + activeTool.options.length
                                    font.pixelSize: Theme.fontSmall - 1
                                    color: activeTool.active > 0 ? Theme.accent : Theme.textDim
                                    Accessible.name: activeTool.extras
                                }
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }
                }
            }
            Label {
                objectName: "agentToolsNone"
                visible: sidebar.chat.agentTools.length === 0
                Layout.fillWidth: true
                leftPadding: 10
                text: qsTr("None turned on.")
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
            }
        }

        HxField {
            id: search
            objectName: "conversationSearch"
            visible: sidebar.chat.persistent && (saved.count > 0 || text !== "")
            placeholderText: qsTr("Search conversations")
            font.pixelSize: Theme.fontSmall
            padding: 5
            Layout.fillWidth: true
            Layout.topMargin: 10
            Layout.bottomMargin: 2
            onTextChanged: sidebar.chat.conversationFilter = text
            Keys.onEscapePressed: text = ""
        }
        Label {
            visible: sidebar.chat.persistent && saved.count === 0
            text: search.text !== "" ? qsTr("Nothing found.") : qsTr("No saved conversations yet.")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
            leftPadding: 6
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        ListView {
            id: saved
            objectName: "conversations"
            visible: sidebar.chat.persistent
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: sidebar.chat.conversations
            ScrollBar.vertical: ScrollBar {}
            // Por fechas: Hoy, Ayer, los 7 días de antes…, con su nombre
            // pequeño, en mayúsculas espaciadas, encima.
            section.property: "period"
            section.delegate: Label {
                required property string section
                objectName: "conversationPeriod"
                width: ListView.view ? ListView.view.width : 0
                text: sidebar.periodName(section).toLocaleUpperCase()
                font.pixelSize: Theme.fontSmall - 1
                font.weight: Font.DemiBold
                font.letterSpacing: 1.4
                color: Theme.textDim
                leftPadding: 10
                topPadding: 14
                bottomPadding: 6
            }

            delegate: ConversationRow {
                chat: sidebar.chat
                onDeleteRequested: (conversationId, title) => {
                    confirmDelete.target = conversationId
                    confirmDelete.targetTitle = title
                    confirmDelete.open()
                }
            }
        }
        Item {
            visible: !sidebar.chat.persistent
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
            text: qsTr("Back to the conversation")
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
