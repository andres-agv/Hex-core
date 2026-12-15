import QtQuick
import QtQuick.Controls
import HexCore.Backend

// El panel lateral: ficheros del equipo abiertos al lado de la conversación,
// cada uno en su pestaña. Un PDF, una imagen, una página HTML, Markdown,
// código o texto se ven aquí; lo demás (un Word, un ZIP) se abre con su
// programa. Solo enseña: no cambia los ficheros ni le da nada al modelo.
Item {
    id: side
    objectName: "sidePanel"
    // Las páginas HTML pueden pedir piezas a Internet (el interruptor de la web).
    property bool network: false
    // Lo abierto: de cada cosa, `path`, `title` y `kind` (ver `FilePreview.kind`).
    property var tabs: []
    property int current: -1
    readonly property bool open: tabs.length > 0
    readonly property var tab: current >= 0 && current < tabs.length ? tabs[current] : null

    // Abre el fichero (o vuelve a su pestaña, leyéndolo de nuevo).
    function show(path) {
        const clean = String(path)
        if (clean === "")
            return
        for (let i = 0; i < tabs.length; ++i) {
            if (tabs[i].path === clean) {
                current = i
                reload()
                return
            }
        }
        const list = tabs.slice()
        list.push({ path: clean, title: FilePreview.title(clean), kind: FilePreview.kind(clean) })
        tabs = list
        current = list.length - 1
    }
    function closeTab(index) {
        const list = tabs.slice()
        list.splice(index, 1)
        const next = Math.min(current > index ? current - 1 : current, list.length - 1)
        tabs = list
        current = next
    }
    function closeAll() {
        tabs = []
        current = -1
    }
    function reload() {
        if (body.item && body.item.reload)
            body.item.reload()
    }
    function openOutside() {
        if (tab)
            Qt.openUrlExternally(Helpers.localFile(tab.path))
    }

    // ---- Pestañas y botones ----
    Item {
        id: header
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
            currentIndex: side.current
            delegate: Rectangle {
                id: chip
                required property int index
                required property var modelData
                readonly property bool chosen: index === side.current
                objectName: "panelTab"
                height: 28
                width: Math.min(chipRow.implicitWidth + 16, 220)
                radius: Theme.radius
                color: chosen ? Theme.surface : chipArea.containsMouse ? Theme.surfaceHover : "transparent"
                MouseArea {
                    id: chipArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: side.current = chip.index
                }
                Row {
                    id: chipRow
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: chip.modelData.title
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
                        onClicked: side.closeTab(chip.index)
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
                objectName: "panelReload"
                kind: "quiet"
                padding: 5
                hint: qsTr("Read the file again")
                contentItem: HxIcon { name: "refresh-cw"; size: 15; tone: Theme.textSoft }
                onClicked: side.reload()
            }
            HxButton {
                objectName: "panelOutside"
                kind: "quiet"
                padding: 5
                hint: qsTr("Open it with the program this computer uses for this kind of file")
                contentItem: HxIcon { name: "external-link"; size: 15; tone: Theme.textSoft }
                onClicked: side.openOutside()
            }
            HxButton {
                objectName: "panelClose"
                kind: "quiet"
                padding: 5
                hint: qsTr("Close the panel")
                contentItem: HxIcon { name: "x"; size: 16; tone: Theme.textSoft }
                onClicked: side.closeAll()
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

    // ---- Lo que se enseña ----
    Component {
        id: imageView
        Item {
            property string path: ""
            function reload() {
                picture.source = ""
                picture.source = Helpers.localFile(path)
            }
            Image {
                id: picture
                objectName: "panelImage"
                anchors.fill: parent
                anchors.margins: 12
                source: Helpers.localFile(parent.path)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                mipmap: true
            }
        }
    }
    Component {
        id: noView
        Item {
            property string path: ""
            Column {
                anchors.centerIn: parent
                width: parent.width - 48
                spacing: 12
                Label {
                    objectName: "panelNoView"
                    width: parent.width
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Hex cannot show this kind of file here.")
                    color: Theme.textMuted
                }
                HxButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Open with its program")
                    onClicked: side.openOutside()
                }
            }
        }
    }
    Loader {
        id: body
        objectName: "panelBody"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        // Una página blanca no llega a la esquina redonda de la ventana.
        anchors.rightMargin: 5
        anchors.bottomMargin: 5
        readonly property string kind: side.tab ? side.tab.kind : ""
        // Las vistas de PDF y de HTML van en su fichero: traen módulos grandes
        // de Qt que solo se cargan cuando hay algo así que enseñar.
        onKindChanged: {
            if (kind === "pdf")
                setSource("PanelPdf.qml")
            else if (kind === "html")
                setSource("PanelHtml.qml")
            else if (kind === "markdown" || kind === "code" || kind === "text")
                setSource("PanelText.qml")
            else if (kind === "image")
                sourceComponent = imageView
            else if (kind === "none")
                sourceComponent = noView
            else
                sourceComponent = undefined
        }
        function fill() {
            if (!item || !side.tab)
                return
            if (item.hasOwnProperty("kind"))
                item.kind = side.tab.kind
            if (item.hasOwnProperty("network"))
                item.network = Qt.binding(() => side.network)
            item.path = side.tab.path
        }
        onLoaded: fill()
    }
    onTabChanged: body.fill()
}
