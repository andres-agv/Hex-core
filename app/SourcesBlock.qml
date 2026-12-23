import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// La búsqueda en la web, encima de la respuesta: mientras se
// busca y se lee, lo que se está haciendo; después, cuántas
// páginas se visitaron. Pulsarlo las despliega: cada una se abre
// al lado de la conversación, y un PDF se puede guardar.
Column {
    id: webBlock
    objectName: "sources"
    property bool open: false
    // Lo que se está haciendo ahora (vacío al acabar) y de qué tipo es
    // («document», «image» o la web), las páginas visitadas y quien guarda.
    property string activity: ""
    property string activityKind: ""
    property var sources: []
    required property FileActions fileActions
    readonly property bool working: activity !== ""
    readonly property int count: sources.length
    width: parent.width
    spacing: 0
    bottomPadding: 6

    HxButton {
        objectName: "sourcesToggle"
        kind: "quiet"
        x: -8
        padding: 4
        leftPadding: 30
        rightPadding: 8
        font.pixelSize: Theme.fontSmall
        text: webBlock.working ? webBlock.activity
              : qsTr("Pages visited: %1").arg(webBlock.count) + (webBlock.open ? "  ▾" : "  ▸")
        onClicked: if (!webBlock.working) webBlock.open = !webBlock.open
        // Con un documento, la hoja; con una imagen, el cuadro; con el disco,
        // los comandos, los programas, el equipo, el plan o la memoria, el suyo; con la
        // web (sin tipo), el globo.
        Item {
            readonly property bool document: webBlock.working && webBlock.activityKind === "document"
            readonly property bool picture: webBlock.working && webBlock.activityKind === "image"
            readonly property string symbol: !webBlock.working ? ""
                : ({ "disk": "hard-drive", "command": "terminal", "programs": "package", "computer": "cpu",
                     "plan": "check", "memory": "save" })[webBlock.activityKind] || ""
            x: 8
            width: 14
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            // Late mientras trabaja.
            SequentialAnimation on opacity {
                running: webBlock.working
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { to: 0.35; duration: 600 }
                NumberAnimation { to: 1; duration: 600 }
            }
            WebIcon {
                objectName: "webIcon"
                visible: !parent.document && !parent.picture && parent.symbol === ""
            }
            HxIcon {
                objectName: "toolIcon"
                visible: parent.symbol !== ""
                name: parent.symbol || "hard-drive"
                size: 14
            }
            // Con una imagen, el logo de Hex pequeño, girando.
            Item {
                id: smallSpinner
                objectName: "imageIcon"
                visible: parent.picture
                anchors.fill: parent
                Image {
                    id: smallLogo
                    anchors.fill: parent
                    source: "assets/hex-logo.png"
                    sourceSize.width: 64
                    sourceSize.height: 64
                    smooth: true
                    mipmap: true
                    visible: false
                }
                MultiEffect {
                    anchors.fill: parent
                    source: smallLogo
                    colorization: 1
                    colorizationColor: Theme.textSoft
                }
                RotationAnimation on rotation {
                    running: smallSpinner.visible
                    from: 0
                    to: 360
                    duration: 2400
                    loops: Animation.Infinite
                }
            }
            DocumentIcon {
                objectName: "documentIcon"
                visible: parent.document
            }
        }
    }
    Column {
        objectName: "sourceList"
        visible: webBlock.open && !webBlock.working
        leftPadding: 14
        Repeater {
            model: webBlock.sources
            Row {
                id: source
                required property var modelData
                required property int index
                spacing: 4
                HxButton {
                    objectName: "sourceLink"
                    kind: "quiet"
                    padding: 3
                    leftPadding: 8
                    rightPadding: 8
                    font.pixelSize: Theme.fontSmall
                    text: "[" + (source.index + 1) + "]  "
                          + (source.modelData.title.length > 70
                             ? source.modelData.title.substring(0, 69) + "…" : source.modelData.title)
                          + "  ·  " + source.modelData.host
                    hint: source.modelData.url
                    onClicked: webBlock.fileActions.openLink(source.modelData.url)
                }
                HxButton {
                    objectName: "saveSource"
                    visible: source.modelData.pdf
                    kind: "quiet"
                    padding: 3
                    leftPadding: 8
                    rightPadding: 8
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Save PDF…")
                    hint: qsTr("Download this file from %1 and save it where you choose").arg(source.modelData.host)
                    onClicked: webBlock.fileActions.askToSave(source.modelData.url)
                }
                Label {
                    objectName: "downloadNote"
                    readonly property string note: webBlock.fileActions.downloadNotes[source.modelData.url] || ""
                    visible: note !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: note
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textMuted
                    elide: Text.ElideMiddle
                    width: Math.min(implicitWidth, 320)
                }
            }
        }
    }
}
