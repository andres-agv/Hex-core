import QtQuick
import QtQuick.Controls

// Un archivo de la web que el modelo le ofrece a la persona: qué es, cuánto
// ocupa y de dónde viene, y el botón para guardarlo. No se baja hasta que
// ella lo pulsa y elige dónde.
Rectangle {
    id: card
    property var file: ({})
    // Quien guarda y abre los archivos, y sabe dónde quedó cada uno.
    required property FileActions fileActions
    // Lo que no se abre con un clic porque se ejecutaría: de esos se abre la carpeta.
    readonly property var runnableSuffixes: ["exe", "msi", "bat", "cmd", "com", "scr", "ps1", "vbs", "js",
        "jse", "wsf", "hta", "lnk", "jar", "appimage", "sh", "deb", "rpm", "apk", "dmg", "pkg", "reg"]
    // Un tamaño en bytes para la persona; vacío si no se sabe.
    function sizeText(bytes) {
        if (bytes === undefined || bytes < 0)
            return ""
        if (bytes < 1024)
            return qsTr("%1 bytes").arg(bytes)
        if (bytes < 1024 * 1024)
            return qsTr("%1 KB").arg(Math.round(bytes / 1024))
        if (bytes < 1024 * 1024 * 1024)
            return qsTr("%1 MB").arg(Number(bytes / (1024 * 1024)).toLocaleString(Qt.locale(), "f", 1))
        return qsTr("%1 GB").arg(Number(bytes / (1024 * 1024 * 1024)).toLocaleString(Qt.locale(), "f", 1))
    }
    readonly property string kind: {
        const name = file.name || ""
        const dot = name.lastIndexOf(".")
        return dot > 0 && name.length - dot <= 10 ? name.substring(dot + 1).toUpperCase() : qsTr("FILE")
    }
    implicitWidth: Math.min(cardRow.implicitWidth + 20, 560)
    implicitHeight: 52
    radius: Theme.radius
    color: Theme.surface
    border.color: Theme.hairline
    Row {
        id: cardRow
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(fileKind.implicitWidth + 10, 34)
            height: 24
            radius: 4
            color: Theme.surfaceHover
            Label {
                id: fileKind
                anchors.centerIn: parent
                text: card.kind
                font.pixelSize: 10
                font.bold: true
                color: Theme.accent
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Label {
                objectName: "fileName"
                text: card.file.name || ""
                elide: Text.ElideMiddle
                width: Math.min(implicitWidth, 340)
                font.pixelSize: Theme.fontSmall
                color: Theme.text
            }
            Label {
                objectName: "fileDetails"
                text: card.file.document ? qsTr("Written by the model")
                                         : [card.sizeText(card.file.size), card.file.host].filter(part => part).join("  ·  ")
                font.pixelSize: 11
                color: Theme.textDim
            }
        }
        // Un documento creado: verlo, o guardarlo donde se quiera. Un fichero de
        // este equipo que el modelo enseñó (`local`): verlo, sin más, que ya
        // está aquí.
        HxButton {
            objectName: "viewDocument"
            visible: card.file.document === true || card.file.local === true
            anchors.verticalCenter: parent.verticalCenter
            kind: "quiet"
            text: qsTr("View")
            font.pixelSize: Theme.fontSmall
            padding: 5
            leftPadding: 12
            rightPadding: 12
            hint: qsTr("Open it beside the conversation")
            onClicked: card.file.local ? card.fileActions.open(card.file.path) : card.fileActions.viewDocument(card.file)
        }
        HxButton {
            objectName: "saveFile"
            visible: card.file.local !== true
            anchors.verticalCenter: parent.verticalCenter
            text: card.file.document ? qsTr("Save…") : qsTr("Download…")
            font.pixelSize: Theme.fontSmall
            padding: 5
            leftPadding: 12
            rightPadding: 12
            hint: card.file.document ? qsTr("Save the document where you choose")
                                     : qsTr("Download this file from %1 and save it where you choose").arg(card.file.host)
            onClicked: card.file.document ? card.fileActions.askToSaveDocument(card.file)
                                          : card.fileActions.askToSave(card.file.url, card.file.name)
        }
        // Ya descargado: se abre con el programa que tenga el equipo para
        // ese tipo; lo que se ejecutaría, no: se abre su carpeta.
        HxButton {
            objectName: "openFile"
            readonly property string path: card.fileActions.savedFiles[card.file.url] || ""
            readonly property bool runnable: card.runnableSuffixes.indexOf(
                path.substring(path.lastIndexOf(".") + 1).toLowerCase()) >= 0
            anchors.verticalCenter: parent.verticalCenter
            visible: path !== ""
            kind: "quiet"
            text: runnable ? qsTr("Open folder") : qsTr("Open")
            font.pixelSize: Theme.fontSmall
            padding: 5
            leftPadding: 12
            rightPadding: 12
            hint: path
            onClicked: runnable ? Qt.openUrlExternally(Helpers.localFile(path.substring(0, Math.max(path.lastIndexOf("/"), path.lastIndexOf("\\")))))
                                : card.fileActions.open(path)
        }
    }
}
