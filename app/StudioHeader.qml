import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Con el Estudio a la vista, lo que va en la barra de arriba: el modelo con el
// que se generará, en una píldora que abre los que hay de ese tipo.
RowLayout {
    id: header
    required property StudioState studio
    signal engineSettingsRequested()
    // Se abre la lista: con el motor de otro equipo, que pregunte cuáles tiene.
    signal modelsWanted()
    Layout.preferredHeight: Theme.barHeight
    Layout.rightMargin: 18
    spacing: 10

    FileDialog {
        id: fileDialog
        title: qsTr("Choose the model")
        nameFilters: [qsTr("Héctor models") + " (*.hnf)"]
        onAccepted: header.studio.chooseModel(decodeURIComponent(
            selectedFile.toString().replace(Qt.platform.os === "windows" ? /^file:\/{3}/ : /^file:\/\//, "")))
    }

    AbstractButton {
        id: pill
        objectName: "studioModelPill"
        implicitHeight: 28
        implicitWidth: pillRow.implicitWidth + 20
        Accessible.name: pillName.text
        onClicked: {
            if (menu.visible) {
                menu.close()
            } else {
                header.modelsWanted()
                menu.open()
            }
        }
        background: Rectangle {
            radius: 8
            color: pill.hovered || menu.visible ? Theme.surfaceHover : "transparent"
        }
        contentItem: Item {
            Row {
                id: pillRow
                anchors.centerIn: parent
                spacing: 7
                HxIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: header.studio.kind === "video" ? "film" : "image"
                    size: 14
                    tone: Theme.textSoft
                }
                Label {
                    id: pillName
                    objectName: "studioModelName"
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    font.pixelSize: Theme.fontSmall + 1
                    color: header.studio.model !== "" ? Theme.text : Theme.textMuted
                    text: header.studio.model !== "" ? header.studio.nameOf(header.studio.model)
                        : header.studio.kind === "video" ? qsTr("No video model") : qsTr("No image model")
                }
                HxIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-down"
                    size: 14
                    tone: Theme.textDim
                    rotation: menu.visible ? 180 : 0
                }
            }
        }
        PopupCard {
            id: menu
            objectName: "studioModelMenu"
            y: pill.height + 6
            ColumnLayout {
                spacing: 2
                Label {
                    Layout.leftMargin: 10
                    Layout.topMargin: 4
                    Layout.bottomMargin: 2
                    text: header.studio.kind === "video" ? qsTr("Video model") : qsTr("Image model")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                }
                Repeater {
                    model: header.studio.choicesOf(header.studio.kind)
                    ChoiceRow {
                        required property var modelData
                        objectName: "studioModelChoice"
                        Layout.fillWidth: true
                        text: modelData.label
                        chosen: Helpers.samePath(modelData.path, header.studio.model)
                        onClicked: {
                            menu.close()
                            header.studio.chooseModel(modelData.path)
                        }
                    }
                }
                // Un modelo que no está en el catálogo (convertido aquí, por
                // ejemplo): Hex no sabe de qué tipo es hasta cargarlo.
                ChoiceRow {
                    objectName: "studioModelFile"
                    visible: !header.studio.settings.remoteEngine
                    Layout.fillWidth: true
                    text: qsTr("Choose a file…")
                    onClicked: {
                        menu.close()
                        fileDialog.open()
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 4
                    Layout.bottomMargin: 4
                    color: Theme.surfaceHover
                }
                ChoiceRow {
                    Layout.fillWidth: true
                    text: qsTr("Engine and model settings…")
                    onClicked: {
                        menu.close()
                        header.engineSettingsRequested()
                    }
                }
            }
        }
    }
    Item { Layout.fillWidth: true }
}
