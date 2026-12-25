import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// La barra de arriba, a la derecha de la barra lateral: donde el sistema pone
// el título va lo de Hex. El modelo que trabaja y su estado, el botón del panel
// lateral y, con la barra lateral plegada, los dos que la sustituyen. Lo que
// queda libre sirve para mover la ventana (eso lo hace `Main.qml`).
Item {
    id: strip
    required property ChatSession chat
    required property AppSettings settings
    required property StudioState studio
    property string loadedModelName: ""
    property string imageModelName: ""
    property string pendingSetup: ""
    property var textModels: []
    property var imageModels: []
    // Se ven los ajustes: del modelo y del panel no hay nada que enseñar.
    property bool showSettings: false
    property bool sidebarOpen: true
    property bool sidePanelOpen: false
    // El sitio que ocupan a la derecha los botones de la ventana.
    property real buttonsRoom: 0
    signal sidebarRequested()
    signal sidePanelToggled()
    signal engineSettingsRequested()
    signal modelsWanted()

    implicitHeight: Theme.barHeight

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: strip.sidebarOpen || strip.showSettings ? 4 : Theme.panelGap + 2
        anchors.rightMargin: strip.buttonsRoom + 6
        spacing: 2

        // Con la barra plegada: el botón que la devuelve y conversación nueva.
        SidebarButton {
            objectName: "openSidebar"
            visible: !strip.sidebarOpen && !strip.showSettings
            hint: qsTr("Show the sidebar")
            onClicked: strip.sidebarRequested()
        }
        HxButton {
            id: newConversationFolded
            objectName: "newConversationFolded"
            visible: !strip.sidebarOpen && !strip.showSettings && !strip.studio.open
            kind: "quiet"
            padding: 7
            leftPadding: 8
            rightPadding: 8
            hint: qsTr("New conversation")
            enabled: strip.chat.state === ChatSession.Ready
            onClicked: strip.chat.newConversation()
            contentItem: Item {
                implicitWidth: 18
                implicitHeight: 18
                HxIcon {
                    anchors.centerIn: parent
                    name: "plus"
                    size: 18
                    tone: newConversationFolded.enabled ? Theme.text : Theme.textDim
                }
            }
        }
        ConversationHeader {
            visible: !strip.showSettings && !strip.studio.open
            chat: strip.chat
            settings: strip.settings
            pendingSetup: strip.pendingSetup
            loadedModelName: strip.loadedModelName
            imageModelName: strip.imageModelName
            textModels: strip.textModels
            imageModels: strip.imageModels
            onEngineSettingsRequested: strip.engineSettingsRequested()
            onModelsWanted: strip.modelsWanted()
            Layout.fillWidth: true
            Layout.leftMargin: 6
        }
        StudioHeader {
            visible: !strip.showSettings && strip.studio.open
            studio: strip.studio
            onEngineSettingsRequested: strip.engineSettingsRequested()
            onModelsWanted: strip.modelsWanted()
            Layout.fillWidth: true
            Layout.leftMargin: 6
        }
        Item {
            visible: strip.showSettings
            Layout.fillWidth: true
        }
        SidebarButton {
            objectName: "sidePanelToggle"
            visible: !strip.showSettings && !strip.studio.open
            onRight: true
            marked: strip.sidePanelOpen
            hint: strip.sidePanelOpen ? qsTr("Hide the side panel") : qsTr("Show the side panel")
            onClicked: strip.sidePanelToggled()
        }
    }
}
