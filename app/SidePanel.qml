import QtQuick
import QtQuick.Controls
import HexCore.Backend

// El panel lateral: ficheros del equipo y páginas de Internet abiertos al lado
// de la conversación, cada uno en su pestaña. Qué hay abierto lo lleva
// `PanelTabs`; aquí se pintan las pestañas y, debajo, la vista de cada una, que
// es un `PanelView`. Para enseñar una clase de cosa nueva: su vista, y su línea
// en `viewOf`. Solo enseña, salvo la mesa de trabajo del chat (`PanelDesk`),
// donde la persona pone los ficheros con los que trabaja el modelo.
Item {
    id: side
    objectName: "sidePanel"
    required property PanelTabs tabs
    required property FileActions fileActions
    // Los HTML del equipo pueden pedir piezas a Internet (el interruptor de la web).
    property bool network: false
    readonly property bool open: tabs.count > 0
    readonly property bool web: tabs.currentKind === "web"
    // La mesa de trabajo es del modo chat.
    readonly property bool deskAllowed: fileActions.chat.mode === "chat"

    // La vista de cada clase. Cada una en su fichero: las de PDF y las de
    // WebEngine traen módulos grandes que solo se cargan si hacen falta.
    function viewOf(kind) {
        switch (kind) {
        case "web": return "PanelWeb.qml"
        case "html": return "PanelHtml.qml"
        case "pdf": return "PanelPdf.qml"
        case "image": return "PanelImage.qml"
        case "desk": return "PanelDesk.qml"
        case "markdown":
        case "code":
        case "text": return "PanelText.qml"
        }
        return "PanelNone.qml"
    }

    // ---- Pestañas y botones ----
    Item {
        id: header
        visible: side.tabs.count > 0
        anchors.left: parent.left
        anchors.right: parent.right
        height: 40
        ListView {
            id: strip
            objectName: "panelTabs"
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: buttons.left
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            height: 28
            orientation: ListView.Horizontal
            spacing: 4
            clip: true
            model: side.tabs
            currentIndex: side.tabs.current
            delegate: Rectangle {
                id: chip
                required property int index
                required property string title
                readonly property bool chosen: index === side.tabs.current
                objectName: "panelTab"
                height: 28
                width: Math.min(chipRow.implicitWidth + 16, 220)
                radius: Theme.radius
                color: chosen ? Theme.surface : chipArea.containsMouse ? Theme.surfaceHover : "transparent"
                MouseArea {
                    id: chipArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: side.tabs.current = chip.index
                }
                Row {
                    id: chipRow
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: chip.title
                        elide: Text.ElideMiddle
                        width: Math.min(implicitWidth, 170)
                        font.pixelSize: Theme.fontSmall
                        color: chip.chosen ? Theme.text : Theme.textSoft
                    }
                    HxButton {
                        objectName: "closeTab"
                        anchors.verticalCenter: parent.verticalCenter
                        kind: "quiet"
                        padding: 2
                        leftPadding: 2
                        rightPadding: 2
                        hint: qsTr("Close")
                        contentItem: HxIcon { name: "x"; size: 12; tone: Theme.textDim }
                        onClicked: side.tabs.close(chip.index)
                    }
                }
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            HxButton {
                objectName: "openDesk"
                visible: side.deskAllowed && side.tabs.currentKind !== "desk"
                kind: "quiet"
                padding: 5
                hint: qsTr("The desk: the files you work on with Hex")
                contentItem: HxIcon { name: "file-text"; size: 15; tone: Theme.textSoft }
                onClicked: side.tabs.openDesk()
            }
            HxButton {
                objectName: "panelReload"
                kind: "quiet"
                padding: 5
                hint: side.web ? qsTr("Load the page again") : qsTr("Read the file again")
                contentItem: HxIcon { name: "refresh-cw"; size: 15; tone: Theme.textSoft }
                onClicked: side.tabs.reload()
            }
            HxButton {
                objectName: "panelOutside"
                visible: side.tabs.currentKind !== "desk"
                kind: "quiet"
                padding: 5
                hint: side.web ? qsTr("Open it in your browser")
                               : qsTr("Open it with the program this computer uses for this kind of file")
                contentItem: HxIcon { name: "external-link"; size: 15; tone: Theme.textSoft }
                onClicked: side.fileActions.openOutside(side.tabs.currentLocation)
            }
            HxButton {
                objectName: "panelClose"
                kind: "quiet"
                padding: 5
                hint: qsTr("Close the panel")
                contentItem: HxIcon { name: "x"; size: 16; tone: Theme.textSoft }
                onClicked: side.tabs.closeAll()
            }
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.hairline
        }
    }

    // ---- Sin nada abierto: se dice, y se puede ir a una página ----
    Column {
        objectName: "panelEmpty"
        visible: side.tabs.count === 0
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        spacing: 14
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Nothing is open. The files and pages you open appear here, beside the conversation.")
            color: Theme.textMuted
        }
        HxField {
            objectName: "panelEmptyAddress"
            width: parent.width
            placeholderText: qsTr("Address or search")
            Accessible.name: placeholderText
            inputMethodHints: Qt.ImhNoPredictiveText
            onAccepted: {
                const asked = text
                text = ""
                side.tabs.openPage(Links.typed(asked), true)
            }
        }
        HxButton {
            objectName: "panelEmptyDesk"
            visible: side.deskAllowed
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Open the desk")
            hint: qsTr("The files you work on with Hex in this conversation")
            onClicked: side.tabs.openDesk()
        }
    }

    // ---- Lo que se enseña: una vista por pestaña, que se crea la primera vez
    // que se mira y sigue viva detrás de las demás, donde estaba ----
    Item {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        // Una página blanca no llega a la esquina redonda de la ventana.
        anchors.rightMargin: 5
        anchors.bottomMargin: 5
        Repeater {
            model: side.tabs
            Loader {
                id: page
                required property int index
                required property string kind
                required property string location
                readonly property bool chosen: index === side.tabs.current
                anchors.fill: parent
                visible: chosen
                function prepare() {
                    if (chosen && status === Loader.Null)
                        setSource(side.viewOf(kind), { location: location, kind: kind,
                                                       network: side.network, fileActions: side.fileActions })
                }
                onChosenChanged: prepare()
                Component.onCompleted: prepare()
                onLoaded: item.network = Qt.binding(() => side.network)
                Connections {
                    target: page.item
                    function onMoved(address, title) {
                        side.tabs.pageMoved(page.index, address, title)
                    }
                }
                Connections {
                    target: side.tabs
                    function onReloadRequested(row) {
                        if (row === page.index && page.item)
                            page.item.reload()
                    }
                }
            }
        }
    }
}
