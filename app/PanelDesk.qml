import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import HexCore.Backend

// La mesa de trabajo (chat y agente) en el panel lateral: los ficheros con los que se
// trabaja en esta conversación, cada uno con su extensión. Pulsar uno lo abre
// en su pestaña; se añaden con el botón o soltándolos encima, y quitarlos de
// la mesa no los borra. Cada fichero guarda sus versiones anteriores
// (`Desk::versions`), y se puede volver a cualquiera.
PanelView {
    id: view
    objectName: "panelDesk"
    readonly property var desk: fileActions ? fileActions.chat.desk : null
    // Por qué no entró lo último que se quiso añadir.
    property string problem: ""
    // Descomprimiendo un ZIP.
    property bool unpacking: false
    Connections {
        target: view.fileActions ? view.fileActions.chat : null
        function onZipOnDesk(problem) {
            view.unpacking = false
            view.problem = problem
        }
    }

    function addFiles(urls) {
        const problems = []
        for (const url of urls) {
            // Un proyecto: se descomprime y entra lo que se puede leer.
            if (/\.zip$/i.test(url.toString())) {
                unpacking = true
                view.fileActions.chat.unpackToDesk(url.toString())
                continue
            }
            const why = view.desk.add(url.toString())
            if (why !== "")
                problems.push(why)
        }
        problem = problems.join("\n")
    }
    function reload() {
        if (desk)
            desk.refresh()
    }

    FileDialog {
        id: picker
        title: qsTr("Add files to the desk")
        fileMode: FileDialog.OpenFiles
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        nameFilters: [qsTr("Text, Markdown, PDF, Word, Excel and ZIP")
                          + " (*.md *.markdown *.txt *.text *.rst *.org *.tex *.csv *.pdf *.docx *.xlsx *.zip)",
                      qsTr("All files") + " (*)"]
        onAccepted: view.addFiles(selectedFiles)
    }

    DropArea {
        anchors.fill: parent
        onDropped: drop => {
            if (drop.hasUrls && drop.urls.length > 0) {
                view.addFiles(drop.urls)
                drop.accept()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("Files to work on with Hex")
                font.pixelSize: Theme.fontSize
                font.weight: Font.DemiBold
                color: Theme.text
                elide: Text.ElideRight
            }
            HxButton {
                objectName: "deskAdd"
                text: qsTr("Add files")
                onClicked: picker.open()
            }
        }

        Label {
            objectName: "deskEmpty"
            visible: view.desk && view.desk.count === 0 && !view.unpacking
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: view.fileActions && view.fileActions.chat.mode === "agent"
                ? qsTr("The files the agent works on in this conversation: what it creates, what you put here and, if you "
                       + "allow it, what is already on this computer. It changes them without asking each time, and every "
                       + "previous version is kept. Its plan and notes go here too, in the project's HEX.md.")
                : qsTr("Put here the files you want to work on in this conversation: chapters, notes, documentation. "
                       + "Hex sees their titles, reads what it needs and changes only the piece you ask for, keeping "
                       + "every previous version. You can also drop them here.")
            color: Theme.textMuted
        }

        // Sin herramientas no recibe nada de esto, y desde aquí parecía que sí.
        Label {
            objectName: "deskUnseen"
            visible: {
                if (!view.fileActions || view.fileActions.chat.seesDesk)
                    return false
                const state = view.fileActions.chat.state
                return state === ChatSession.Ready || state === ChatSession.Generating
            }
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("The model in use cannot see these files: it does not know how to use Hex's tools. Choose another "
                       + "one, or check whether there is a newer version of Hex.")
            color: Theme.danger
        }

        Label {
            objectName: "deskUnpacking"
            visible: view.unpacking
            text: qsTr("Unpacking…")
            color: Theme.textMuted
        }

        Label {
            objectName: "deskProblem"
            visible: view.problem !== ""
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: view.problem
            color: Theme.danger
        }

        ListView {
            id: list
            objectName: "deskFiles"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: view.desk
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: row
                required property string path
                required property string name
                required property int words
                required property var modified
                required property bool editable
                objectName: "deskFile"
                width: list.width
                implicitHeight: rowLayout.implicitHeight + 14
                text: name
                Accessible.name: qsTr("%1, open it").arg(name)
                onClicked: view.fileActions.open(path)
                background: Rectangle {
                    radius: Theme.radius
                    color: row.hovered ? Theme.surfaceHover : "transparent"
                }
                contentItem: Item {
                    RowLayout {
                        id: rowLayout
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 4
                        spacing: 10
                        HxIcon {
                            name: "file-text"
                            size: 16
                            tone: Theme.textSoft
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                Layout.fillWidth: true
                                text: row.name
                                elide: Text.ElideMiddle
                                color: Theme.text
                            }
                            Label {
                                objectName: "deskFileDetail"
                                Layout.fillWidth: true
                                text: (row.words === 1 ? qsTr("1 word") : qsTr("%1 words").arg(row.words))
                                      + (row.editable ? "" : " · " + qsTr("read only"))
                                      + " · " + row.modified.toLocaleString(Qt.locale(), "d MMM yyyy, HH:mm")
                                font.pixelSize: Theme.fontSmall
                                color: Theme.textDim
                                elide: Text.ElideRight
                            }
                        }
                        HxButton {
                            objectName: "deskVersions"
                            visible: row.editable
                            kind: "quiet"
                            text: qsTr("Versions")
                            onClicked: versions.show(row.path, row.name)
                        }
                        HxButton {
                            objectName: "deskRemove"
                            kind: "quiet"
                            padding: 4
                            hint: qsTr("Take it off the desk (the file stays where it is)")
                            contentItem: HxIcon { name: "x"; size: 14; tone: Theme.textDim }
                            onClicked: view.desk.remove(row.path)
                        }
                    }
                }
            }
        }
    }

    // Las versiones anteriores de un fichero, la más nueva arriba.
    Popup {
        id: versions
        objectName: "deskVersionList"
        property string path: ""
        property string name: ""
        property var entries: []
        function show(file, label) {
            versions.path = file
            versions.name = label
            versions.entries = view.desk.versions(file)
            versions.open()
        }
        anchors.centerIn: parent
        width: Math.min(view.width - 32, 420)
        height: Math.min(view.height - 32, contentColumn.implicitHeight + 32)
        modal: true
        padding: 16
        background: Rectangle {
            radius: 12
            color: Theme.card
            border.color: Theme.hairline
        }
        contentItem: ColumnLayout {
            id: contentColumn
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("Previous versions of %1").arg(versions.name)
                font.weight: Font.DemiBold
                color: Theme.text
                elide: Text.ElideMiddle
            }
            Label {
                visible: versions.entries.length === 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("No version kept yet: one is kept before every change Hex makes.")
                color: Theme.textMuted
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 320)
                clip: true
                model: versions.entries
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: modelData.when.toLocaleString(Qt.locale(), "d MMM yyyy, HH:mm:ss")
                              + " · " + qsTr("%1 KB").arg(Math.max(1, Math.round(modelData.size / 1024)))
                        color: Theme.textSoft
                    }
                    HxButton {
                        objectName: "deskVersionShow"
                        kind: "quiet"
                        text: qsTr("Show")
                        hint: qsTr("Open this version beside the file, to read it")
                        onClicked: {
                            const copy = view.desk.versionCopy(versions.path, modelData.id)
                            if (copy !== "") {
                                view.fileActions.open(copy)
                                versions.close()
                            }
                        }
                    }
                    HxButton {
                        objectName: "deskRestore"
                        kind: "quiet"
                        text: qsTr("Go back to it")
                        onClicked: {
                            view.desk.restore(versions.path, modelData.id)
                            versions.close()
                        }
                    }
                }
            }
        }
    }
}
